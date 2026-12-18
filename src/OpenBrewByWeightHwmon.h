#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

#ifdef ESP_PLATFORM
#include <driver/temperature_sensor.h>
#include <esp_ipc.h>
#include <esp_psram.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "OpenBrewByWeightPowerManagement.h"
#include "OpenBrewByWeightPsram.h"
#include "soc/spi_mem_reg.h"
#include "soc/spi_mem_struct.h"
#endif

namespace openbrewbyweight {

// Flash cache read mode the bootloader left in SPI0: live hardware state, not
// the image-header request. A QIO build runs DIO when the chip's QE bit
// cannot be set, which is exactly the degradation Diagnostic must surface.
// Same register mapping as bootloader_flash_get_spi_mode(), read directly so
// the app does not link the whole bootloader_flash unit for one value.
inline const char *flashReadModeName() {
#ifdef ESP_PLATFORM
  const uint32_t ctrl = SPIMEM0.ctrl.val;
  if (ctrl & SPI_MEM_FREAD_QIO) return "QIO";
  if (ctrl & SPI_MEM_FREAD_QUAD) return "QOUT";
  if (ctrl & SPI_MEM_FREAD_DIO) return "DIO";
  if (ctrl & SPI_MEM_FREAD_DUAL) return "DOUT";
  return "FASTRD";
#else
  return "DIO";
#endif
}

// The mode the image was compiled for (esptool still writes a DIO header for
// QIO builds; the bootloader enables quad during initialization).
inline const char *flashReadModeBuiltName() {
#if defined(CONFIG_ESPTOOLPY_FLASHMODE_QIO)
  return "QIO";
#elif defined(CONFIG_ESPTOOLPY_FLASHMODE_QOUT)
  return "QOUT";
#elif defined(CONFIG_ESPTOOLPY_FLASHMODE_DOUT)
  return "DOUT";
#else
  return "DIO";
#endif
}

inline bool flashReadModeDegraded() {
  return strcmp(flashReadModeName(), flashReadModeBuiltName()) != 0;
}

// Live MSPI clocks. One core clock select feeds both the flash (CS0) and
// PSRAM (CS1) dividers; mapping per the IDF flash HAL
// (spimem_flash_ll_get_source_freq_mhz). PSRAM mode has no silent
// degradation to detect: wrong module wiring leaves PSRAM absent, which
// the heap metrics already show.
inline uint32_t mspiCoreClockMhz() {
#ifdef ESP_PLATFORM
  switch (SPIMEM0.core_clk_sel.val & SPI_MEM_CORE_CLK_SEL) {
    case 0: return 80;
    case 1: return 120;
    case 2: return 160;
    default: return 240;
  }
#else
  return 0;
#endif
}

inline uint32_t flashClockMhz() {
#ifdef ESP_PLATFORM
  const uint32_t clock = SPIMEM0.clock.val;
  const uint32_t div = (clock & SPI_MEM_CLK_EQU_SYSCLK) ? 1U :
      ((clock >> SPI_MEM_CLKCNT_N_S) & SPI_MEM_CLKCNT_N_V) + 1U;
  return mspiCoreClockMhz() / div;
#else
  return 0;
#endif
}

inline uint32_t psramClockMhz() {
#ifdef ESP_PLATFORM
  const uint32_t clock = SPIMEM0.sram_clk.val;
  const uint32_t div = (clock & SPI_MEM_SCLK_EQU_SYSCLK) ? 1U :
      ((clock >> SPI_MEM_SCLKCNT_N_S) & SPI_MEM_SCLKCNT_N_V) + 1U;
  return mspiCoreClockMhz() / div;
#else
  return 0;
#endif
}

// Whether the image was built with the PSRAM hardware ECC (hardware profile
// target.psram_ecc); with it the driver keeps 15/16 of the PSRAM usable.
constexpr bool psramEccEnabled() {
#if defined(CONFIG_SPIRAM_ECC_ENABLE)
  return true;
#else
  return false;
#endif
}

// Errors the MSPI ECC counted between two reads, and where it saw the first.
struct PsramEccErrors {
  uint32_t count = 0;
  uint32_t firstAddress = 0;
  bool saturated = false;  // The 8-bit hardware counter reached 255.
};

// Shortest gap between two Web UI log reports of detected PSRAM ECC errors.
constexpr uint32_t PSRAM_ECC_REPORT_INTERVAL_MS = 60000U;

inline const char *psramModeName() {
#if defined(CONFIG_SPIRAM_MODE_OCT)
  return "Octal";
#elif defined(CONFIG_SPIRAM_MODE_QUAD)
  return "Quad";
#else
  return "";
#endif
}

// Dual-core busy load: busy_i in [0,1], total load = busy0+busy1 in [0,2].
// 0.0 = both cores idle; 1.0 = one-core-full equivalent; 2.0 = both cores busy.
constexpr float HWMON_CPU_LOAD_MAX = 2.0f;
constexpr float HWMON_EMA_TAU_1M_S = 60.0f;
constexpr float HWMON_EMA_TAU_5M_S = 300.0f;

struct HwmonSnapshot {
  float cpuLoad5s = 0.0f;
  float cpuLoad1m = 0.0f;
  float cpuLoad5m = 0.0f;
  float cpu0Busy = 0.0f;
  float cpu1Busy = 0.0f;
  bool cpuLoadValid = false;
  bool tempValid = false;  // Beside cpuLoadValid: both share one padded word.
  uint32_t cpuMhz = 0;
  float tempC = 0.0f;
  float tempPeakC = 0.0f;
  uint32_t ramTotalBytes = 0;
  uint32_t ramUsedBytes = 0;
  uint32_t ramFreeBytes = 0;
  uint32_t psramEccErrors = 0;  // Detected since boot; 0 without ECC.
};

class Hwmon {
 public:
  void begin() {
#ifdef ESP_PLATFORM
    sampleStartedUs_ = esp_timer_get_time();
    prevIdleCounter_[0] = idleRunTimeCounter_(0);
#if portNUM_PROCESSORS > 1
    prevIdleCounter_[1] = idleRunTimeCounter_(1);
#else
    prevIdleCounter_[1] = 0;
#endif
    countersPrimed_ = true;
#if defined(CONFIG_SPIRAM_ECC_ENABLE)
    // Count-only: the ECC error interrupt stays disabled. The driver wrote this
    // register once during PSRAM init and nothing else writes it afterwards.
    if (esp_psram_is_initialized())
      SET_PERI_REG_MASK(SPI_MEM_SPI_SMEM_AC_REG(0), SPI_MEM_SPI_SMEM_ECC_ERR_INT_EN_M);
#endif
#else
    sampleStartedUs_ = 0;
#endif
  }

#ifndef ESP_PLATFORM
  // Host tests: set idle microseconds accumulated for the next sample().
  void hostSetIdleAccumUs(uint64_t idle0Us, uint64_t idle1Us,
                          bool countersFresh = true) {
    idleAccumUs_[0] = idle0Us;
    idleAccumUs_[1] = idle1Us;
    hostCountersFresh_ = countersFresh;
    hostIdleInjected_ = true;
  }
  // Host tests: errors the next sample() reads as if from the MSPI counter.
  void hostAddPsramEccErrors(const PsramEccErrors &errors) { hostPsramEcc_ = errors; }
#endif

  // Pending ECC errors once per PSRAM_ECC_REPORT_INTERVAL_MS, for the caller
  // of sample() to log; every error detected meanwhile is folded in.
  bool takePsramEccReport(PsramEccErrors &out) {
    if (psramEccPending_.count == 0 || psramEccQuietMs_ < PSRAM_ECC_REPORT_INTERVAL_MS)
      return false;
    out = psramEccPending_;
    psramEccPending_ = {};
    psramEccQuietMs_ = 0;
    return true;
  }

#ifdef ESP_PLATFORM
  HwmonSnapshot sample(uint32_t intervalMs,
                       const HeapCapSnapshot *heap = nullptr) {
#else
  HwmonSnapshot sample(uint32_t intervalMs) {
#endif
    HwmonSnapshot out;
    sampleCpuLoad_(out, intervalMs);
    samplePsramEcc_(out, intervalMs);

#ifndef ESP_PLATFORM
    out.cpuMhz = 80U;
    out.tempValid = true;
    out.tempC = 42.0f;
    if (!tempPeakValid_ || out.tempC > tempPeakC_) {
      tempPeakC_ = out.tempC;
      tempPeakValid_ = true;
    }
    out.tempPeakC = tempPeakC_;
    out.ramTotalBytes = 327680U;
    out.ramFreeBytes = 200000U;
    out.ramUsedBytes = out.ramTotalBytes - out.ramFreeBytes;
#else
    out.cpuMhz = cpuFrequencyMhz();
    const HeapCapSnapshot used = heap != nullptr ? *heap : sampleHeapCaps();
    out.ramFreeBytes = used.internalFree;
    out.ramTotalBytes = used.internalTotal;
    if (out.ramTotalBytes >= out.ramFreeBytes) {
      out.ramUsedBytes = out.ramTotalBytes - out.ramFreeBytes;
    }

    const float temp = chipTemperatureC_();
    if (std::isfinite(temp) && temp >= -40.0f && temp <= 125.0f) {
      out.tempValid = true;
      out.tempC = temp;
      if (!tempPeakValid_ || temp > tempPeakC_) {
        tempPeakC_ = temp;
        tempPeakValid_ = true;
      }
      out.tempPeakC = tempPeakC_;
    } else if (tempPeakValid_) {
      out.tempPeakC = tempPeakC_;
    }
#endif
    return out;
  }

 private:
#ifdef ESP_PLATFORM
  // Installed on first use for the 10-50 °C range; a failed install retries on
  // the next sample.
  float chipTemperatureC_() {
    if (tempSensor_ == nullptr) {
      const temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(10, 50);
      if (temperature_sensor_install(&config, &tempSensor_) != ESP_OK) {
        tempSensor_ = nullptr;
        return NAN;
      }
      if (temperature_sensor_enable(tempSensor_) != ESP_OK) {
        temperature_sensor_uninstall(tempSensor_);
        tempSensor_ = nullptr;
        return NAN;
      }
    }
    float celsius = NAN;
    return temperature_sensor_get_celsius(tempSensor_, &celsius) == ESP_OK ? celsius : NAN;
  }
  temperature_sensor_handle_t tempSensor_ = nullptr;
#endif

  static float clamp01_(float v) {
    if (v < 0.0f) {
      return 0.0f;
    }
    if (v > 1.0f) {
      return 1.0f;
    }
    return v;
  }

  static float clampLoad_(float v) {
    if (v < 0.0f) {
      return 0.0f;
    }
    if (v > HWMON_CPU_LOAD_MAX) {
      return HWMON_CPU_LOAD_MAX;
    }
    return v;
  }

  static float emaStep_(float previous, float sample, float dtS, float tauS) {
    if (!(tauS > 0.0f) || !(dtS > 0.0f) || !std::isfinite(previous) ||
        !std::isfinite(sample)) {
      return sample;
    }
    const float alpha = 1.0f - std::exp(-dtS / tauS);
    return previous + alpha * (sample - previous);
  }

#ifdef ESP_PLATFORM
  // FreeRTOS idle run-time counters (µs via esp_timer, uint32 wrap ~71 min).
  // Runtime is committed when a task switches out. Refresh the remote core so
  // a continuously running IDLE task cannot make that core look fully busy.
  static void refreshIdleCounter_(void *) {}

  static bool refreshRemoteIdleCounter_() {
#if portNUM_PROCESSORS > 1
    return esp_ipc_call(1U - static_cast<uint32_t>(xPortGetCoreID()),
                        refreshIdleCounter_, nullptr) == ESP_OK;
#else
    return true;
#endif
  }

  static uint32_t idleRunTimeCounter_(BaseType_t core) {
    return static_cast<uint32_t>(ulTaskGetIdleRunTimeCounterForCore(core));
  }

  static uint32_t idleDeltaUs_(uint32_t now, uint32_t prev) {
    // Unsigned wrap-safe delta for configRUN_TIME_COUNTER_TYPE uint32_t.
    return static_cast<uint32_t>(now - prev);
  }
#endif

  void samplePsramEcc_(HwmonSnapshot &out, uint32_t intervalMs) {
    PsramEccErrors read;
#if defined(ESP_PLATFORM) && defined(CONFIG_SPIRAM_ECC_ENABLE)
    read.count = REG_GET_FIELD(SPI_MEM_ECC_ERR_BIT_REG(0), SPI_MEM_ECC_ERR_CNT);
    if (read.count != 0) {
      read.firstAddress = READ_PERI_REG(SPI_MEM_ECC_ERR_ADDR_REG(0));
      read.saturated = read.count == SPI_MEM_ECC_ERR_CNT_V;
      WRITE_PERI_REG(SPI_MEM_INT_CLR_REG(0), SPI_MEM_ECC_ERR_INT_CLR_M);  // Clears count and address.
    }
#elif !defined(ESP_PLATFORM)
    read = hostPsramEcc_;
    hostPsramEcc_ = {};
#endif
    psramEccTotal_ += read.count;
    out.psramEccErrors = psramEccTotal_;
    if (psramEccPending_.count == 0) {
      psramEccPending_ = read;
    } else {
      psramEccPending_.count += read.count;
      psramEccPending_.saturated |= read.saturated;
    }
    if (psramEccQuietMs_ < PSRAM_ECC_REPORT_INTERVAL_MS) psramEccQuietMs_ += intervalMs;
  }

  void publishPreviousCpu_(HwmonSnapshot &out) const {
    out.cpuLoadValid = false;
    out.cpuLoad5s = cpuLoad1m_;
    out.cpuLoad1m = cpuLoad1m_;
    out.cpuLoad5m = cpuLoad5m_;
    out.cpu0Busy = cpu0Busy_;
    out.cpu1Busy = cpu1Busy_;
  }

  void sampleCpuLoad_(HwmonSnapshot &out, uint32_t intervalMs) {
    uint64_t idle0 = 0;
    uint64_t idle1 = 0;
    uint64_t wallUs = 0;
#ifdef ESP_PLATFORM
    const bool countersFresh = refreshRemoteIdleCounter_();
#else
    const bool countersFresh = hostCountersFresh_;
#endif
    if (!countersFresh) {
      publishPreviousCpu_(out);
      return;
    }
#ifdef ESP_PLATFORM
    const uint32_t idle0Now = idleRunTimeCounter_(0);
#if portNUM_PROCESSORS > 1
    const uint32_t idle1Now = idleRunTimeCounter_(1);
#else
    const uint32_t idle1Now = 0;
#endif
    const uint64_t nowUs = esp_timer_get_time();
    if (sampleStartedUs_ != 0U && nowUs > sampleStartedUs_) {
      wallUs = nowUs - sampleStartedUs_;
    }
    sampleStartedUs_ = nowUs;
    if (wallUs == 0U && intervalMs > 0U) {
      wallUs = static_cast<uint64_t>(intervalMs) * 1000ULL;
    }
    if (countersPrimed_) {
      idle0 = idleDeltaUs_(idle0Now, prevIdleCounter_[0]);
      idle1 = idleDeltaUs_(idle1Now, prevIdleCounter_[1]);
    }
    prevIdleCounter_[0] = idle0Now;
    prevIdleCounter_[1] = idle1Now;
    countersPrimed_ = true;
    if (idle0 > wallUs) {
      idle0 = wallUs;
    }
    if (idle1 > wallUs) {
      idle1 = wallUs;
    }
#else
    idle0 = idleAccumUs_[0];
    idle1 = idleAccumUs_[1];
    idleAccumUs_[0] = 0;
    idleAccumUs_[1] = 0;
    wallUs =
        intervalMs > 0U ? static_cast<uint64_t>(intervalMs) * 1000ULL : 0U;
    // Host default: half-idle on each core → load 1.0 when nothing injected.
    if (idle0 == 0U && idle1 == 0U && wallUs > 0U && !hostIdleInjected_) {
      idle0 = wallUs / 2U;
      idle1 = wallUs / 2U;
    }
    hostIdleInjected_ = false;
#endif

    if (wallUs == 0U) {
      publishPreviousCpu_(out);
      return;
    }

    // Ignore tiny windows (e.g. boot sample(1)) — idle accounting needs time.
    if (wallUs < 100000ULL) {
      publishPreviousCpu_(out);
      return;
    }

    const float wall = static_cast<float>(wallUs);
    float busy0 = clamp01_(1.0f - static_cast<float>(idle0) / wall);
    float busy1 = clamp01_(1.0f - static_cast<float>(idle1) / wall);
#if defined(ESP_PLATFORM) && (portNUM_PROCESSORS < 2)
    busy1 = 0.0f;
#endif
    const float load = clampLoad_(busy0 + busy1);
    const float dtS = wall / 1.0e6f;

    if (!emaPrimed_) {
      cpuLoad1m_ = load;
      cpuLoad5m_ = load;
      emaPrimed_ = true;
    } else {
      cpuLoad1m_ = clampLoad_(emaStep_(cpuLoad1m_, load, dtS, HWMON_EMA_TAU_1M_S));
      cpuLoad5m_ = clampLoad_(emaStep_(cpuLoad5m_, load, dtS, HWMON_EMA_TAU_5M_S));
    }

    cpu0Busy_ = busy0;
    cpu1Busy_ = busy1;
    out.cpu0Busy = busy0;
    out.cpu1Busy = busy1;
    out.cpuLoad5s = load;
    out.cpuLoad1m = cpuLoad1m_;
    out.cpuLoad5m = cpuLoad5m_;
    out.cpuLoadValid = true;
  }

#ifdef ESP_PLATFORM
  uint32_t prevIdleCounter_[2] = {};
  bool countersPrimed_ = false;
#endif
#ifndef ESP_PLATFORM
  bool hostIdleInjected_ = false;
  bool hostCountersFresh_ = true;
  uint64_t idleAccumUs_[2] = {};
  PsramEccErrors hostPsramEcc_;
#endif
  uint32_t psramEccTotal_ = 0;
  PsramEccErrors psramEccPending_;
  uint32_t psramEccQuietMs_ = PSRAM_ECC_REPORT_INTERVAL_MS;  // The first report is immediate.
  uint64_t sampleStartedUs_ = 0;
  float cpu0Busy_ = 0.0f;
  float cpu1Busy_ = 0.0f;
  float cpuLoad1m_ = 0.0f;
  float cpuLoad5m_ = 0.0f;
  bool emaPrimed_ = false;
  float tempPeakC_ = 0.0f;
  bool tempPeakValid_ = false;
};

}  // namespace openbrewbyweight
