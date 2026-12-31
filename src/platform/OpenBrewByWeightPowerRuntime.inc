bool servicePowerManagement(bool physicalEdge = false,
                            const ScaleLinkSnapshot &link = getScaleLinkSnapshot(),
                            MachinePower machinePower = machineIntegrationPowerState()) {
  const uint32_t now = millis();
  PowerInputs inputs;
  inputs.idleSaving = runtimeConfig.idlePowerSavingEnabled;
  inputs.performanceBoost = runtimeConfig.performanceBoostEnabled != 0;
  inputs.machinePower = machinePower;
  inputs.machineBusy = session.active || cleaning.active() ||
      machineRunState() != MachineRunState::IDLE ||
      relayCircuitClosed();
  inputs.scaleBusy = link.connecting || scaleLinkAvailable(link) ||
                     powerScaleBusy.load(std::memory_order_acquire);
  reportMachinePowerChange(inputs.machinePower, inputs.machineBusy);
  inputs.physicalEdge = physicalEdge;
  inputs.webActive = powerWebActive(now);
  inputs.updating = powerUpdating.load(std::memory_order_acquire);
  inputs.maintenance = maintenanceLease.active ||
      powerNetworkBusy.load(std::memory_order_acquire) ||
      usbSerialEnableSource != UsbSerialEnableSource::OFF ||
      !bootCapabilities.mandatorySafetyReady();
  const PowerProfile desired = powerPolicy.update(now, inputs);
  powerCooldownRemainingMs.store(powerPolicy.cooldownRemaining(now),
                                 std::memory_order_relaxed);
  if (applyPowerProfile(desired, inputs.performanceBoost)) return true;
  platformClockReady = false;
  tripRelaySafety(RelaySafetyFault::INITIALIZATION_FAILED);
  noteRestartCause(RestartCause::FAULT);
  requestSafeRestart();
  return false;
}
