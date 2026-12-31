// Chooses the access point while the station connects, with the rules of
// OpenBrewByWeightWifiJoin.h, and logs why. Network task only.

void OpenBrewByWeightNetwork::stopStaSearch() {
  if (!staSearchRunning_) return;
  (void)esp_wifi_scan_stop();
  wifidrv::scanDelete();
  staSearchRunning_ = false;
}

void OpenBrewByWeightNetwork::startStaJoin(const char *ssid) {
  if (!staUsualApLoaded_) {
    staUsualAp_ = loadWifiUsualAp();
    staUsualApLoaded_ = true;
  }
  stopStaSearch();  // of an attempt this one replaces, maybe for another network
  staJoin_.begin(staUsualAp_, ssid);
  if (staJoin_.usual().channel != 0) {
    char usual[18] = {};
    formatWifiMac(staUsualAp_.bssid, usual, sizeof(usual));
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::NETWORK,
                         "Wi-Fi choice: searching, the usual access point is ch %u %s",
                         staUsualAp_.channel, usual);
  } else {
    serialTraceCategory(LogLevel::INFO, DebugCategory::NETWORK,
                        "Wi-Fi choice: searching, no usual access point yet");
  }
  startStaJoinStep(millis());
}

// With the saved network, to that access point or, without one, to the
// strongest the driver finds by itself.
bool OpenBrewByWeightNetwork::associateStation(const wifidrv::StaAccessPoint *ap) {
  const NetworkSettingsSnapshot settings = networkSettingsSnapshot();
  wifidrv::StaticIpv4 address = {};
  const bool staticIp = settings.staIpMode == static_cast<uint8_t>(StaIpMode::STATIC);
  if (staticIp) {
    memcpy(address.ip, settings.staIp, 4);
    memcpy(address.gateway, settings.staGateway, 4);
    memcpy(address.netmask, settings.staNetmask, 4);
    memcpy(address.dns1, settings.staDns1, 4);
    memcpy(address.dns2, settings.staDns2, 4);
  }
  return wifidrv::staConnect(settings.staSsid, settings.staOpen ? nullptr : settings.staPassword,
                             staticIp ? &address : nullptr, ap);
}

// Starts the search or the try that staJoin_ asks for. A search the driver
// refuses reads as SCAN_FAILED, and counts as one that heard nothing.
void OpenBrewByWeightNetwork::startStaJoinStep(uint32_t now) {
  staJoinStepAtMs_ = now;
  if (staJoin_.searching()) {
    const bool look = staJoin_.step() == WifiJoinStep::LOOK;
    (void)wifidrv::scanStart(networkSettingsSnapshot().staSsid,
                             look ? staJoin_.usual().channel : 0);
    staSearchRunning_ = true;
    return;
  }
  bool asked = false;
  if (staJoin_.step() == WifiJoinStep::JOIN) {
    const WifiCandidate &target = staJoin_.target();
    char bssid[18] = {};
    formatWifiMac(target.bssid, bssid, sizeof(bssid));
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::NETWORK,
                         "Wi-Fi choice: joining ch %u %s at %d dBm, choice %u of %u, try %u",
                         target.channel, bssid, target.rssi, staJoin_.choice(),
                         static_cast<unsigned>(staJoin_.count()), target.tries + 1U);
    const wifidrv::StaAccessPoint ap{target.bssid, target.channel};
    asked = associateStation(&ap);
  } else if (staJoin_.step() == WifiJoinStep::DRIVER) {
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::NETWORK,
                         "Wi-Fi choice: none to join after %u searches and %u looks at the "
                         "usual channel, the driver tries by itself",
                         staJoin_.searches(), staJoin_.looks());
    asked = associateStation(nullptr);
  }
  if (asked) return;
  if (staJoin_.active())
    serialTraceCategory(LogLevel::WARNING, DebugCategory::NETWORK,
                        "WiFi STA connect request failed");
  staJoin_.cancel();
  wifidrv::staDisconnect();
  setStaState(StaState::DISCONNECTED);
  finishOwnedHeapLifecycle(wifiHeap_, HeapLifecycleResult::FAILURE);
}

// Only while the station connects: a joined one never searches. Reads the clock
// itself: an attempt begun earlier in the same pass is newer than the pass.
void OpenBrewByWeightNetwork::serviceStaJoin() {
  if (!staJoin_.active()) return;
  const uint32_t now = millis();
  if (!wifidrv::staJoining()) {  // an IP address, or something else ended the attempt
    if (wifidrv::staConnected()) return;
    stopStaSearch();
    // The driver's own try ends with its own rows, every time the router is off.
    if (staJoin_.step() != WifiJoinStep::DRIVER)
      serialTraceCategoryf(LogLevel::INFO, DebugCategory::NETWORK,
                           "Wi-Fi choice: stopped while %s, after %u searches and %u looks",
                           staJoin_.searching() ? "searching" : "joining", staJoin_.searches(),
                           staJoin_.looks());
    staJoin_.cancel();
    return;
  }
  const uint32_t elapsedMs = now - staJoinStepAtMs_;
  if (staJoin_.searching()) {
    if (!staSearchRunning_) {
      if (elapsedMs >= WIFI_JOIN_LOOK_EVERY_MS) startStaJoinStep(now);
    } else if (wifidrv::scanComplete() != wifidrv::SCAN_RUNNING ||
               elapsedMs >= (staJoin_.step() == WifiJoinStep::LOOK ? STA_LOOK_TIMEOUT_MS
                                                                   : STA_SEARCH_TIMEOUT_MS)) {
      finishStaSearch(now);
    }
    return;
  }
  const uint8_t reason = wifidrv::takeStaJoinFailure();
  if (reason == 0 || staJoin_.step() != WifiJoinStep::JOIN) return;
  const WifiCandidate failed = staJoin_.target();
  const char *const name = wifiDisconnectReasonName(reason);
  char bssid[18] = {};
  formatWifiMac(failed.bssid, bssid, sizeof(bssid));
  serialTraceCategoryf(LogLevel::WARNING, DebugCategory::NETWORK,
                       "Wi-Fi choice: ch %u %s at %d dBm refused or lost the join after %lu ms, "
                       "reason=%u %s", failed.channel, bssid, failed.rssi,
                       static_cast<unsigned long>(elapsedMs), reason, name);
  staJoin_.failed(reason);
  if (staJoin_.active()) {
    startStaJoinStep(now);
    return;
  }
  serialTraceCategoryf(LogLevel::WARNING, DebugCategory::NETWORK,
                       "Wi-Fi choice: tried %u access points, none joined", staJoin_.choice());
  wifidrv::staJoinFailed(reason);
}

void OpenBrewByWeightNetwork::finishStaSearch(uint32_t now) {
  const uint32_t tookMs = now - staJoinStepAtMs_;
  const bool look = staJoin_.step() == WifiJoinStep::LOOK;
  const int16_t records = wifidrv::scanComplete();
  const bool finished = records >= 0;
  if (records == wifidrv::SCAN_RUNNING) (void)esp_wifi_scan_stop();
  // Without a password only an open network joins; with one, WPA2 or newer.
  const bool open = networkSettingsSnapshot().staOpen;
  wifi_ap_record_t ap = {};
  // Strongest first. Only the first ones and the usual one get a row.
  for (int16_t at = 0; at < records && wifidrv::scanNext(ap); ++at) {
    const bool fits = open ? ap.authmode == WIFI_AUTH_OPEN : ap.authmode >= WIFI_AUTH_WPA2_PSK;
    if (fits) staJoin_.heard(ap.bssid, ap.primary, ap.rssi);
    const bool usual = memcmp(ap.bssid, staJoin_.usual().bssid, sizeof(ap.bssid)) == 0;
    if (!usual && static_cast<size_t>(at) >= WIFI_JOIN_CANDIDATES) continue;
    char bssid[18] = {};
    formatWifiMac(ap.bssid, bssid, sizeof(bssid));
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::NETWORK,
                         "Wi-Fi choice: heard ch %u %s at %d dBm%s%s", ap.primary, bssid, ap.rssi,
                         usual ? ", the usual one" : "", fits ? "" : ", its security doesn't match");
  }
  wifidrv::scanDelete();
  staSearchRunning_ = false;
  staJoin_.searched();
  serialTraceCategoryf(
      finished ? LogLevel::INFO : LogLevel::WARNING, DebugCategory::NETWORK,
      "Wi-Fi choice: %s %u %s in %lu ms, %u access points so far%s%s",
      look ? "look" : "search", look ? staJoin_.looks() : staJoin_.searches(),
      finished ? "done" : "failed", static_cast<unsigned long>(tookMs),
      static_cast<unsigned>(staJoin_.count()),
      staJoin_.usualMissing() ? ", the usual one is missing" : "",
      scaleHuntRfActive_.load(std::memory_order_relaxed) ? ", scale search on" : "");
  // The next look waits WIFI_JOIN_LOOK_EVERY_MS from this one, to outlast a busy moment.
  if (!look || staJoin_.step() != WifiJoinStep::LOOK) startStaJoinStep(now);
}

// Why the station is on this access point and not on another, and which one to
// look for the next time.
void OpenBrewByWeightNetwork::logStaChoice(const wifi_ap_record_t &ap, uint32_t now) {
  char why[88] = {};
  if (!staJoin_.active()) {
    snprintf(why, sizeof(why), "the driver joined again by itself");
  } else if (staJoin_.step() == WifiJoinStep::DRIVER) {
    snprintf(why, sizeof(why), "the driver found it, the searches didn't");
  } else if (staJoin_.choice() > 1) {
    // The strongest is the one that failed first.
    const WifiCandidate *first = nullptr;
    for (size_t i = 0; i < staJoin_.count(); ++i) {
      const WifiCandidate &each = staJoin_.candidate(i);
      if (each.tries != 0 && (first == nullptr || each.rssi > first->rssi)) first = &each;
    }
    if (first != nullptr)
      snprintf(why, sizeof(why), "ch %u at %d dBm was stronger and failed %u times, reason=%u %s",
               first->channel, first->rssi, first->tries, first->reason,
               wifiDisconnectReasonName(first->reason));
  } else if (staJoin_.usualMissing()) {
    snprintf(why, sizeof(why), "the usual one, ch %u, wasn't heard in %u searches and %u looks",
             staJoin_.usual().channel, staJoin_.searches(), staJoin_.looks());
  } else {
    snprintf(why, sizeof(why), "the strongest of %u", static_cast<unsigned>(staJoin_.count()));
  }
  serialTraceCategoryf(ap.rssi <= LINK_SIGNAL_WEAK_DBM ? LogLevel::WARNING : LogLevel::INFO,
                       DebugCategory::NETWORK,
                       "Wi-Fi choice: ch %u at %d dBm, %s, %lu ms", ap.primary, ap.rssi, why,
                       static_cast<unsigned long>(now - staConnectStartedAtMs_));
  if (!staJoin_.active()) return;  // this link chose nothing
  WifiUsualAp joined;
  copyCString(joined.ssid, sizeof(joined.ssid), reinterpret_cast<const char *>(ap.ssid));
  std::copy(std::begin(ap.bssid), std::end(ap.bssid), joined.bssid);
  joined.channel = ap.primary;
  const WifiUsualAp before = staUsualAp_;
  staJoin_.remember(staUsualAp_, joined, ap.rssi);
  if (memcmp(&before, &staUsualAp_, sizeof(before)) == 0) return;
  staUsualApUnsaved_ = true;
  if (staUsualAp_.missed != 0)
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::NETWORK,
                         "Wi-Fi choice: the usual one is missing, %u of %u before it's forgotten",
                         staUsualAp_.missed, WIFI_USUAL_MISSES);
  else if (before.missed + 1U == WIFI_USUAL_MISSES && staJoin_.usualMissing() &&
           memcmp(before.bssid, ap.bssid, sizeof(ap.bssid)) != 0)
    serialTraceCategoryf(LogLevel::INFO, DebugCategory::NETWORK,
                         "Wi-Fi choice: the usual one, ch %u, was missing %u times in a row, "
                         "forgotten", before.channel, WIFI_USUAL_MISSES);
}

// One try: without it, the next start only searches without knowing which is missing.
void OpenBrewByWeightNetwork::saveUsualAp() {
  staUsualApUnsaved_ = false;
  char bssid[18] = {};
  formatWifiMac(staUsualAp_.bssid, bssid, sizeof(bssid));
  const bool saved = saveWifiUsualAp(staUsualAp_);
  // Its own row already told these.
  if (saved && (staUsualAp_.channel == 0 || staUsualAp_.missed != 0)) return;
  serialTraceCategoryf(saved ? LogLevel::INFO : LogLevel::WARNING, DebugCategory::NETWORK,
                       "Wi-Fi choice: %s ch %u %s as the usual access point",
                       saved ? "saved" : "couldn't save", staUsualAp_.channel, bssid);
}
