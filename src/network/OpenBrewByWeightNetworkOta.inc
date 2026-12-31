esp_err_t OpenBrewByWeightNetwork::networkHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  ControlGateSnapshot status = self.controlGate();
  const esp_err_t bodyStatus =
      self.lockJsonBody(request, nullptr, "OTA_JSON_REQUEST_REQUIRED");
  if (bodyStatus != ESP_OK) {
    return bodyStatus;
  }
  cJSON *root = parseJsonDocument(self.workBuf_->requestBody);
  char action[16] = {};
  WebCommand command;
  command.requestId = self.allocateRequestId();
  command.unsafeWebUiOverride = self.webUiOverrideAllowed(request);
  static const char *const actionFields[] = {"action"};
  static const char *const brewFields[] = {"action", "brewByWeight", "presetId"};
  static const char *const saveFields[] = {
      "action", "ssid",    "password", "open", "wifiSleep", "ipMode", "ip",
      "netmask", "gateway", "dns1",    "dns2", "name",      "apply", "baseRevision"};
  ValidationFailure networkError;
  bool brewSaveFailed = false, networkStale = false;
  bool parsed = root != nullptr &&
                jsonString(root, "action", action, sizeof(action), false);
  // skip, discard, and brew act only for a peer on the running setup network.
  const bool setupPeer = self.snapshot().apActive &&
                         socketServedBySoftAp(httpd_req_to_sockfd(request));
  if (parsed && strcmp(action, "confirm") != 0 && strcmp(action, "skip") != 0 &&
      strcmp(action, "finish") != 0) {
    if (!self.requireAdminUnlock(request)) {
      cJSON_Delete(root);
      self.unlockJsonBody();
      command.wipePassword();
      return ESP_OK;
    }
  }
  // The factory password is public: setup (save or skip) needs the owner's own.
  if (parsed && (strcmp(action, "save") == 0 || strcmp(action, "skip") == 0) &&
      socketServedBySoftAp(httpd_req_to_sockfd(request)) &&
      [&self] { TaskLockGuard lock(dataMux_); return passwordIsFactoryDefault(self.settings_); }()) {
    cJSON_Delete(root);
    self.unlockJsonBody();
    return sendError(request, STATUS_CONFLICT, "DEVICE_PASSWORD_REQUIRED"_api,
                     nullptr, "SETUP_PASSWORD_REQUIRED"_api);
  }
  if (parsed && strcmp(action, "confirm") == 0) {
    parsed = jsonHasOnlyUniqueFields(root, actionFields, 1);
    if (!parsed) {
      networkError = validationFailure("SETUP_ACTION_CONFIRM_ONLY");
    } else {
      const StaJoinHints sta = self.staJoinHints();
      const NetworkStatusSnapshot network = self.snapshot();
      if (sta.staConfigState !=
              static_cast<uint8_t>(StaConfigState::PENDING) ||
          !sta.staConfigured ||
          !setupConfirmAllowed(network.setupPhase, network.apActive) ||
          network.staState != StaState::CONNECTED) {
        parsed = false;
        networkError = validationFailure("SETUP_NO_PENDING_CONFIG");
      } else {
        self.requestPendingNetworkConfirm(true);
        cJSON_Delete(root);
        self.unlockJsonBody();
        return self.sendAccepted(request, command.requestId,
                                 "\"state\":\"QUEUED\"");
      }
    }
  } else if (parsed && strcmp(action, "skip") == 0) {
    // Setup-context action (SoftAP peer, same trust as confirm): arm the
    // portal-exit probe answers so the OS captive window closes as "logged
    // in" while the association — and /setup at 192.168.4.1 — stay up.
    parsed = jsonHasOnlyUniqueFields(root, actionFields, 1);
    if (!parsed) {
      networkError = validationFailure("SETUP_ACTION_SKIP_ONLY");
    } else if (!setupPeer) {
      parsed = false;
      networkError = validationFailure("SETUP_NO_NETWORK_SKIP");
    } else {
      self.portalExitRequested_.store(true, std::memory_order_release);
      cJSON_Delete(root);
      self.unlockJsonBody();
      return sendJson(request, STATUS_OK, "{\"skipped\":true}");
    }
  } else if (parsed && strcmp(action, "finish") == 0) {
    // Setup-context action: valid while the saved network's teardown grace
    // runs, or (firmware off) after "skip"; everything is already saved, so
    // it only ends the session early. Arm the portal-exit probe answers,
    // then shorten the SoftAP teardown to a short linger so the captive
    // window can fetch its probe-success page before the link drops.
    parsed = jsonHasOnlyUniqueFields(root, actionFields, 1);
    if (!parsed) {
      networkError = validationFailure("SETUP_ACTION_FINISH_ONLY");
    } else if (!socketServedBySoftAp(httpd_req_to_sockfd(request))) {
      parsed = false;
      networkError = validationFailure("SETUP_NO_NETWORK_FINISH");
    } else {
      const uint32_t now = millis();
      dataMux_.lock();
      const bool grace =
          setupFinishAllowed(self.status_.setupPhase, self.status_.apActive,
                             self.status_.apTeardownAtMs, now);
      // After "Continue without Wi-Fi" the onboarding still ends here.
      const bool skipped = firmwareCompatibilityMode() && self.status_.apActive &&
                           self.status_.setupPhase == SetupPhase::NONE;
      dataMux_.unlock();
      if (!grace && !skipped) {
        parsed = false;
        networkError = validationFailure("SETUP_NO_NETWORK_FINISH");
      } else {
        if (grace) {
          dataMux_.lock();
          self.status_.apTeardownAtMs = now + SOFTAP_FINISH_LINGER_MS;
          dataMux_.unlock();
        } else if (self.setupRestartPending_.load(std::memory_order_acquire)) {
          self.requestSetupRestart();
        }
        self.portalExitRequested_.store(true, std::memory_order_release);
        cJSON_Delete(root);
        self.unlockJsonBody();
        return sendJson(request, STATUS_OK, "{\"finished\":true}");
      }
    }
  } else if (parsed && strcmp(action, "discard") == 0) {
    // Setup-context action: "Keep" or "Continue without Wi-Fi" drops this
    // session's unsaved test now; nothing to drop is not an error.
    parsed = jsonHasOnlyUniqueFields(root, actionFields, 1);
    if (!parsed) {
      networkError = validationFailure("SETUP_ACTION_DISCARD_ONLY");
    } else if (!setupPeer) {
      parsed = false;
      networkError = validationFailure("SETUP_NO_NETWORK_DISCARD");
    } else {
      self.requestPendingNetworkDiscard();
      cJSON_Delete(root);
      self.unlockJsonBody();
      return sendJson(request, STATUS_OK, "{\"discarded\":true}");
    }
  } else if (parsed && strcmp(action, "brew") == 0) {
    // Setup-context action: part one of onboarding saves the brewing choice
    // on its own, before and independent of Wi-Fi, without restarting.
    SetupBrew brew = SetupBrew::NONE;
    uint8_t brewPresetId = 0;
    networkError = !jsonHasOnlyUniqueFields(root, brewFields, 3)
                       ? validationFailure("SETUP_BREW_FIELDS_ONLY")
                   : !setupPeer ? validationFailure("SETUP_NO_NETWORK_BREW")
                                : parseSetupBrew(root, brew, brewPresetId);
    if (networkError.reason != nullptr) {
      parsed = false;
    } else if (!self.saveSetupBrew(brew, brewPresetId)) {
      parsed = false;
      brewSaveFailed = true;
    } else {
      cJSON_Delete(root);
      self.unlockJsonBody();
      return sendJson(request, STATUS_OK, "{\"saved\":true}");
    }
  } else if (parsed && strcmp(action, "forget") == 0) {
    if (!self.webUiConfigurationAllowed(request, status)) {
      cJSON_Delete(root);
      self.unlockJsonBody();
      return sendError(request, STATUS_CONFLICT,
                       "CONFIG_LOCKED_DURING_ACTIVE_CYCLE"_api,
                       nullptr, "NETWORK_SETTINGS_LOCKED_ACTIVE_CYCLE"_api);
    }
    parsed = jsonHasOnlyUniqueFields(root, actionFields, 1);
    if (parsed) {
      command.type = WebCommandType::FORGET_NETWORK;
    } else {
      networkError = validationFailure("SETUP_ACTION_FORGET_ONLY");
    }
  } else if (parsed && strcmp(action, "save") == 0) {
    if (!self.webUiConfigurationAllowed(request, status)) {
      cJSON_Delete(root);
      self.unlockJsonBody();
      return sendError(request, STATUS_CONFLICT,
                       "CONFIG_LOCKED_DURING_ACTIVE_CYCLE"_api,
                       nullptr, "NETWORK_SETTINGS_LOCKED_ACTIVE_CYCLE"_api);
    }
    command.setNetworkType(WebCommandType::SAVE_NETWORK);
    char ipMode[16] = {};
    const bool hasIp = jsonFieldPresent(root, "ip"), hasNetmask = jsonFieldPresent(root, "netmask"),
               hasGateway = jsonFieldPresent(root, "gateway"),
               hasDns1 = jsonFieldPresent(root, "dns1"), hasDns2 = jsonFieldPresent(root, "dns2");
    if (!jsonHasOnlyUniqueFields(root, saveFields, 14) ||
        !jsonString(root, "ssid", command.network.ssid, sizeof(command.network.ssid), false) ||
        !jsonString(root, "password", command.network.password,
                    sizeof(command.network.password), true) ||
        !jsonBoolean(root, "open", command.network.openNetwork) ||
        !jsonBoolean(root, "wifiSleep", command.network.wifiSleep) ||
        !jsonString(root, "ipMode", ipMode, sizeof(ipMode), false)) {
      parsed = false;
      networkError = validationFailure("SETUP_SAVE_FIELDS_REQUIRED");
    } else if (strcmp(ipMode, "dhcp") == 0) {
      command.network.staIpMode = static_cast<uint8_t>(StaIpMode::DHCP);
      if (hasIp || hasNetmask || hasGateway || hasDns1 || hasDns2) {
        parsed = false;
        networkError = validationFailure("SETUP_DHCP_NO_STATIC_FIELDS");
      }
    } else if (strcmp(ipMode, "static") == 0) {
      command.network.staIpMode = static_cast<uint8_t>(StaIpMode::STATIC);
      char ipText[16] = {}, netmaskText[16] = {}, gatewayText[16] = {}, dns1Text[16] = {},
           dns2Text[16] = {};
      if (!hasIp || !hasNetmask || !hasGateway || !hasDns1 ||
          !jsonString(root, "ip", ipText, sizeof(ipText), false) ||
          !jsonString(root, "netmask", netmaskText, sizeof(netmaskText),
                      false) ||
          !jsonString(root, "gateway", gatewayText, sizeof(gatewayText),
                      false) ||
          !jsonString(root, "dns1", dns1Text, sizeof(dns1Text), false) ||
          (hasDns2 && !jsonString(root, "dns2", dns2Text, sizeof(dns2Text),
                                  false)) ||
          !parseIpv4(ipText, command.network.staIp) ||
          !parseIpv4(netmaskText, command.network.staNetmask) ||
          !parseIpv4(gatewayText, command.network.staGateway) ||
          !parseIpv4(dns1Text, command.network.staDns1) ||
          (hasDns2 && !parseIpv4(dns2Text, command.network.staDns2))) {
        parsed = false;
        networkError = validationFailure("SETUP_STATIC_FIELDS_INVALID");
      }
    } else {
      parsed = false;
      networkError = validationFailure("FIELD_ENUM", "ipMode",
                                    "\"dhcp\" or \"static\"");
    }
    const bool hasName = cJSON_GetObjectItemCaseSensitive(root, "name") != nullptr;
    if (parsed && hasName &&
        !jsonString(root, "name", command.network.deviceName,
                    sizeof(command.network.deviceName), false)) {
      parsed = false;
      networkError = validationFailure("SETUP_NAME_LENGTH");
    } else if (parsed && hasName &&
               !validDeviceName(command.network.deviceName)) {
      parsed = false;
      networkError = validationFailure("SETUP_NAME_INVALID");
    }
    const bool hasApply = jsonFieldPresent(root, "apply");
    if (parsed && hasApply) {
      char applyMode[8] = {};
      if (!jsonString(root, "apply", applyMode, sizeof(applyMode), false) ||
          strcmp(applyMode, "live") != 0) {
        parsed = false;
        networkError = validationFailure("SETUP_APPLY_LIVE_ONLY");
      } else if (!self.snapshot().apActive) {
        parsed = false;
        networkError = validationFailure("SETUP_APPLY_LIVE_SETUP_ONLY");
      } else {
        command.network.applyLive = true;
      }
    }
    // A form filled before another screen saved is refused (Admin's revision).
    networkStale = parsed &&
        !baseRevisionCurrent(root, self.networkRevision());
    parsed = parsed && !networkStale;
    if (parsed) {
      command.network.wifiSleepSpecified = true;
    }
    if (parsed && hasName) {
      command.network.deviceNameSpecified = true;
    }
    if (parsed && !validWifiSsid(command.network.ssid)) {
      parsed = false;
      networkError = validationFailure("SETUP_SSID_LENGTH");
    } else if (parsed) {
      const StaJoinHints sta = self.staJoinHints();
      const bool reusePassword = shouldReuseSavedWifiCredentials(
          command.network.ssid, command.network.password, command.network.openNetwork,
          sta.staConfigured, sta.staSsid, sta.staOpen);
      if (!reusePassword &&
          !validWifiPassword(command.network.password, command.network.openNetwork)) {
        parsed = false;
        networkError = command.network.openNetwork
                           ? validationFailure("SETUP_PASSWORD_OPEN_EMPTY")
                           : (sta.staConfigured
                                  ? validationFailure("SETUP_PASSWORD_SAVED_OR_EMPTY")
                                  : validationFailure("SETUP_PASSWORD_SECURED"));
      } else if (!validStaAddressConfig(command.network.staIpMode, command.network.staIp,
                                        command.network.staNetmask, command.network.staGateway,
                                        command.network.staDns1, command.network.staDns2)) {
        parsed = false;
        networkError = validationFailure("SETUP_STATIC_SUBNET_INVALID");
      }
    }
  } else {
    parsed = false;
    networkError = validationFailure("SETUP_ACTION_INVALID");
  }
  cJSON_Delete(root);
  self.unlockJsonBody();
  if (!parsed) {
    command.wipePassword();
    if (brewSaveFailed) {
      return sendError(request, STATUS_UNAVAILABLE, "SETUP_BREW_SAVE_FAILED"_api,
                       nullptr, "SETUP_BREW_SAVE_FAILED"_api);
    }
    if (networkStale) {
      return sendError(request, STATUS_CONFLICT, "STALE_REVISION"_api,
                       nullptr, "NETWORK_SETTINGS_CHANGED_RETRY"_api);
    }
    if (networkError.reason == nullptr) {
      networkError = validationFailure("NETWORK_SSID_PASSWORD_INVALID");
    }
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_NETWORK"_api, nullptr,
                     ApiToken::named(networkError.reason), networkError.params);
  }
  if (!self.callbacks_.enqueueWebCommand(command)) {
    command.wipePassword();
    return sendError(request, STATUS_UNAVAILABLE, "CONTROL_QUEUE_FULL"_api,
                     nullptr, "NOTHING_SAVED"_api);
  }
  command.wipePassword();
  return self.sendAccepted(request, command.requestId);
}

esp_err_t OpenBrewByWeightNetwork::wifiScanStartHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.requireAdminUnlock(request)) {
    return ESP_OK;
  }
  ControlGateSnapshot status = self.controlGate();
  if (!self.webUiConfigurationAllowed(request, status)) {
    return sendError(request, STATUS_CONFLICT,
                     "CONFIG_LOCKED_DURING_ACTIVE_CYCLE"_api,
                     nullptr, "WIFI_SCAN_REQUIRES_READY"_api);
  }

  WebCommand command;
  command.type = WebCommandType::START_WIFI_SCAN;
  command.requestId = self.allocateRequestId();
  command.unsafeWebUiOverride = self.webUiOverrideAllowed(request);
  if (!self.callbacks_.enqueueWebCommand(command)) {
    return sendError(request, STATUS_UNAVAILABLE, "CONTROL_QUEUE_FULL"_api,
                     nullptr, "WIFI_SCAN_BUSY"_api);
  }

  dataMux_.lock();
  g_wifiScan.state = WifiScanState::QUEUED;
  dataMux_.unlock();

  return self.sendAccepted(request, command.requestId,
                           "\"state\":\"QUEUED\"");
}

esp_err_t OpenBrewByWeightNetwork::wifiScanStatusHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.requireAdminUnlock(request)) {
    return ESP_OK;
  }
  if (!self.lockWorkBuf()) {
    return self.workBufBusy(request);
  }
  WifiScanSnapshot &scan = self.workBuf_->wifiScan;
  dataMux_.lock();
  scan = g_wifiScan;
  dataMux_.unlock();

  httpd_resp_set_type(request, JSON_CONTENT_TYPE);
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
  httpd_resp_set_hdr(request, "Connection", "close");
  char prefix[128] = {};
  snprintf(prefix, sizeof(prefix),
           "{\"state\":\"%s\",\"updatedAtMs\":%lu,\"networks\":[",
           wifiScanStateName(scan.state),
           static_cast<unsigned long>(scan.updatedAtMs));
  if (httpd_resp_send_chunk(request, prefix, HTTPD_RESP_USE_STRLEN) != ESP_OK) {
    self.unlockWorkBuf();
    return ESP_FAIL;
  }
  for (size_t index = 0; index < scan.count; ++index) {
    if (httpd_resp_send_chunk(request, index == 0 ? "{\"ssid\":" :
                                                  ",{\"ssid\":",
                              HTTPD_RESP_USE_STRLEN) != ESP_OK ||
        sendJsonStringChunk(request, scan.networks[index].ssid) != ESP_OK) {
      self.unlockWorkBuf();
      return ESP_FAIL;
    }
    char suffix[96] = {};
    snprintf(suffix, sizeof(suffix),
             ",\"rssi\":%ld,\"channel\":%u,\"open\":%s}",
             static_cast<long>(scan.networks[index].rssi),
             static_cast<unsigned>(scan.networks[index].channel),
             scan.networks[index].open ? "true" : "false");
    if (httpd_resp_send_chunk(request, suffix, HTTPD_RESP_USE_STRLEN) !=
        ESP_OK) {
      self.unlockWorkBuf();
      return ESP_FAIL;
    }
  }
  if (httpd_resp_send_chunk(request, "]}", 2) != ESP_OK) {
    self.unlockWorkBuf();
    return ESP_FAIL;
  }
  const esp_err_t sent = httpd_resp_send_chunk(request, nullptr, 0);
  self.unlockWorkBuf();
  return sent;
}

esp_err_t OpenBrewByWeightNetwork::devicePasswordHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.requireAdminUnlock(request)) {
    return ESP_OK;
  }
  if (!self.webUiConfigurationAllowed(request, self.controlGate())) {
    return sendError(request, STATUS_CONFLICT,
                     "CONFIG_LOCKED_DURING_ACTIVE_CYCLE"_api,
                     nullptr, "PASSWORD_LOCKED_ACTIVE_CYCLE"_api);
  }
  const esp_err_t bodyStatus =
      self.lockJsonBody(request, nullptr, "OTA_JSON_REQUEST_REQUIRED");
  if (bodyStatus != ESP_OK) {
    return bodyStatus;
  }
  WebCommand command;
  command.setNetworkType(WebCommandType::CHANGE_DEVICE_PASSWORD);
  command.requestId = self.allocateRequestId();
  command.unsafeWebUiOverride = self.webUiOverrideAllowed(request);
  cJSON *root = parseJsonDocument(self.workBuf_->requestBody);
  static const char *const fields[] = {"newPassword"};
  const bool parsed =
      root != nullptr && jsonHasOnlyUniqueFields(root, fields, 1) &&
      jsonString(root, "newPassword", command.network.password,
                 sizeof(command.network.password), false);
  cJSON_Delete(root);
  self.unlockJsonBody();
  if (!parsed) {
    command.wipePassword();
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_DEVICE_PASSWORD"_api,
                     nullptr, "NEW_PASSWORD_REQUIRED"_api);
  }
  if (!validDevicePassword(command.network.password)) {
    command.wipePassword();
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_DEVICE_PASSWORD"_api,
                     nullptr, "NEW_PASSWORD_LENGTH_INVALID"_api);
  }
  if (isFactoryDefaultPassword(command.network.password)) {
    command.wipePassword();
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_DEVICE_PASSWORD"_api,
                     nullptr, "NEW_PASSWORD_NOT_FACTORY_DEFAULT"_api);
  }
  // From the setup network, keep it running (new passphrase at its next start).
  command.network.applyLive = socketServedBySoftAp(httpd_req_to_sockfd(request));
  self.keepPasswordChangeSession(request, command.requestId);
  if (!self.callbacks_.enqueueWebCommand(command)) {
    command.wipePassword();
    return sendError(request, STATUS_UNAVAILABLE, "CONTROL_QUEUE_FULL"_api,
                     nullptr, "NOTHING_SAVED"_api);
  }
  command.wipePassword();
  return self.sendAccepted(request, command.requestId);
}

esp_err_t OpenBrewByWeightNetwork::bleScanHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.requireAdminUnlock(request)) {
    return ESP_OK;
  }
  const esp_err_t bodyStatus =
      self.lockJsonBody(request, nullptr, "OTA_JSON_REQUEST_REQUIRED");
  if (bodyStatus != ESP_OK) {
    return bodyStatus;
  }
  cJSON *root = parseJsonDocument(self.workBuf_->requestBody);
  static const char *const fields[] = {"scanIntensity", "enabled"};
  char intensityText[12] = {};
  BleScanIntensity intensity = BleScanIntensity::BALANCED;
  bool enabled = false;
  const bool intensityPresent =
      root != nullptr && jsonFieldPresent(root, "scanIntensity");
  const bool enabledPresent =
      root != nullptr && jsonFieldPresent(root, "enabled");
  const bool parsed =
      root != nullptr && jsonHasOnlyUniqueFields(root, fields, 2) &&
      (intensityPresent || enabledPresent) &&
      (!intensityPresent ||
       (jsonString(root, "scanIntensity", intensityText,
                   sizeof(intensityText), false) &&
        parseBleScanIntensityId(intensityText, intensity))) &&
      (!enabledPresent || jsonBoolean(root, "enabled", enabled));
  cJSON_Delete(root);
  self.unlockJsonBody();
  if (!parsed) {
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_BLE_CONFIG"_api,
                     nullptr, "SCAN_FIELDS_INVALID"_api);
  }
  WebCommand command;
  command.type = WebCommandType::BLE_SCAN_INTENSITY;
  if (intensityPresent) {
    command.bleScan.specified |= BleScanCommandPayload::INTENSITY;
    command.bleScan.intensity = static_cast<uint8_t>(intensity);
  }
  if (enabledPresent) {
    command.bleScan.specified |= BleScanCommandPayload::ENABLED;
    command.bleScan.enabled = enabled ? 1 : 0;
  }
  command.requestId = self.allocateRequestId();
  if (!self.callbacks_.enqueueWebCommand(command)) {
    return sendError(request, STATUS_UNAVAILABLE, "CONTROL_QUEUE_FULL"_api,
                     nullptr, "SCAN_INTENSITY_UNCHANGED"_api);
  }
  return self.sendAccepted(request, command.requestId);
}

esp_err_t OpenBrewByWeightNetwork::scaleProfileHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  const esp_err_t bodyStatus =
      self.lockJsonBody(request, nullptr, "OTA_JSON_REQUEST_REQUIRED");
  if (bodyStatus != ESP_OK) {
    return bodyStatus;
  }
  cJSON *root = parseJsonDocument(self.workBuf_->requestBody);
  char action[16] = {};
  bool enabled = false;
  // "enabled" belongs to the automatic-session action alone.
  static const char *const fields[] = {"action", "enabled"};
  const bool parsed =
      root != nullptr && jsonHasOnlyUniqueFields(root, fields, 2) &&
      jsonString(root, "action", action, sizeof(action), false) &&
      (strcmp(action, "auto") == 0 ? jsonBoolean(root, "enabled", enabled)
                                   : !jsonFieldPresent(root, "enabled"));
  cJSON_Delete(root);
  self.unlockJsonBody();
  WebCommandType type;
  if (parsed && strcmp(action, "start") == 0) {
    type = WebCommandType::SCALE_PROFILE_START;
  } else if (parsed && strcmp(action, "stop") == 0) {
    type = WebCommandType::SCALE_PROFILE_STOP;
  } else if (parsed && strcmp(action, "delete") == 0) {
    type = WebCommandType::SCALE_PROFILE_DELETE;
  } else if (parsed && strcmp(action, "auto") == 0) {
    type = WebCommandType::SCALE_PROFILE_AUTO;
  } else {
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_PROFILE_ACTION"_api,
                     nullptr, "OTA_ACTION_INVALID"_api);
  }
  WebCommand command;
  command.type = type;
  if (type == WebCommandType::SCALE_PROFILE_AUTO) {
    command.bleScan.specified = BleScanCommandPayload::AUTO_SCALE_RECORD;
    command.bleScan.autoScaleRecord = enabled ? 1 : 0;
  }
  command.requestId = self.allocateRequestId();
  if (!self.callbacks_.enqueueWebCommand(command)) {
    return sendError(request, STATUS_UNAVAILABLE, "CONTROL_QUEUE_FULL"_api,
                     nullptr, "SCALE_PROFILE_UNCHANGED"_api);
  }
  return self.sendAccepted(request, command.requestId);
}

namespace {

// Bounded line accumulator for the streamed TXT download; flushes in
// HTTP-sized chunks so no full text buffer is ever allocated.
class ScaleProfileTextSink {
 public:
  explicit ScaleProfileTextSink(httpd_req_t *request) : request_(request) {}

  bool line(const char *text, size_t length) {
    if (length + 1 > sizeof(buffer_)) return false;
    if (used_ + length + 1 > sizeof(buffer_)) {
      if (!flush()) return false;
    }
    memcpy(buffer_ + used_, text, length);
    used_ += length;
    buffer_[used_++] = '\n';
    return true;
  }

  // printf-style line; formatting errors and truncation fail the export.
  __attribute__((format(printf, 2, 3))) bool linef(const char *format, ...) {
    char text[256];
    va_list args;
    va_start(args, format);
    const int written = vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    return written > 0 && unsigned(written) < sizeof(text) &&
           line(text, static_cast<size_t>(written));
  }

  bool flush() {
    if (used_ == 0) return true;
    const bool ok = sendChunk(request_, buffer_, used_) == ESP_OK;
    used_ = 0;
    return ok;
  }

 private:
  httpd_req_t *request_;
  char buffer_[1024] = {};
  size_t used_ = 0;
};

constexpr size_t SCALE_PROFILE_DOWNLOAD_BATCH =
    FLASH_IO_CHUNK_BYTES / SCALE_PROFILE_RECORD_BYTES;
// Internal staging for one batch of records (RAM copies are taken in one
// short capture-lock hold); httpd only ever sees the formatted lines.
ScaleProfileRecord scaleProfileDownloadBatch[SCALE_PROFILE_DOWNLOAD_BATCH];

void copyScaleProfileContextText(char *destination, size_t capacity,
                                 const char *source) {
  if (destination == nullptr || capacity == 0) return;
  size_t used = 0;
  while (source != nullptr && source[used] != '\0' && used + 1 < capacity) {
    destination[used] = source[used];
    ++used;
  }
  destination[used] = '\0';
}

}  // namespace

esp_err_t OpenBrewByWeightNetwork::scaleProfileDownloadHandler(
    httpd_req_t *request) {
  if (!scaleProfiler().acquireDownloadLease()) {
    return sendError(request, STATUS_CONFLICT, "SCALE_PROFILE_BUSY"_api,
                     nullptr, "SCALE_PROFILE_BUSY"_api);
  }
  const bool fromRam = scaleProfiler().downloadFromRam();
  const bool live = fromRam && scaleProfiler().downloadLive();
  const ScaleProfilerStatus status = scaleProfiler().status(millis());
  uint32_t recordCount = 0;
  uint32_t sessionId = status.sessionId;
  uint64_t durationMs = status.elapsedMs;
  uint32_t stopReason = static_cast<uint32_t>(status.stopReason);
  uint32_t lostCount = status.lostCount;
  uint32_t weightCount = 0;
  uint32_t eventCount = 0;
  uint32_t utcStartSec = 0;
  uint32_t omittedCount = 0;
  char context[SCALE_PROFILE_CONTEXT_BYTES + 1];
  bool valid = false;
  if (fromRam) {
    recordCount = scaleProfiler().downloadRecordCount();
    const ScaleProfileHeader header = scaleProfiler().downloadHeader();
    weightCount = header.weightCount;
    eventCount = header.eventCount;
    utcStartSec = header.startWallUtcSec;
    omittedCount = header.omittedCount;
    scaleProfiler().copyDownloadContext(context, sizeof(context));
    valid = recordCount != 0;
  } else {
#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
    ScaleProfileHeader header;
    if (scaleProfiler().storeReadHeader(header)) {
      recordCount = header.recordCount;
      sessionId = header.sessionId;
      durationMs = scaleProfileDurationMs(header);
      stopReason = header.stopReason;
      lostCount = header.lostCount;
      weightCount = header.weightCount;
      eventCount = header.eventCount;
      utcStartSec = header.startWallUtcSec;
      omittedCount = header.omittedCount;
      copyScaleProfileContextText(context, sizeof(context), header.context);
      valid = recordCount != 0;
      if (valid && !scaleProfiler().storeVerifyChecksum(header)) {
        scaleProfiler().releaseDownloadLease();
        return sendError(request, STATUS_SERVER_ERROR, "SCALE_PROFILE_CORRUPT"_api,
                         nullptr, "SCALE_PROFILE_CORRUPT"_api);
      }
    }
#endif
  }
  if (!valid) {
    scaleProfiler().releaseDownloadLease();
    return sendError(request, STATUS_NOT_FOUND, "NO_SCALE_PROFILE"_api,
                     nullptr, "NO_SCALE_PROFILE"_api);
  }
  httpd_resp_set_type(request, "text/plain; charset=utf-8");
  httpd_resp_set_hdr(
      request, "Content-Disposition",
      "attachment; filename=\"openbrewbyweight-scale-profile.txt\"");
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
  ScaleProfileTextSink sink(request);
  char line[192];
  bool ok = sink.linef("# Open Brew by Weight scale profile") &&
            sink.linef("sessionId=%lu", static_cast<unsigned long>(sessionId));
  if (ok) {
    ok = utcStartSec != 0
             ? sink.linef("utcStart=%lu",
                          static_cast<unsigned long>(utcStartSec))
             : sink.linef("utcStart=unknown");
  }
  ok = ok && sink.linef("durationMs=%llu stopReason=%s",
                        static_cast<unsigned long long>(durationMs),
                        scaleProfilerStopReasonName(
                            static_cast<ScaleProfilerStopReason>(stopReason)));
  // Weights and events count the whole session; overwritten counts its older
  // records this file does not hold.
  ok = ok && sink.linef("records=%lu weights=%lu events=%lu losses=%lu overwritten=%lu",
                        static_cast<unsigned long>(recordCount),
                        static_cast<unsigned long>(weightCount),
                        static_cast<unsigned long>(eventCount),
                        static_cast<unsigned long>(lostCount),
                        static_cast<unsigned long>(omittedCount));
  if (ok) {
    const char *savedLabel =
        live ? "no (recording)"
        : fromRam ? (status.persistence == ScaleProfilerPersistence::FAILED
                         ? "no (save failed)"
                         : "no (not yet saved)")
                  : "yes";
    ok = sink.linef("saved=%s", savedLabel) &&
         sink.linef("units=grams precision=float32 time=sessionMs");
  }
  for (const char *c = context; ok && c != nullptr && *c != '\0';) {
    const char *end = strchr(c, '\n');
    const size_t length =
        end != nullptr ? static_cast<size_t>(end - c) : strlen(c);
    if (length > 0) ok = sink.line(c, length);
    if (end == nullptr) break;
    c = end + 1;
  }
  // A live window ends early when the recording overwrites a record before
  // it is sent; the trailer says how many were left out.
  uint32_t sent = 0;
  while (ok && sent < recordCount) {
    const size_t wanted =
        std::min<size_t>(SCALE_PROFILE_DOWNLOAD_BATCH, recordCount - sent);
    size_t count = wanted;
    if (fromRam) {
      count = scaleProfiler().downloadRecords(sent, scaleProfileDownloadBatch, wanted);
    } else {
#if !defined(OPEN_BREW_BY_WEIGHT_HOST_TEST)
      ok = scaleProfiler().storeReadRecords(
          sent, reinterpret_cast<uint8_t *>(scaleProfileDownloadBatch), wanted);
#endif
    }
    for (size_t i = 0; ok && i < count; ++i) {
      const size_t length =
          formatScaleProfileRow(line, sizeof(line), scaleProfileDownloadBatch[i]);
      ok = length != 0 && sink.line(line, length);
    }
    sent += static_cast<uint32_t>(count);
    if (count < wanted) break;
  }
  if (ok && sent < recordCount) {
    ok = sink.linef("# truncated: %lu records overwritten during download",
                    static_cast<unsigned long>(recordCount - sent));
  }
  const bool flushed = sink.flush();
  const esp_err_t finished =
      flushed ? httpd_resp_send_chunk(request, nullptr, 0) : ESP_FAIL;
  scaleProfiler().releaseDownloadLease();
  return ok && flushed ? finished : ESP_FAIL;
}

// Full audit-log export: the merged durable window + latch, oldest first,
// one record per line with the composed detail rebuilt from the stored
// whole-gram arguments and excerpt. Open to whoever uses the controller:
// the records hold no secrets.
esp_err_t OpenBrewByWeightNetwork::auditLogExportHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (self.callbacks_.copyAuditEvents == nullptr) {
    return sendError(request, STATUS_SERVER_ERROR, "AUDIT_EXPORT_UNAVAILABLE"_api,
                     nullptr, "AUDIT_EXPORT_UNAVAILABLE"_api);
  }
  AuditStoreStatus store{};
  if (self.callbacks_.copyAuditStoreStatus != nullptr) {
    self.callbacks_.copyAuditStoreStatus(store);
  }
  httpd_resp_set_type(request, "text/plain; charset=utf-8");
  httpd_resp_set_hdr(request, "Content-Disposition",
                     "attachment; filename=openbrewbyweight-audit.txt");
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
  ScaleProfileTextSink sink(request);
  bool ok =
      sink.linef("# Open Brew by Weight audit log") &&
      sink.linef("# state=%s retained=%lu seqHigh=%lu",
                 store.state == AuditStoreState::READY ? "ready"
                 : store.state == AuditStoreState::UNSUPPORTED ? "ram-only"
                                                               : "io-error",
                 static_cast<unsigned long>(store.retained),
                 static_cast<unsigned long>(store.seqHigh)) &&
      sink.linef("# when (unset = clock not synchronized at capture)"
                 "\tlevel\tcategory\tevent\tdetail");
  // Eight records per page keep the httpd stack flat now that a record can
  // carry an extension; the line, which holds the longest detail, stays off it
  // (only the httpd task runs this handler).
  static OPEN_BREW_BY_WEIGHT_PSRAM_BSS char line[AUDIT_EXPORT_LINE_BYTES];
  AuditRecord batch[8];
  uint32_t after = 0;
  while (ok) {
    const size_t count =
        self.callbacks_.copyAuditEvents(after, batch, 8, nullptr);
    if (count == 0) break;
    for (size_t index = 0; ok && index < count; ++index) {
      const AuditRecord &record = batch[index];
      const size_t length = formatAuditExportLine(record, line, sizeof(line));
      ok = length != 0 && sink.line(line, length);
      after = record.sequence;
    }
    if (count < 8) break;
  }
  const bool flushed = sink.flush();
  const esp_err_t finished =
      flushed ? httpd_resp_send_chunk(request, nullptr, 0) : ESP_FAIL;
  return ok && flushed ? finished : ESP_FAIL;
}

// Internal-heap block maps: the boot stages plus a fresh view, which is
// skipped while a shot runs (the walk briefly holds the heap locks).
esp_err_t OpenBrewByWeightNetwork::heapMapDownloadHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  const bool live = !self.controlCriticalRfActive_.load(std::memory_order_acquire);
  if (live) captureHeapMap(HeapMapSlot::NOW, millis());
  httpd_resp_set_type(request, "text/csv; charset=utf-8");
  httpd_resp_set_hdr(request, "Content-Disposition",
                     "attachment; filename=openbrewbyweight-heap-map.csv");
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
  ScaleProfileTextSink sink(request);
  bool ok = sink.linef("# Open Brew by Weight internal heap map, firmware %s, uptime %lu ms%s",
                       FW_VERSION, static_cast<unsigned long>(millis()),
                       live ? "" : ", live view skipped during a shot") &&
            sink.linef("stage,atMs,regionStart,regionEnd,address,size,state");
  char row[96];
  size_t cursor = 0;
  while (ok && heapMapRow(cursor, row, sizeof(row))) ok = sink.line(row, strlen(row));
  const bool flushed = sink.flush();
  const esp_err_t finished =
      flushed ? httpd_resp_send_chunk(request, nullptr, 0) : ESP_FAIL;
  return ok && flushed ? finished : ESP_FAIL;
}

namespace {

struct OtaTransfer {
  OpenBrewByWeightNetwork *network = nullptr;
  httpd_req_t *request = nullptr;
  uint32_t loggedQuarter = UINT32_MAX;  // Progress is logged per quarter.
};

bool readOtaHeader(httpd_req_t *request, const char *name, char *output,
                   size_t capacity) {
  if (request == nullptr || output == nullptr || capacity == 0) return false;
  const size_t length = httpd_req_get_hdr_value_len(request, name);
  return length > 0 && length + 1 <= capacity &&
         httpd_req_get_hdr_value_str(request, name, output, capacity) == ESP_OK;
}

bool validOtaTransferId(const char *value) {
  if (value == nullptr) return false;
  const size_t length = strlen(value);
  if (length < 16 || length >= OTA_TRANSFER_ID_CAPACITY) return false;
  for (size_t index = 0; index < length; ++index) {
    const char c = value[index];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
  }
  return true;
}

bool normalizeOtaSha256(char value[OTA_SHA256_HEX_CAPACITY]) {
  if (value == nullptr || strlen(value) != 64) return false;
  for (size_t index = 0; index < 64; ++index) {
    char &c = value[index];
    if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}

bool validOtaVersion(const char *value) {
  if (value == nullptr || value[0] == '\0') return false;
  for (const char *cursor = value; *cursor != '\0'; ++cursor) {
    if (!otaVersionCharAllowed(*cursor)) return false;
  }
  return true;
}

HttpStatus otaResultHttpStatus(OtaResult result) {
  switch (result) {
    case OtaResult::OK: return STATUS_OK;
    case OtaResult::UNAVAILABLE:
    case OtaResult::BUSY:
    case OtaResult::PENDING_VERIFY:
    case OtaResult::SAFETY_LOST:
    case OtaResult::NO_IDENTITY:
    case OtaResult::NOTHING_STAGED:
    case OtaResult::COMMITTED:
    case OtaResult::SESSION_REQUIRED:
    case OtaResult::SESSION_CONFLICT:
    case OtaResult::SESSION_IDENTITY_MISMATCH:
    case OtaResult::OFFSET_MISMATCH:
    case OtaResult::SESSION_EXPIRED: return STATUS_CONFLICT;
    case OtaResult::TOO_LARGE: return STATUS_TOO_LARGE;
    case OtaResult::BAD_LENGTH:
    case OtaResult::BAD_IMAGE:
    case OtaResult::NO_TAG:
    case OtaResult::ARCH_MISMATCH:
    case OtaResult::REVISION_MISMATCH:
    case OtaResult::DOWNGRADE: return STATUS_UNPROCESSABLE;
    case OtaResult::INVALID_RANGE: return STATUS_BAD_REQUEST;
    case OtaResult::HASH_MISMATCH: return STATUS_UNPROCESSABLE;
    case OtaResult::RECEIVE_FAILED: return STATUS_BAD_REQUEST;
    case OtaResult::WRITE_FAILED:
    case OtaResult::VERIFY_FAILED:
    case OtaResult::COMMIT_FAILED:
    case OtaResult::NO_MEMORY:
    case OtaResult::JOURNAL_FAILED:
    case OtaResult::INTERNAL: return STATUS_SERVER_ERROR;
  }
  return STATUS_SERVER_ERROR;
}

// Every OTA result sentence lives in the locale catalog (err.*): the
// reason-bearing sites above pass otaResultName(result) as the reason and
// let sendError resolve the prose from the generated table.


void appendOtaTag(char *buffer, size_t capacity, size_t &used,
                  const char *name, const OtaImageTag &tag, bool valid,
                  const char *imageSha256 = nullptr) {
  if (used >= capacity) {
    return;
  }
  int written = 0;
  if (valid && tag.valid) {
    written = snprintf(buffer + used, capacity - used,
                       ",\"%s\":{\"arch\":\"%s\",\"hardware\":\"%s\","
                       "\"machine\":\"%s\",\"version\":\"%s\","
                       "\"packed\":%lu%s%s%s}",
                       name, tag.arch, tag.hardware, tag.machine, tag.version,
                       static_cast<unsigned long>(tag.packed),
                       imageSha256 != nullptr ? ",\"imageSha256\":\"" : "",
                       imageSha256 != nullptr ? imageSha256 : "",
                       imageSha256 != nullptr ? "\"" : "");
  } else {
    written = snprintf(buffer + used, capacity - used, ",\"%s\":null", name);
  }
  if (written > 0 && static_cast<size_t>(written) < capacity - used) {
    used += static_cast<size_t>(written);
  }
}

}  // namespace

bool OpenBrewByWeightNetwork::authorizeOtaRequest(httpd_req_t *request) {
  char password[WIFI_PASSWORD_CAPACITY] = {};
  // The header shares the sign-in failure counter and cooldown, so it cannot
  // be used to guess the password faster than the sign-in page. A relayed
  // request carries it sealed: the value relayAdmit opened is used instead.
  const bool relayed = relayPassword(request, password, sizeof(password));
  const bool passwordAuthorized =
      (relayed || httpd_req_get_hdr_value_str(request, DEVICE_PASSWORD_HEADER,
                                              password, sizeof(password)) == ESP_OK) &&
      password[0] != '\0' &&
      checkDevicePassword(request, password) == PasswordCheck::OK;
  memset(password, 0, sizeof(password));
  if (passwordAuthorized) {
    return true;
  }
  // A browser additionally needs its sign-in while the login is on.
  // cppcheck-suppress knownConditionTrueFalse ; development builds make admin public by design: adminUnlockAllowed() returns true
  if (adminUnlockAllowed(request) && webAccessSessionAllowed(request)) {
    touchAdminUnlock();
    return true;
  }
  return false;
}

void OpenBrewByWeightNetwork::buildOtaJson(char *buffer, size_t capacity,
                                      const ControlGateSnapshot &control, uint32_t bootId) {
  if (buffer == nullptr || capacity == 0) {
    return;
  }
  buffer[0] = '\0';
  OpenBrewByWeightOta &ota = OpenBrewByWeightOta::instance();
  const OtaStatusSnapshot ota_ = ota.snapshot(false);
  const bool safe = controlAllowsConfiguration(control);
  int written = snprintf(
      buffer, capacity,
      "{\"otaProtocolVersion\":%u,\"available\":%s,\"state\":\"%s\",\"slotBytes\":%lu,\"receivedBytes\":%lu,\"expectedBytes\":%lu,\"lastResult\":\"%s\","
      "\"lastReceivedBytes\":%lu,\"lastExpectedBytes\":%lu,\"pendingVerify\":%s,"
      "\"confirmed\":%s,\"safe\":%s,\"lockReason\":\"%s\",\"passwordRequired\":true,"
      "\"passwordAvailable\":true,\"restartPending\":%s,\"runningIdentityValid\":%s,\"transferId\":\"%s\","
      "\"sha256\":\"%s\",\"sessionArch\":\"%s\","
      "\"sessionHardware\":\"%s\",\"sessionMachine\":\"%s\","
      "\"sessionVersion\":\"%s\",\"nextOffset\":%lu,\"chunkBytes\":%lu,"
      "\"sessionActive\":%s,\"sessionExpiresInMs\":%lu,\"lastChunkSha256\":\"%s\","
      "\"abortFailures\":%lu,\"journalFailures\":%lu",
      static_cast<unsigned int>(OTA_PROTOCOL_VERSION), ota_.available ? "true" : "false",
      OpenBrewByWeightOta::stateName(ota_.state),
      static_cast<unsigned long>(ota_.slotBytes), static_cast<unsigned long>(ota_.receivedBytes),
      static_cast<unsigned long>(ota_.expectedBytes), otaResultName(ota_.lastResult),
      static_cast<unsigned long>(ota_.lastReceivedBytes), static_cast<unsigned long>(ota_.lastExpectedBytes),
      ota_.pendingVerify ? "true" : "false",
      ota_.confirmed ? "true" : "false", safe ? "true" : "false",
      configLockReason(control), otaRestartPending_.load(std::memory_order_acquire) ? "true" : "false",
      ota_.running.valid && otaArchIsUsable(ota_.running.arch) &&
              otaProfileIsUsable(ota_.running.hardware) &&
              otaProfileIsUsable(ota_.running.machine) ? "true" : "false",
      ota_.session.transferId, ota_.session.sha256, ota_.session.arch,
      ota_.session.hardware, ota_.session.machine, ota_.session.version,
      static_cast<unsigned long>(ota_.nextOffset), static_cast<unsigned long>(ota_.chunkBytes),
      ota_.sessionActive ? "true" : "false",
      static_cast<unsigned long>(ota_.sessionExpiresInMs), ota_.lastChunkSha256,
      static_cast<unsigned long>(ota_.abortFailures),
      static_cast<unsigned long>(ota_.journalFailures));
  if (written <= 0 || static_cast<size_t>(written) >= capacity) {
    snprintf(buffer, capacity, "{\"otaProtocolVersion\":%u,\"available\":false}", static_cast<unsigned int>(OTA_PROTOCOL_VERSION));
    return;
  }
  // One byte is held back so the closing brace always has somewhere to go: an
  // object left unclosed here is spliced into the admin status and would make
  // the whole Admin page unparseable, taking unrelated settings down with it.
  size_t used = static_cast<size_t>(written);
  const size_t tagCapacity = capacity - 1;
  written = snprintf(buffer + used, tagCapacity - used,
      ",\"bootId\":%lu,\"bootState\":%ld,\"confirmBlockReason\":\"%s\","
      "\"confirmAttempts\":%lu,\"confirmLastError\":%ld",
      static_cast<unsigned long>(bootId), static_cast<long>(ota_.bootState),
      ota_.confirmBlockReason, static_cast<unsigned long>(ota_.confirmAttempts),
      static_cast<long>(ota_.confirmLastError));
  if (written <= 0 || static_cast<size_t>(written) >= tagCapacity - used) {
    snprintf(buffer, capacity, "{\"otaProtocolVersion\":%u,\"available\":false}",
             static_cast<unsigned int>(OTA_PROTOCOL_VERSION));
    return;
  }
  used += static_cast<size_t>(written);
  appendOtaTag(buffer, tagCapacity, used, "running", ota_.running,
               ota_.running.valid, ota_.runningImageSha256);
  appendOtaTag(buffer, tagCapacity, used, "staged", ota_.staged,
               ota_.stagedValid, ota_.stagedImageSha256);
  if (used + 2 > capacity) {
    snprintf(buffer, capacity, "{\"otaProtocolVersion\":%u,\"available\":false}", static_cast<unsigned int>(OTA_PROTOCOL_VERSION));
    return;
  }
  buffer[used++] = '}';
  buffer[used] = '\0';
}
esp_err_t OpenBrewByWeightNetwork::sendOtaSnapshot(httpd_req_t *request,
                                              const char *httpStatus) {
  const ControlGateSnapshot control = controlGate();
  // A private PSRAM reply lets the send run without the shared lock, so the
  // OTA worker never holds httpd handlers for its network time. Without
  // PSRAM it falls back to sending from the shared buffer under the lock.
  char *const reply = static_cast<char *>(
      allocExternal(sizeof(workBuf_->otaJson)));
  if (!lockWorkBuf()) {
    heapCapsFree(reply);
    return workBufBusy(request);
  }
  loadControlStatus(workBuf_->control);
  char *const json = reply != nullptr ? reply : workBuf_->otaJson;
  buildOtaJson(json, sizeof(workBuf_->otaJson), control, workBuf_->control.bootId);
  if (reply != nullptr) unlockWorkBuf();
  const esp_err_t sent = sendJson(request, httpStatus, json);
  if (reply != nullptr) heapCapsFree(reply);
  else unlockWorkBuf();
  return sent;
}

int OpenBrewByWeightNetwork::otaReadChunk(void *context, uint8_t *buffer,
                                     size_t capacity) {
  OtaTransfer *transfer = static_cast<OtaTransfer *>(context);
  if (transfer == nullptr || transfer->request == nullptr) {
    return -1;
  }
  // httpd's socket timeout is deliberately short so stuck clients release
  // sockets; a few retries absorb the stalls that Wi-Fi/BLE coexistence adds
  // without letting a genuinely dead peer hold the transfer open.
  for (uint8_t attempt = 0; attempt < OTA_RECEIVE_ATTEMPTS; ++attempt) {
    const int received = httpd_req_recv(
        transfer->request, reinterpret_cast<char *>(buffer), capacity);
    if (received > 0) {
      return received;
    }
    if (received != HTTPD_SOCK_ERR_TIMEOUT) {
      return -1;
    }
  }
  return -1;
}

bool OpenBrewByWeightNetwork::otaTransferStillSafe(void *context) {
  OtaTransfer *transfer = static_cast<OtaTransfer *>(context);
  if (transfer == nullptr || transfer->network == nullptr) {
    return false;
  }
  return !transfer->network->otaWorkerStopping_.load() &&
         controlAllowsConfiguration(transfer->network->controlGate());
}

void OpenBrewByWeightNetwork::otaTransferProgress(void *context, uint32_t received,
                                             uint32_t expected) {
  OtaTransfer *transfer = static_cast<OtaTransfer *>(context);
  if (transfer == nullptr || transfer->network == nullptr) {
    return;
  }
  const uint32_t quarter =
      expected != 0 ? static_cast<uint32_t>(uint64_t{received} * 4U / expected) : 0;
  if (quarter != transfer->loggedQuarter) {
    transfer->loggedQuarter = quarter;
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::UPDATE,
                         "ota: received %lu/%lu KiB",
                         static_cast<unsigned long>(received / 1024U),
                         static_cast<unsigned long>(expected / 1024U));
  }
  transfer->network->touchAdminUnlock();
}
esp_err_t OpenBrewByWeightNetwork::otaStatusHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.authorizeOtaRequest(request)) {
    return sendError(request, STATUS_UNAUTHORIZED, "DEVICE_PASSWORD_INVALID"_api,
                     nullptr, "DEVICE_PASSWORD_OR_UNLOCK_REQUIRED"_api);
  }
  OpenBrewByWeightOta::instance().expireSession(
      millis(), controlAllowsConfiguration(self.controlGate()), false);
  return self.sendOtaSnapshot(request, STATUS_OK);
}
esp_err_t OpenBrewByWeightNetwork::otaUploadHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.authorizeOtaRequest(request)) {
    return sendError(request, STATUS_UNAUTHORIZED, "DEVICE_PASSWORD_INVALID"_api,
                     nullptr, "DEVICE_PASSWORD_OR_UNLOCK_REQUIRED"_api);
  }
  return sendError(request, STATUS_CONFLICT, "OTA_SESSION_REQUIRED"_api,
                   nullptr, "OTA_SESSION_CREATE_FIRST"_api);
}

esp_err_t OpenBrewByWeightNetwork::otaSessionHandler(httpd_req_t *request) {
  return request->method == HTTP_GET
      ? otaSessionWork(request)
      : instance_->runOnOtaWorker(request, otaSessionWork);
}

esp_err_t OpenBrewByWeightNetwork::otaPatchHandler(httpd_req_t *request) {
  return instance_->runOnOtaWorker(request, otaPatchWork);
}

esp_err_t OpenBrewByWeightNetwork::otaFlashHandler(httpd_req_t *request) {
  return instance_->runOnOtaWorker(request, otaFlashWork);
}

esp_err_t OpenBrewByWeightNetwork::otaAbortHandler(httpd_req_t *request) {
  return instance_->runOnOtaWorker(request, otaAbortWork);
}
esp_err_t OpenBrewByWeightNetwork::otaSessionWork(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.authorizeOtaRequest(request)) {
    return sendError(request, STATUS_UNAUTHORIZED, "DEVICE_PASSWORD_INVALID"_api,
                     nullptr, "DEVICE_PASSWORD_OR_UNLOCK_REQUIRED"_api);
  }
  const ControlGateSnapshot control = self.controlGate();
  if (request->method == HTTP_GET) {
    // The Web UI and the OTA script poll this route; expire abandoned
    // sessions here so OTA busy never outlives its timeout.
    OpenBrewByWeightOta::instance().expireSession(
        millis(), controlAllowsConfiguration(control), false);
    return self.sendOtaSnapshot(request, STATUS_OK);
  }
  if (!controlAllowsConfiguration(control)) {
    return sendError(request, STATUS_CONFLICT, "CONFIG_LOCKED_DURING_ACTIVE_CYCLE"_api,
                     nullptr, "OTA_UPDATE_REQUIRES_READY"_api);
  }
  if (self.otaRestartPending_.load(std::memory_order_acquire)) {
    return sendError(request, STATUS_CONFLICT, "OTA_RESTART_PENDING"_api,
                     nullptr, "OTA_RESTART_PENDING"_api);
  }
  const esp_err_t bodyStatus =
      self.lockJsonBody(request, nullptr, "OTA_SESSION_IDENTITY_REQUIRED");
  if (bodyStatus != ESP_OK) return bodyStatus;
  cJSON *root = parseJsonDocument(self.workBuf_->requestBody);
  OtaSessionIdentity identity;
  bool atOwnRisk = false;
  static const char *const fields[] = {"size", "sha256", "arch", "hardware",
                                       "machine", "version", "transferId", "override"};
  const bool parsed = root != nullptr && jsonHasOnlyUniqueFields(root, fields, 8) &&
                      jsonOptionalBoolean(root, "override", atOwnRisk) &&
                      jsonUint32(root, "size", identity.size) &&
                      jsonString(root, "sha256", identity.sha256, sizeof(identity.sha256), false) &&
                      jsonString(root, "arch", identity.arch, sizeof(identity.arch), false) &&
                      jsonString(root, "hardware", identity.hardware,
                                 sizeof(identity.hardware), false) &&
                      jsonString(root, "machine", identity.machine,
                                 sizeof(identity.machine), false) &&
                      jsonString(root, "version", identity.version, sizeof(identity.version), false) &&
                      jsonString(root, "transferId", identity.transferId,
                                 sizeof(identity.transferId), false) &&
                      normalizeOtaSha256(identity.sha256) &&
                      otaArchIsUsable(identity.arch) &&
                      otaProfileIsUsable(identity.hardware) &&
                      otaProfileIsUsable(identity.machine) &&
                      validOtaVersion(identity.version) &&
                      validOtaTransferId(identity.transferId);
  if (root != nullptr) cJSON_Delete(root);
  self.unlockJsonBody();
  if (!parsed) {
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_OTA_SESSION"_api,
                     nullptr, "OTA_IMAGE_IDENTITY_FIELDS_INVALID"_api);
  }
  outboundFirmwareUpdateAtMs.store(millis(), std::memory_order_release);
  OpenBrewByWeightOta &ota = OpenBrewByWeightOta::instance();
  self.beginOwnedHeapLifecycle(self.otaHeap_,
                               HeapLifecycleEvent::OTA_SESSION_BEGIN);
  const OtaPublishedState before = OpenBrewByWeightOta::publishedState();
  const OtaResult result = ota.createSession(identity, millis(), atOwnRisk);
  self.finishOwnedHeapLifecycle(
      self.otaHeap_, result == OtaResult::OK ? HeapLifecycleResult::SUCCESS
                                             : HeapLifecycleResult::FAILURE);
  if (result != OtaResult::OK) {
    // The boot log names this controller's own board and machine.
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::UPDATE,
                         "Upload refused (%s): file for %s / %s", otaResultName(result),
                         identity.hardware, identity.machine);
    return sendError(request, otaResultHttpStatus(result),
                     ApiToken::named(otaResultName(result)), nullptr,
                     ApiToken::named(otaResultName(result)));
  }
  if (atOwnRisk)
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::UPDATE,
                         "Installing at your own risk: %s for %s / %s", identity.version,
                         identity.hardware, identity.machine);
  // A client that reconnects to its own session starts nothing.
  if (!before.busy && !before.imagePending)
    self.log(DebugCategory::UPDATE, DebugCode::OTA_UPLOAD_STARTED,
             static_cast<int32_t>(identity.size / 1024U));
  return self.sendOtaSnapshot(request, STATUS_OK);
}

esp_err_t OpenBrewByWeightNetwork::otaPatchWork(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  auto rejectRange = [&self, request](HttpStatus status, ApiToken error,
                                      const char *message, ApiToken reason) {
    // An async request's leftover body is never purged by httpd, and closing
    // over unread bytes answers RST, which loses this error at the client.
    // Drain at most one range for at most 5 s, as readJsonBody allows a body,
    // unless a shot or a server stop takes priority: a trickling peer must not
    // hold the OTA worker while its refusal waits.
    OtaTransfer transfer{&self, request};
    char sink[256];
    const uint32_t startedAtMs = millis();
    for (uint32_t left = OTA_TRANSFER_CHUNK_BYTES;
         left > 0 && millis() - startedAtMs < 5000 && otaTransferStillSafe(&transfer);) {
      const int got = httpd_req_recv(request, sink, left < sizeof(sink) ? left : sizeof(sink));
      if (got <= 0) break;
      left -= static_cast<uint32_t>(got);
    }
    const esp_err_t sent = sendError(request, status, error, message, reason);
    if (request->content_len > 0) {
      httpd_sess_trigger_close(request->handle, httpd_req_to_sockfd(request));
    }
    return sent;
  };
  if (!self.authorizeOtaRequest(request)) {
    return rejectRange(STATUS_UNAUTHORIZED, "DEVICE_PASSWORD_INVALID"_api,
                       nullptr, "DEVICE_PASSWORD_OR_UNLOCK_REQUIRED"_api);
  }
  outboundFirmwareUpdateAtMs.store(millis(), std::memory_order_release);
  if (!controlAllowsConfiguration(self.controlGate())) {
    return rejectRange(STATUS_CONFLICT, "CONFIG_LOCKED_DURING_ACTIVE_CYCLE"_api,
                       nullptr, "OTA_UPDATE_REQUIRES_READY"_api);
  }
  char transferId[OTA_TRANSFER_ID_CAPACITY] = {};
  char offsetText[16] = {};
  char totalText[16] = {};
  char contentRange[96] = {};
  uint32_t headerOffset = 0, offset = 0, declaredTotal = 0, rangeEnd = 0, rangeTotal = 0;
  if (!readOtaHeader(request, OTA_TRANSFER_HEADER, transferId, sizeof(transferId)) ||
      !readOtaHeader(request, OTA_OFFSET_HEADER, offsetText, sizeof(offsetText)) ||
      !readOtaHeader(request, OTA_LENGTH_HEADER, totalText, sizeof(totalText)) ||
      !readOtaHeader(request, "Content-Range", contentRange, sizeof(contentRange)) ||
      !parseOtaUint32(offsetText, headerOffset) || !parseOtaUint32(totalText, declaredTotal) ||
      !parseContentRange(contentRange, offset, rangeEnd, rangeTotal) ||
      headerOffset != offset || rangeTotal != declaredTotal || request->content_len == 0 ||
      static_cast<uint32_t>(request->content_len) != rangeEnd - offset + 1U) {
    return rejectRange(STATUS_BAD_REQUEST, "OTA_INVALID_RANGE"_api,
                       nullptr, "OTA_PATCH_RANGE_MISMATCH"_api);
  }
  OpenBrewByWeightOta &ota = OpenBrewByWeightOta::instance();
  ota.expireSession(millis(), true);
  OtaStatusSnapshot snapshot = ota.snapshot();  // one ~0.5 KB copy, reused below
  if (strncmp(snapshot.session.transferId, transferId, sizeof(transferId)) != 0 ||
      snapshot.expectedBytes != declaredTotal) {
    // Field evidence of why the client's session vanished (expiry, failure).
    self.log(DebugCategory::UPDATE, DebugCode::OTA_UPLOAD_REJECTED,
             static_cast<int32_t>(snapshot.lastResult),
             static_cast<int32_t>(snapshot.lastReceivedBytes / 1024U));
    return rejectRange(STATUS_CONFLICT, "OTA_SESSION_IDENTITY_MISMATCH"_api,
                       nullptr, "OTA_RANGE_NOT_IN_SESSION"_api);
  }
  const uint32_t rangeLength = static_cast<uint32_t>(request->content_len);
  if (ota.isDuplicateRange(offset, rangeLength)) {
    httpd_resp_set_hdr(request, "Connection", "close");
    const esp_err_t sent = self.sendOtaSnapshot(request, STATUS_ALREADY_REPORTED);
    httpd_sess_trigger_close(request->handle, httpd_req_to_sockfd(request));
    return sent;
  }
  OtaTransfer transfer{&self, request};
  OtaStreamIo io;
  io.read = otaReadChunk;
  io.stillSafe = otaTransferStillSafe;
  io.progress = otaTransferProgress;
  io.context = &transfer;
  const OtaResult result = ota.writeRange(transferId, offset, rangeLength, io, millis());
  if (result != OtaResult::OK) {
    snapshot = ota.snapshot();
    self.log(DebugCategory::UPDATE, DebugCode::OTA_UPLOAD_REJECTED,
             static_cast<int32_t>(result),
             static_cast<int32_t>(snapshot.lastReceivedBytes / 1024U));
    return rejectRange(otaResultHttpStatus(result), ApiToken::named(otaResultName(result)),
                       nullptr, ApiToken::named(otaResultName(result)));
  }
  snapshot = ota.snapshot();
  if (snapshot.stagedValid) {
    self.log(DebugCategory::UPDATE, DebugCode::OTA_IMAGE_STAGED,
             static_cast<int32_t>(snapshot.receivedBytes / 1024U),
             static_cast<int32_t>(snapshot.staged.packed));
  }
  return self.sendOtaSnapshot(request, STATUS_OK);
}

esp_err_t OpenBrewByWeightNetwork::otaFlashWork(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.authorizeOtaRequest(request)) {
    return sendError(request, STATUS_UNAUTHORIZED, "DEVICE_PASSWORD_INVALID"_api,
                     nullptr, "DEVICE_PASSWORD_OR_UNLOCK_REQUIRED"_api);
  }
  OpenBrewByWeightOta &ota = OpenBrewByWeightOta::instance();
  const ControlGateSnapshot control = self.controlGate();
  if (!controlAllowsConfiguration(control)) {
    return sendError(request, STATUS_CONFLICT,
                     "CONFIG_LOCKED_DURING_ACTIVE_CYCLE"_api,
                     nullptr, "OTA_FLASH_REQUIRES_READY"_api);
  }
  if (self.otaRestartPending_.load(std::memory_order_acquire)) {
    return sendError(request, STATUS_CONFLICT, "OTA_RESTART_PENDING"_api,
                     nullptr, "OTA_FLASHED_WAITING_RESTART"_api);
  }
  const OtaImageTag staged = ota.stagedTag();
  self.beginOwnedHeapLifecycle(self.otaHeap_,
                               HeapLifecycleEvent::OTA_FLASH_BEGIN);
  const OtaResult result = ota.commit();
  self.finishOwnedHeapLifecycle(
      self.otaHeap_, result == OtaResult::OK ? HeapLifecycleResult::SUCCESS
                                             : HeapLifecycleResult::FAILURE);
  // A retried flash after a failed restart request asks for the restart again.
  if (result != OtaResult::OK && result != OtaResult::COMMITTED) {
    return sendError(request, otaResultHttpStatus(result),
                     ApiToken::named(otaResultName(result)),
                     nullptr, ApiToken::named(otaResultName(result)));
  }
  if (result == OtaResult::OK) {
    self.log(DebugCategory::UPDATE, DebugCode::OTA_FLASH_COMMITTED,
             static_cast<int32_t>(staged.packed));
  }

  noteRestartCause(RestartCause::UPDATE);
  // The restart runs through the ordinary maintenance lease after the shot
  // (if any) ends. The control task will not open K1 to make way for it.
  WebCommand command;
  command.type = WebCommandType::RESTART;
  command.requestId = self.allocateRequestId();
  if (!self.callbacks_.enqueueWebCommand(command)) {
    // The boot slot is already switched, so the new firmware comes up on the
    // next restart however it happens.
    return sendError(request, STATUS_UNAVAILABLE, "CONTROL_QUEUE_FULL"_api,
                     nullptr, "OTA_IMAGE_FLASHED_RESTART"_api);
  }
  self.otaRestartRequestedAtMs_.store(millis(), std::memory_order_relaxed);
  self.otaRestartPending_.store(true, std::memory_order_release);
  return self.sendOtaSnapshot(request, STATUS_ACCEPTED);
}

esp_err_t OpenBrewByWeightNetwork::otaAbortWork(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.authorizeOtaRequest(request)) {
    return sendError(request, STATUS_UNAUTHORIZED, "DEVICE_PASSWORD_INVALID"_api,
                     nullptr, "DEVICE_PASSWORD_OR_UNLOCK_REQUIRED"_api);
  }
  if (!controlAllowsConfiguration(self.controlGate())) {
    return sendError(request, STATUS_CONFLICT, "CONFIG_LOCKED_DURING_ACTIVE_CYCLE"_api,
                     nullptr, "OTA_UPDATE_REQUIRES_READY"_api);
  }
  self.beginOwnedHeapLifecycle(self.otaHeap_, HeapLifecycleEvent::OTA_ABORT);
  const OtaResult result = OpenBrewByWeightOta::instance().discard();
  self.finishOwnedHeapLifecycle(self.otaHeap_, result == OtaResult::OK
      ? HeapLifecycleResult::SUCCESS : HeapLifecycleResult::FAILURE);
  if (result != OtaResult::OK) {
    return sendError(request, otaResultHttpStatus(result),
                     ApiToken::named(otaResultName(result)), nullptr,
                     ApiToken::named(otaResultName(result)));
  }
  return self.sendOtaSnapshot(request, STATUS_OK);
}

void OpenBrewByWeightNetwork::serviceOtaRollback(uint32_t now) {
  // A committed image boots on the next restart however it happens, so a
  // restart the control task never granted must not leave the panel stuck
  // claiming one is on the way.
  if (otaRestartPending_.load(std::memory_order_acquire) &&
      static_cast<uint32_t>(
          now - otaRestartRequestedAtMs_.load(std::memory_order_relaxed)) >=
          OTA_RESTART_GIVE_UP_MS) {
    otaRestartPending_.store(false, std::memory_order_release);
    serialTraceCategory(LogLevel::WARNING, DebugCategory::UPDATE,
                        "ota: the restart never happened; restart manually to use the "
                        "flashed image");
  }

  OpenBrewByWeightOta &ota = OpenBrewByWeightOta::instance();
  if (!otaRollbackLogged_ && ota.rolledBackImage()[0] != '\0') {
    otaRollbackLogged_ = true;
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::UPDATE,
                         "ota: the last update failed and rolled back: image=%.16s", ota.rolledBackImage());
  }
  const ControlGateSnapshot control = controlGate();
  // Never wait behind an HTTP upload's OTA mutex in this watchdog task.
  ota.expireSession(now, controlAllowsConfiguration(control), false);
  const OtaPublishedState otaStatus = ota.publishedState();
  if (otaStatus.rejected || otaStatus.confirmed || otaStatus.busy) return;
  const OtaBootStatus boot = ota.serviceBoot(now,
      control.bootState == BootState::READY && startupComplete_ && server_ != nullptr,
      control.activeCycle || control.machineRunning || control.physicalActivatorOn,
      control.relayClosed,
      scaleConnectingOrUp_.load(std::memory_order_relaxed),
      {OTA_CONFIRM_MIN_UPTIME_MS, OTA_CONFIRM_DEADLINE_MS});
  if (strcmp(otaBootReason_, boot.reason) != 0 || otaBootLastError_ != boot.lastError) {
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::UPDATE,
                         "ota: boot=%ld reason=%s attempts=%lu error=%ld",
                  static_cast<long>(boot.state), boot.reason,
                  static_cast<unsigned long>(boot.attempts), static_cast<long>(boot.lastError));
    otaBootReason_ = boot.reason;
    otaBootLastError_ = boot.lastError;
  }
  if (ota.runningImageConfirmed()) {
    log(DebugCategory::UPDATE, strcmp(boot.reason, "NO_ROLLBACK") == 0
        ? DebugCode::OTA_ROLLBACK_FAILED : DebugCode::OTA_IMAGE_CONFIRMED);
    return;
  }
  if (!ota.runningImageRejected()) return;
  log(DebugCategory::UPDATE, DebugCode::OTA_ROLLBACK_ARMED,
      static_cast<int32_t>(now / 1000U));
  serialTraceCategory(LogLevel::WARNING, DebugCategory::UPDATE,
                      "ota: no Web UI after the update; rolling back on restart");
  noteRestartCause(RestartCause::ROLLBACK);
  otaRollbackRestartPending_ = true;
  restartPending_ = true;
  restartRequestedAtMs_ = now;
}

}  // namespace openbrewbyweight
