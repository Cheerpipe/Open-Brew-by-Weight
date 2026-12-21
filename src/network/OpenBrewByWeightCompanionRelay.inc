// Signed Web UI relay, controller side (docs/COMPANION_LINK.md#relay), every
// build: the handshake that derives Kr, the admission of each relayed request
// and the per-socket browser identity it records. httpd owns all of it;
// g_companion.relay and g_relayIdentities are guarded by dataMux_.

namespace openbrewbyweight {

// GET answers the challenge rb; POST proves the pairing secret over rb and the
// companion's nonce, and both sides derive Kr. Works without the link; rb
// rotates only after a successful POST.
esp_err_t OpenBrewByWeightNetwork::companionRelayHandler(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  char address[COMPANION_ADDRESS_TEXT];
  if (!companionRelayPeerAllowed(companionPeer(httpd_req_to_sockfd(request), address),
                                 socketServedBySoftAp(httpd_req_to_sockfd(request))))
    return sendError(request, STATUS_FORBIDDEN, "COMPANION_PEER"_api,
                     nullptr, "RELAY_LOCAL_NETWORK_ONLY"_api);
  uint8_t rb[COMPANION_NONCE_BYTES];
  char json[176] = {};
  size_t used = 0;
  if (request->method == HTTP_GET) {
    bool paired;
    {
      TaskLockGuard lock(dataMux_);
      CompanionRelay &relay = g_companion.relay;
      paired = g_companion.stored.paired != 0;
      if (paired && !relay.challengeSet) esp_fill_random(relay.challenge, sizeof(relay.challenge));
      relay.challengeSet |= paired;
      memcpy(rb, relay.challenge, sizeof(rb));
    }
    if (!paired)
      return sendError(request, STATUS_NOT_FOUND, "COMPANION_NOT_PAIRED"_api,
                       nullptr, "COMPANION_NOT_PAIRED"_api);
    used = static_cast<size_t>(snprintf(json, sizeof(json), "{\"challenge\":\""));
    (void)appendBase64(json, sizeof(json), used, rb, sizeof(rb));
    snprintf(json + used, sizeof(json) - used, "\",\"protocol\":%lu}",
             static_cast<unsigned long>(COMPANION_PROTOCOL));
    return sendJson(request, STATUS_OK, json);
  }
  if (!requireJsonContentType(request))
    return sendError(request, STATUS_UNSUPPORTED_MEDIA, "UNSUPPORTED_MEDIA_TYPE"_api,
                     nullptr, "RELAY_CONTENT_TYPE_REQUIRED"_api);
  const esp_err_t body = self.lockJsonBody(request, nullptr, "OTA_JSON_REQUEST_REQUIRED");
  if (body != ESP_OK) return body;
  static const char *const fields[] = {"id", "nonce", "mac"};
  char id[COMPANION_ID_TEXT] = {}, nonceText[32] = {}, macText[48] = {};
  uint8_t nc[COMPANION_NONCE_BYTES], mac[32], expected[32];
  cJSON *root = parseJsonDocument(self.workBuf_->requestBody);
  const bool valid = root != nullptr && jsonHasOnlyUniqueFields(root, fields, 3) &&
                     jsonString(root, "id", id, sizeof(id), false) && companionIdValid(id) &&
                     jsonString(root, "nonce", nonceText, sizeof(nonceText), false) &&
                     companionBase64Decode(nonceText, nc, sizeof(nc)) &&
                     jsonString(root, "mac", macText, sizeof(macText), false) &&
                     companionBase64Decode(macText, mac, sizeof(mac));
  if (root != nullptr) cJSON_Delete(root);
  self.unlockJsonBody();
  if (!valid)
    return sendError(request, STATUS_BAD_REQUEST, "INVALID_REQUEST"_api,
                     nullptr, "RELAY_FIELDS_INVALID"_api);
  uint8_t secret[COMPANION_SECRET_BYTES] = {};
  CompanionHello verdict;
  {
    TaskLockGuard lock(dataMux_);
    CompanionRelay &relay = g_companion.relay;
    verdict = companionHelloVerdict(g_companion.stored, id, COMPANION_LINK_PROTOCOL);
    if (verdict == CompanionHello::CHALLENGE && !relay.challengeSet) {
      esp_fill_random(relay.challenge, sizeof(relay.challenge));
      relay.challengeSet = true;
    }
    memcpy(rb, relay.challenge, sizeof(rb));
    memcpy(secret, verdict == CompanionHello::ERASE ? g_companion.stored.forgottenSecret
                                                    : g_companion.stored.secret,
           sizeof(secret));
  }
  if (verdict == CompanionHello::ERASE) {
    // A forgotten companion learns to delete its pairing, as on the link.
    const bool signedErase = companionHandshakeMac(secret, 'E', nc, nullptr, expected);
    memset(secret, 0, sizeof(secret));
    if (signedErase) {
      // The sentence lives in the generated catalog table like every
      // other reason-coded prose (docs/INTEGRATION_API.md); a miss (the
      // build prevents one) falls back to the reason code, never null.
      const char *forgotten = errorReasonText("COMPANION_FORGOTTEN");
      if (forgotten == nullptr) forgotten = "COMPANION_FORGOTTEN";
      used = static_cast<size_t>(snprintf(
          json, sizeof(json),
          "{\"error\":\"COMPANION_NOT_PAIRED\",\"message\":\"%s\","
          "\"erase\":\"", forgotten));
      (void)appendBase64(json, sizeof(json), used, expected, sizeof(expected));
      snprintf(json + used, sizeof(json) - used, "\"}");
      return sendJson(request, STATUS_NOT_FOUND, json);
    }
  }
  if (verdict != CompanionHello::CHALLENGE) {
    memset(secret, 0, sizeof(secret));
    return sendError(request, STATUS_NOT_FOUND, "COMPANION_NOT_PAIRED"_api,
                     nullptr, "COMPANION_NOT_PAIRED_WITH_PEER"_api);
  }
  uint8_t key[32], bodyKey[32];
  const bool proven = companionHandshakeMac(secret, 'R', rb, nc, expected) &&
                      companionSame(mac, expected, sizeof(mac)) &&
                      companionHandshakeMac(secret, 'Q', rb, nc, mac) &&
                      companionSessionKey(secret, {rb, nc}, key, "obbw-relay-v1") &&
                      companionBodyKey(key, bodyKey);
  memset(secret, 0, sizeof(secret));
  if (!proven) {
    memset(key, 0, sizeof(key));
    memset(bodyKey, 0, sizeof(bodyKey));
    {
      TaskLockGuard lock(dataMux_);
      ++g_companion.authFailures;
    }
    static RefusalLog log;
    if (const uint32_t count = log.due())
      serialTraceCategoryf(LogLevel::WARNING, DebugCategory::COMPANION,
                           "Companion relay refused %lu handshake(s): authentication failed",
                           static_cast<unsigned long>(count));
    return sendError(request, STATUS_UNAUTHORIZED, "COMPANION_AUTH"_api,
                     nullptr, "COMPANION_AUTH"_api);
  }
  bool first, ui, link;
  {
    TaskLockGuard lock(dataMux_);
    CompanionRelay &relay = g_companion.relay;
    first = !relay.ready;
    memcpy(relay.key, key, sizeof(key));
    memcpy(relay.bodyKey, bodyKey, sizeof(bodyKey));
    relay.ready = true;
    relay.usedAtMs = millis();
    relay.window = CompanionRelayWindow{};
    ++relay.generation;
    esp_fill_random(relay.challenge, sizeof(relay.challenge));
    ui = g_companion.stored.uiOff == 0;
    // Q5: the link opens only for a feature that needs it: the La Marzocco
    // route (Linea Micra builds), the diagnostic log or the archive (every build).
    link = (kCompanionLm && g_companion.stored.lmSwitch != 0) ||
           g_companion.stored.logSwitch != 0 || g_companion.stored.archiveSwitch != 0;
  }
  memset(key, 0, sizeof(key));
  memset(bodyKey, 0, sizeof(bodyKey));
  used = static_cast<size_t>(snprintf(json, sizeof(json), "{\"mac\":\""));
  (void)appendBase64(json, sizeof(json), used, mac, sizeof(mac));
  snprintf(json + used, sizeof(json) - used, "\",\"ui\":%s,\"link\":%s}", ui ? "true" : "false",
           link ? "true" : "false");
  if (first) serialTraceCategoryf(LogLevel::INFO, DebugCategory::COMPANION,
                                  "Companion relay ready at %s", address);
  return sendJson(request, STATUS_OK, json);
}

// Without X-OBBW-Relay the request is direct and only clears its socket's
// identity. With it: a local peer, a well-formed header, Kr's MAC over the
// request, a fresh q and the Web UI switch on; the seals on the session and
// device-password values open under Kb, and the socket's identity becomes the
// header's browser until its next request, with the opened credentials staged
// for this request's handlers. noinline: its frame is gone before the handler
// runs.
__attribute__((noinline)) bool OpenBrewByWeightNetwork::relayAdmit(httpd_req_t *request) {
  OpenBrewByWeightNetwork &self = *instance_;
  const int fd = httpd_req_to_sockfd(request);
  const size_t length = httpd_req_get_hdr_value_len(request, "X-OBBW-Relay");
  if (length == 0) {
    self.relayIdentityClear(fd);
    return true;
  }
  char text[COMPANION_RELAY_HEADER_TEXT] = {},
       session[COMPANION_RELAY_SECRET_TEXT] = {}, address[COMPANION_ADDRESS_TEXT];
  const size_t sessionLength = httpd_req_get_hdr_value_len(request, "X-WebUI-Session");
  size_t passwordLength = httpd_req_get_hdr_value_len(request, "X-Device-Password");
  CompanionRelayHeader header;
  HttpStatus status = STATUS_BAD_REQUEST;
  ApiToken code = "RELAY_INVALID"_api;
  const char *reason = "a malformed relay header";
  bool early = false;
  if (!companionRelayPeerAllowed(companionPeer(fd, address), socketServedBySoftAp(fd))) {
    status = STATUS_FORBIDDEN;
    code = "COMPANION_PEER"_api;
    reason = "a relay from outside the local network or over the SoftAP";
  } else if (length < sizeof(text) &&
             httpd_req_get_hdr_value_str(request, "X-OBBW-Relay", text, sizeof(text)) == ESP_OK &&
             companionRelayParse(text, header) && sessionLength < sizeof(session) &&
             (sessionLength == 0 || httpd_req_get_hdr_value_str(request, "X-WebUI-Session", session,
                                                                sizeof(session)) == ESP_OK)) {
    char password[COMPANION_RELAY_SECRET_TEXT] = {};
    if (passwordLength >= sizeof(password) ||
        (passwordLength > 0 &&
         httpd_req_get_hdr_value_str(request, "X-Device-Password", password,
                                     sizeof(password)) != ESP_OK))
      passwordLength = sizeof(password);  // unreadable: refuse below
    uint8_t key[32], bodyKey[32], mac[32];
    uint32_t generation;
    bool ready;
    {
      TaskLockGuard lock(dataMux_);
      ready = g_companion.relay.ready;
      generation = g_companion.relay.generation;
      memcpy(key, g_companion.relay.key, sizeof(key));
      memcpy(bodyKey, g_companion.relay.bodyKey, sizeof(bodyKey));
    }
    // The seals open outside the lock; what they carry belongs to this
    // request's q, which the replay window admits exactly once. The key that
    // opened them stays with the request: an OTA job may run after a newer
    // relay handshake, and its body and answer still belong to these keys.
    char sessionText[WEB_ACCESS_TOKEN_TEXT] = {}, passwordText[WIFI_PASSWORD_CAPACITY] = {};
    uint8_t sessionToken[WEB_ACCESS_TOKEN_BYTES], admitted[32];
    memcpy(admitted, bodyKey, sizeof(admitted));
    const bool sessionSealed = sessionLength > 0, passwordSealed = passwordLength > 0;
    const bool signatureOk =
        ready && companionRelayMac(key, http_method_str(static_cast<http_method>(request->method)),
                                   request->uri, header, session, mac) &&
        companionSame(mac, header.mac, COMPANION_RELAY_MAC_BYTES);
    const bool sealsOk =
        !signatureOk ||
        ((!sessionSealed ||
          (companionOpenSecret(bodyKey, COMPANION_RELAY_CTX_SESSION, header.sequence,
                               session, sessionText, sizeof(sessionText)) &&
           parseWebAccessToken(sessionText, sessionToken))) &&
         (!passwordSealed ||
          companionOpenSecret(bodyKey, COMPANION_RELAY_CTX_PASSWORD, header.sequence,
                              password, passwordText, sizeof(passwordText))));
    memset(key, 0, sizeof(key));
    memset(bodyKey, 0, sizeof(bodyKey));
    memset(session, 0, sizeof(session));
    TaskLockGuard lock(dataMux_);
    CompanionRelay &relay = g_companion.relay;
    status = STATUS_UNAUTHORIZED;
    code = "RELAY_STALE"_api;
    // Until the companion's relay handshake (after every restart) its relayed
    // requests carry the previous keys: expected, so not a warning.
    early = !ready;
    reason = early ? "a relay before the companion's handshake" : "a stale or unsigned relay";
    if (signatureOk && relay.ready && relay.generation == generation) {
      if (!sealsOk) {
        status = STATUS_BAD_REQUEST;
        code = "RELAY_INVALID"_api;
        reason = "a seal that did not open";
      } else if (!companionRelayAccept(relay.window, header.sequence)) {
        code = "RELAY_REPLAY"_api;
        reason = "a replayed relay";
      } else if (g_companion.stored.uiOff != 0) {
        status = STATUS_FORBIDDEN;
        code = "RELAY_DISABLED"_api;
        reason = "Web UI through the companion is off";
      } else {
        relay.usedAtMs = millis();
        // This socket's entry, else a free one: closing sockets free theirs,
        // so httpd's seven sockets never need more.
        CompanionRelayIdentity *slot = nullptr;
        for (auto &entry : g_relayIdentities)
          if (entry.screen[0] != '\0' ? entry.fd == fd : slot == nullptr) slot = &entry;
        if (slot == nullptr) slot = &g_relayIdentities[0];
        else if (slot->screen[0] == '\0') self.relayIdentities_.fetch_add(1, std::memory_order_acq_rel);
        *slot = CompanionRelayIdentity{};
        slot->fd = fd;
        snprintf(slot->screen, sizeof(slot->screen), "%s", header.screen);
        snprintf(slot->addr, sizeof(slot->addr), "%s", header.addr);
        slot->sequence = header.sequence;
        slot->version = header.version;
        memcpy(slot->bodyKey, admitted, sizeof(slot->bodyKey));
        if (sessionSealed) {
          slot->sessionValid = true;
          memcpy(slot->session, sessionToken, sizeof(slot->session));
        }
        if (passwordSealed) {
          slot->passwordValid = true;
          snprintf(slot->password, sizeof(slot->password), "%s", passwordText);
        }
        memset(sessionToken, 0, sizeof(sessionToken));
        memset(passwordText, 0, sizeof(passwordText));
        memset(admitted, 0, sizeof(admitted));
        return true;
      }
    }
  }
  {
    TaskLockGuard lock(dataMux_);
    ++g_companion.relay.rejects;
  }
  static RefusalLog log;
  if (const uint32_t count = log.due())
    serialTraceCategoryf(early ? LogLevel::INFO : LogLevel::WARNING, DebugCategory::COMPANION,
                         "Companion relay refused %lu request(s): %s",
                         static_cast<unsigned long>(count), reason);
  sendError(request, status, code, nullptr, "RELAY_INVALID"_api);
  return false;
}

void OpenBrewByWeightNetwork::closeRelayedUiStreams() {
  int fds[sizeof(uiStreams_) / sizeof(uiStreams_[0])];
  size_t count;
  {
    TaskLockGuard lock(dataMux_);
    count = companionRelayedStreamsEnd(uiStreams_, fds);
    companionClaim_ = WebUiClaim{};
  }
  for (size_t index = 0; index < count; ++index)
    (void)httpd_sess_trigger_close(server_, fds[index]);
}

// The Web UI's own hashes: public, but they mean something only sealed.
esp_err_t OpenBrewByWeightNetwork::companionAssetsHandler(httpd_req_t *request) {
  char screen[COMPANION_RELAY_SCREEN_TEXT], addr[COMPANION_RELAY_ADDR_TEXT];
  if (!instance_->relayIdentity(request, screen, addr)) {
    return sendError(request, STATUS_NOT_FOUND, "NOT_FOUND"_api, nullptr, "UNKNOWN_ROUTE"_api);
  }
  return sendJson(request, STATUS_OK, WEB_ASSET_LIST_JSON);
}

void OpenBrewByWeightNetwork::relayIdentityClear(int fd) {
  if (relayIdentities_.load(std::memory_order_acquire) == 0) return;
  TaskLockGuard lock(dataMux_);
  for (auto &entry : g_relayIdentities) {
    if (entry.screen[0] == '\0' || entry.fd != fd) continue;
    entry = CompanionRelayIdentity{};
    relayIdentities_.fetch_sub(1, std::memory_order_acq_rel);
  }
}

bool OpenBrewByWeightNetwork::relayIdentity(httpd_req_t *request,
                                            char (&screen)[COMPANION_RELAY_SCREEN_TEXT],
                                            char (&addr)[COMPANION_RELAY_ADDR_TEXT]) {
  if (relayIdentities_.load(std::memory_order_acquire) == 0) return false;
  const int fd = httpd_req_to_sockfd(request);
  TaskLockGuard lock(dataMux_);
  for (const auto &entry : g_relayIdentities) {
    if (entry.screen[0] == '\0' || entry.fd != fd) continue;
    memcpy(screen, entry.screen, sizeof(screen));
    memcpy(addr, entry.addr, sizeof(addr));
    return true;
  }
  return false;
}

bool OpenBrewByWeightNetwork::webUiPrincipal(httpd_req_t *request, CompanionPrincipal &principal) {
  char addr[COMPANION_RELAY_ADDR_TEXT];
  principal = CompanionPrincipal{};
  principal.relayed = relayIdentity(request, principal.id, addr);
  return principal.relayed || readWebUiClientId(request, principal.id, sizeof(principal.id));
}

// What the admitted request's seals opened, staged per socket. relayIdentity
// above names the screen; these carry the credentials only within the
// request whose q sealed them.

bool OpenBrewByWeightNetwork::relaySessionToken(httpd_req_t *request,
                                                uint8_t token[WEB_ACCESS_TOKEN_BYTES],
                                                bool &relayed) {
  relayed = false;
  if (relayIdentities_.load(std::memory_order_acquire) == 0) return false;
  TaskLockGuard lock(dataMux_);
  for (const auto &entry : g_relayIdentities) {
    if (entry.screen[0] == '\0' || entry.fd != httpd_req_to_sockfd(request)) continue;
    relayed = true;
    if (!entry.sessionValid) return false;
    memcpy(token, entry.session, WEB_ACCESS_TOKEN_BYTES);
    return true;
  }
  return false;
}

bool OpenBrewByWeightNetwork::relayPassword(httpd_req_t *request, char *out,
                                            size_t capacity) {
  if (relayIdentities_.load(std::memory_order_acquire) == 0) return false;
  TaskLockGuard lock(dataMux_);
  for (const auto &entry : g_relayIdentities) {
    if (entry.screen[0] == '\0' || entry.fd != httpd_req_to_sockfd(request)) continue;
    if (entry.passwordValid) snprintf(out, capacity, "%s", entry.password);
    else out[0] = '\0';
    return true;
  }
  return false;
}

bool OpenBrewByWeightNetwork::relayBodyContext(httpd_req_t *request, uint8_t key[32],
                                               uint32_t &sequence) {
  if (relayIdentities_.load(std::memory_order_acquire) == 0) return false;
  TaskLockGuard lock(dataMux_);
  for (const auto &entry : g_relayIdentities) {
    if (entry.screen[0] == '\0' || entry.fd != httpd_req_to_sockfd(request)) continue;
    memcpy(key, entry.bodyKey, 32);  // the session that admitted this request
    sequence = entry.sequence;
    return true;
  }
  return false;
}

// One sealed response: the admitting session's Kb and the next response
// counter, which never repeats within a boot (see CompanionRelay).
bool OpenBrewByWeightNetwork::relayResponseKey(httpd_req_t *request,
                                               CompanionRelayAnswer &answer) const {
  TaskLockGuard lock(dataMux_);
  for (const auto &entry : g_relayIdentities) {
    if (entry.screen[0] == '\0' || entry.fd != httpd_req_to_sockfd(request)) continue;
    memcpy(answer.key, entry.bodyKey, 32);
    answer.q = entry.sequence;
    answer.version = entry.version;
    answer.counter = ++g_companion.relay.responses;
    return true;
  }
  return false;
}

// One sealed JSON response: X-OBBW-Enc names the counter it was sealed
// under. A seal that cannot be made is never sent opened. For a version 3
// request the seal also covers the q and status, so an answer held back from
// one request cannot be delivered for another.
esp_err_t OpenBrewByWeightNetwork::relaySendSealed(httpd_req_t *request, const char *json,
                                                   size_t length, const char *status) const {
  CompanionRelayAnswer answer;
  uint8_t nonce[12];
  uint8_t *const cipher = static_cast<uint8_t *>(malloc(length + 16));
  const bool keyed = cipher != nullptr && relayResponseKey(request, answer);
  size_t sealedLength = 0;
  if (keyed) companionRelayNonce('f', COMPANION_RELAY_CTX_RESPONSE, answer.counter, nonce);
  char aad[COMPANION_RELAY_ANSWER_AAD_TEXT];
  const size_t aadSize = answer.version == 3 ? companionRelayAnswerAad(answer.q, status, aad) : 0;
  const bool sealed =
      keyed && companionAeadSealBytes({answer.key, nonce},
                                      reinterpret_cast<const uint8_t *>(json), length,
                                      cipher, length + 16, sealedLength,
                                      reinterpret_cast<const uint8_t *>(aad), aadSize);
  memset(answer.key, 0, sizeof(answer.key));
  if (!sealed) {
    free(cipher);
    httpd_resp_set_status(request, STATUS_SERVER_ERROR);
    return sendBody(request, nullptr, 0);
  }
  char counterText[12];
  snprintf(counterText, sizeof(counterText), "%lu",
           static_cast<unsigned long>(answer.counter));
  httpd_resp_set_hdr(request, "X-OBBW-Enc", counterText);
  const esp_err_t sent = sendBody(request, cipher, sealedLength);
  free(cipher);
  return sent;
}

// A body whose seal did not open: the same accounting as a refused relay.
esp_err_t OpenBrewByWeightNetwork::relayEnvelopeReject(httpd_req_t *request) const {
  {
    TaskLockGuard lock(dataMux_);
    ++g_companion.relay.rejects;
  }
  static RefusalLog refusals;
  if (const uint32_t count = refusals.due())
    serialTraceCategoryf(LogLevel::WARNING, DebugCategory::COMPANION,
                         "Companion relay refused %lu request(s): a body seal that did not open",
                         static_cast<unsigned long>(count));
  return sendError(request, STATUS_BAD_REQUEST, "RELAY_INVALID"_api,
                   nullptr, "RELAY_INVALID"_api);
}

}  // namespace openbrewbyweight
