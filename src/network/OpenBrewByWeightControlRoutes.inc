// Machine control routes: the virtual paddle, rinse, stop, forced pulse,
// inferred-state override and guided cleaning. Each validates the request,
// then queues one command for control, which owns the machine.

esp_err_t OpenBrewByWeightNetwork::paddleHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.requireAdminUnlock(request)) {
    return ESP_OK;
  }
  const esp_err_t bodyStatus =
      self.lockJsonBody(request, nullptr, "JSON_BODY_REQUIRED");
  if (bodyStatus != ESP_OK) {
    return bodyStatus;
  }
  cJSON *root = parseJsonDocument(self.workBuf_->requestBody);
  bool on = false;
  static const char *const fields[] = {"on"};
  const bool parsed = root != nullptr &&
                      jsonHasOnlyUniqueFields(root, fields, 1) &&
                      jsonBoolean(root, "on", on);
  if (root != nullptr) {
    cJSON_Delete(root);
  }
  self.unlockJsonBody();
  if (!parsed) {
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_FIELD",
                     nullptr, "FIELD_ON_MUST_BE_BOOLEAN");
  }
  ControlGateSnapshot status = self.controlGate();
  if (on && !REMOTE_MACHINE_CONTROL_ENABLED) {
    return sendError(request, "403 Forbidden", "REMOTE_CONTROL_DISABLED",
                     nullptr, "REMOTE_CONTROL_DISABLED");
  }
  const bool allowed = on ? self.webUiConfigurationAllowed(request, status)
                          : (status.activeCycle &&
                             status.source == ControlSource::WEB);
  if (!allowed) {
    return sendError(request, STATUS_CONFLICT, "CONTROL_STATE_CONFLICT",
                     nullptr, "CONTROL_STATE_CONFLICT");
  }
  WebCommand command;
  command.type = on ? WebCommandType::REMOTE_ON : WebCommandType::REMOTE_OFF;
  command.requestId = self.allocateRequestId();
  command.unsafeWebUiOverride = self.webUiOverrideAllowed(request);
  if (!self.callbacks_.enqueueWebCommand(command)) {
    return sendError(request, STATUS_UNAVAILABLE, "CONTROL_QUEUE_FULL",
                     nullptr, "CONTROL_QUEUE_FULL");
  }
  return self.sendAccepted(request, command.requestId);
}

esp_err_t OpenBrewByWeightNetwork::rinseHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.requireAdminUnlock(request)) {
    return ESP_OK;
  }
  ControlGateSnapshot status = self.controlGate();
  if (!REMOTE_MACHINE_CONTROL_ENABLED) {
    return sendError(request, "403 Forbidden", "REMOTE_CONTROL_DISABLED",
                     nullptr, "REMOTE_CONTROL_DISABLED");
  }
  if (!self.webUiConfigurationAllowed(request, status)) {
    return sendError(request, STATUS_CONFLICT, "CONTROL_STATE_CONFLICT",
                     nullptr, "RINSE_REQUIRES_READY");
  }
  return self.enqueueAcceptedCommand(request, WebCommandType::RINSE,
                                self.webUiOverrideAllowed(request),
                                nullptr, nullptr, "CONTROL_QUEUE_FULL");
}

esp_err_t OpenBrewByWeightNetwork::stopHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.requireAdminUnlock(request)) {
    return ESP_OK;
  }
  ControlGateSnapshot status = self.controlGate();
  if (!status.activeCycle || !status.machineRunning) {
    return sendError(request, STATUS_CONFLICT, "CONTROL_STATE_CONFLICT",
                     nullptr, "NO_ACTIVE_SHOT");
  }
  return self.enqueueAcceptedCommand(request, WebCommandType::STOP, false,
                                nullptr, nullptr, "CONTROL_QUEUE_FULL");
}

esp_err_t OpenBrewByWeightNetwork::forcePulseHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (!self.requireAdminUnlock(request)) {
    return ESP_OK;
  }
  if (!REMOTE_MACHINE_CONTROL_ENABLED) {
    return sendError(request, "403 Forbidden", "REMOTE_CONTROL_DISABLED",
                     nullptr, "REMOTE_CONTROL_DISABLED");
  }
#if OPEN_BREW_BY_WEIGHT_MACHINE_TYPE == 0
  if (OPEN_BREW_BY_WEIGHT_MACHINE_TYPE == 0) {
    return sendError(request, STATUS_CONFLICT, "MACHINE_TYPE_UNSUPPORTED",
                     nullptr, "MACHINE_TYPE_UNSUPPORTED");
  }
#endif
  const esp_err_t bodyStatus =
      self.lockJsonBody(request, nullptr, "EMPTY_JSON_REQUIRED");
  if (bodyStatus != ESP_OK) {
    return bodyStatus;
  }
  cJSON *root = parseJsonDocument(self.workBuf_->requestBody);
  static const char *const noFields[] = {nullptr};
  const bool parsed = root != nullptr &&
                      jsonHasOnlyUniqueFields(root, noFields, 0);
  if (root != nullptr) {
    cJSON_Delete(root);
  }
  self.unlockJsonBody();
  if (!parsed) {
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_REQUEST",
                     nullptr, "FORCED_PULSE_REQUIRES_EMPTY_OBJECT");
  }
  return self.enqueueAcceptedCommand(request, WebCommandType::FORCE_SWITCH_PULSE,
                                false, nullptr, nullptr, "CONTROL_QUEUE_FULL");
}

esp_err_t OpenBrewByWeightNetwork::stateOverrideHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  if (OPEN_BREW_BY_WEIGHT_MACHINE_TYPE != 1) {
    return sendError(request, STATUS_CONFLICT, "MACHINE_TYPE_UNSUPPORTED",
                     nullptr, "STATE_OVERRIDE_SWITCH_ONLY");
  }
  const esp_err_t bodyStatus =
      self.lockJsonBody(request, nullptr, "JSON_BODY_REQUIRED");
  if (bodyStatus != ESP_OK) {
    return bodyStatus;
  }
  cJSON *root = parseJsonDocument(self.workBuf_->requestBody);
  char state[8] = {};
  static const char *const fields[] = {"state"};
  const bool parsed = root != nullptr &&
                      jsonHasOnlyUniqueFields(root, fields, 1) &&
                      jsonString(root, "state", state, sizeof(state), false);
  if (root != nullptr) {
    cJSON_Delete(root);
  }
  self.unlockJsonBody();
  if (!parsed || (strcmp(state, "off") != 0 && strcmp(state, "on") != 0)) {
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_FIELD",
                     nullptr, "STATE_FIELD_INVALID");
  }
  WebCommand command;
  command.type = strcmp(state, "off") == 0 ? WebCommandType::STATE_OVERRIDE_OFF
                                           : WebCommandType::STATE_OVERRIDE_ON;
  command.requestId = self.allocateRequestId();
  if (!self.callbacks_.enqueueWebCommand(command)) {
    return sendError(request, STATUS_UNAVAILABLE, "CONTROL_QUEUE_FULL",
                     nullptr, "CONTROL_QUEUE_FULL");
  }
  return self.sendAccepted(request, command.requestId);
}

// Guided cleaning never starts water itself (the barista's paddle or press
// does), so it is not gated by remote machine control. Control decides.
// Only a new cleaning needs Admin: a page reopened meanwhile, its unlock gone
// with the old one, can still stop the run, finish it or rinse the cleaner out.
esp_err_t OpenBrewByWeightNetwork::cleaningHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  const esp_err_t bodyStatus =
      self.lockJsonBody(request, nullptr, "JSON_BODY_REQUIRED");
  if (bodyStatus != ESP_OK) {
    return bodyStatus;
  }
  cJSON *root = parseJsonDocument(self.workBuf_->requestBody);
  char action[8] = {};
  static const char *const fields[] = {"action"};
  const bool parsed = root != nullptr &&
                      jsonHasOnlyUniqueFields(root, fields, 1) &&
                      jsonString(root, "action", action, sizeof(action), false);
  if (root != nullptr) {
    cJSON_Delete(root);
  }
  self.unlockJsonBody();
  static const char *const actions[] = {"start", "rinse", "confirm", "stop"};
  size_t index = 0;
  while (parsed && index < 4 && strcmp(action, actions[index]) != 0) ++index;
  if (!parsed || index == 4) {
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_FIELD",
                     nullptr, "ACTION_FIELD_INVALID");
  }
  if (index == 0 && !self.requireAdminUnlock(request)) {
    return ESP_OK;
  }
  return self.enqueueAcceptedCommand(
      request, static_cast<WebCommandType>(static_cast<uint8_t>(WebCommandType::CLEANING_START) + index),
      false, nullptr, nullptr, "CONTROL_QUEUE_FULL");
}
