// Fixed registrations run on the control task after the new runtime snapshot is
// published. Subscribers own both their relevant-field filter and the effect.
static bool cupSettingsChanged(const RuntimeSettingsChange &c) {
  return c.before.minimumCupWeightG != c.after.minimumCupWeightG ||
         c.before.cupRemovedWeightG != c.after.cupRemovedWeightG ||
         c.before.retareStabilitySamples != c.after.retareStabilitySamples ||
         c.before.retareStabilityToleranceG != c.after.retareStabilityToleranceG ||
         c.before.retareStabilityMaxGapMs != c.after.retareStabilityMaxGapMs ||
         c.before.retareStabilityMinDurationMs != c.after.retareStabilityMinDurationMs ||
         c.before.postTareBaselineGraceMs != c.after.postTareBaselineGraceMs ||
         c.before.autoRetare != c.after.autoRetare ||
         c.before.retareWindowMs != c.after.retareWindowMs;
}

const RuntimeSettingsSubscription runtimeSettingsSubscribers[] = {
#ifndef OPEN_BREW_BY_WEIGHT_HOST_TEST
    {OpenBrewByWeightNetwork::ntpSettingsChanged,
     [](const RuntimeConfig &after) {
       networkManager.syncLiveRuntime(
           overlaySessionQuickSettings(sessionQuickSettings, after, true), &presetBank, true);
     }},
    {[](const RuntimeSettingsChange &c) {
       return !OpenBrewByWeightNetwork::ntpSettingsChanged(c);
     }, [](const RuntimeConfig &after) {
       networkManager.syncLiveRuntime(
           overlaySessionQuickSettings(sessionQuickSettings, after, true), &presetBank, false);
     }},
#endif
    {[](const RuntimeSettingsChange &c) {
       return c.before.soundAlertsMuted != c.after.soundAlertsMuted ||
              c.before.alertOutputChannel != c.after.alertOutputChannel ||
              c.before.bookooVolume != c.after.bookooVolume ||
              c.before.scaleMacCacheMode != c.after.scaleMacCacheMode;
     }, [](const RuntimeConfig &after) {
       publishScaleWorkerPolicy(after, firmwareInitializationComplete);
     }},
    {[](const RuntimeSettingsChange &c) {
       return c.before.scaleMacCacheMode != c.after.scaleMacCacheMode;
     }, [](const RuntimeConfig &) {
       requestScalePreferenceModeReset();
     }},
    {[](const RuntimeSettingsChange &c) {
       return noScaleBbwModeValue(c.before.noScaleBbwMode) !=
              noScaleBbwModeValue(c.after.noScaleBbwMode);
     }, [](const RuntimeConfig &after) {
       noScaleShotGuardActivityAtMs = 0;
       noScaleShotGuardArmed = noScaleBbwEnabled(after.noScaleBbwMode);
       resetNoScaleRequireBypassGesture();
       // A held activator must not become a fresh relay-close request.
       if (!noScaleShotGuardArmed)
         noScaleShotGuardHold = machineLastIntention().holdActive;
     }},
    {cupSettingsChanged, [](const RuntimeConfig &) {
       if (++cupSettingsGeneration == 0) ++cupSettingsGeneration;
     }},
    {[](const RuntimeSettingsChange &c) {
       return cupSettingsChanged(c) ||
              c.before.autoTareOutsideBrew != c.after.autoTareOutsideBrew ||
              c.before.noScaleBbwMode != c.after.noScaleBbwMode;
     }, [](const RuntimeConfig &) {
       if (++idleTareSettingsGeneration == 0) ++idleTareSettingsGeneration;
     }},
    {[](const RuntimeSettingsChange &c) {
       return c.before.machinePowerControlEnabled != c.after.machinePowerControlEnabled ||
              rinseDoubleFlickAllowed(c.before) != rinseDoubleFlickAllowed(c.after);
     }, [](const RuntimeConfig &after) {
       publishMachineIntegrationPowerPermissions(after.machinePowerControlEnabled,
                                                 rinseDoubleFlickAllowed(after));
     }},
    {[](const RuntimeSettingsChange &c) {
       return machineRinses(c.before) != machineRinses(c.after);
     }, [](const RuntimeConfig &after) {
       publishMachineIntegrationRinse(machineRinses(after));
       serialTraceCategory(LogLevel::INFO, DebugCategory::MACHINE,
                           machineRinses(after) ? "Machine rinse: in use" : "Machine rinse: not in use");
     }},
    {[](const RuntimeSettingsChange &c) {
       return !c.before.soundAlertsMuted && c.after.soundAlertsMuted;
     }, [](const RuntimeConfig &) {
       cancelOperationalAlerts();
     }},
    {[](const RuntimeSettingsChange &c) {
       return c.before.serialLogLevel != c.after.serialLogLevel ||
              c.before.ringRetainLogLevel != c.after.ringRetainLogLevel;
     }, [](const RuntimeConfig &after) {
       publishLogLevels(after);
       configureEspLogRuntime();
     }},
    {[](const RuntimeSettingsChange &c) {
       return bookooDesiredVolume(!c.before.soundAlertsMuted,
                 effectiveAlertOutputChannel(c.before.alertOutputChannel), c.before.bookooVolume) !=
              bookooDesiredVolume(!c.after.soundAlertsMuted,
                 effectiveAlertOutputChannel(c.after.alertOutputChannel), c.after.bookooVolume);
     }, [](const RuntimeConfig &after) {
       const int8_t volume = bookooDesiredVolume(
           !after.soundAlertsMuted,
           effectiveAlertOutputChannel(after.alertOutputChannel), after.bookooVolume);
       if (volume == 0) requestBookooSilenceIfConfigured();
       else if (volume > 0) requestBookooAlertVolumeRestore();
     }},
};
