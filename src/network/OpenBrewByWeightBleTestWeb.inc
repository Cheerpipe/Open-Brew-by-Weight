// Temporary: the endpoint of the Bluetooth test buttons in Diagnostics. Its
// result travels in the diagnostic stream. See OpenBrewByWeightLaMarzoccoBleTest.h.
esp_err_t OpenBrewByWeightNetwork::bleTestHandler(httpd_req_t *request) {
#if OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION != OPEN_BREW_BY_WEIGHT_MACHINE_INTEGRATION_LA_MARZOCCO_CLOUD
  return sendError(request, "404 Not Found", "UNSUPPORTED_MACHINE",
                   nullptr, "UNSUPPORTED_MACHINE");
#else
  OpenBrewByWeightNetwork &self = *instance_;
  const esp_err_t bodyStatus = self.lockJsonBody(
      request, nullptr, "LA_MARZOCCO_BOUNDED_JSON_REQUIRED");
  if (bodyStatus != ESP_OK) return bodyStatus;
  cJSON *root = parseJsonDocument(self.workBuf_->requestBody);
  static const char *const fields[] = {"action"};
  char action[16] = {};
  const LaMarzoccoBleTest test =
      root != nullptr && jsonHasOnlyUniqueFields(root, fields, 1) &&
              jsonString(root, "action", action, sizeof(action), false)
          ? laMarzoccoBleTestFor(action) : LaMarzoccoBleTest::NONE;
  cJSON_Delete(root);
  self.unlockJsonBody();
  if (test == LaMarzoccoBleTest::NONE)
    return sendError(request, STATUS_UNPROCESSABLE, "INVALID_LA_MARZOCCO_CONFIG",
                     nullptr, "LA_MARZOCCO_ACTION_FIELDS_INVALID");
  // Never around a shot or another cycle, whatever the unsafe override says.
  if (!controlAllowsConfiguration(self.controlGate()))
    return sendError(request, STATUS_CONFLICT, "MACHINE_POWER_REQUIRES_READY",
                     nullptr, "MACHINE_POWER_REQUIRES_READY");
  switch (startMachineIntegrationBleTest(test)) {
    case LaMarzoccoBleTestRefusal::NONE: break;
    case LaMarzoccoBleTestRefusal::NOT_READY:
      return sendError(request, STATUS_CONFLICT, "LA_MARZOCCO_NOT_READY",
                       nullptr, "LA_MARZOCCO_NOT_READY");
    case LaMarzoccoBleTestRefusal::POWER_DISABLED:
      return sendError(request, STATUS_FORBIDDEN, "MACHINE_POWER_DISABLED",
                       nullptr, "MACHINE_POWER_DISABLED");
    case LaMarzoccoBleTestRefusal::CYCLE_ACTIVE:
      return sendError(request, STATUS_CONFLICT, "MACHINE_POWER_REQUIRES_READY",
                       nullptr, "MACHINE_POWER_REQUIRES_READY");
    case LaMarzoccoBleTestRefusal::BUSY:
      return sendError(request, STATUS_UNAVAILABLE, "LA_MARZOCCO_BUSY",
                       nullptr, "LA_MARZOCCO_BUSY");
  }
  return self.sendAccepted(request, self.allocateRequestId());
#endif
}
