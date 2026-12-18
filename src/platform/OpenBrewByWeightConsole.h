#pragma once

// Text output for the serial CLI and the native USB Serial/JTAG console.
// Print formats values the way the CLI expects (floats with fixed digits);
// UsbConsole writes to the USB Serial/JTAG driver once begin() installed it.
// Firmware only: host tests provide their own Serial.

#include <driver/usb_serial_jtag.h>
#include <driver/usb_serial_jtag_vfs.h>
#include <freertos/FreeRTOS.h>
#include <sdkconfig.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

class Print {
 public:
  virtual ~Print() = default;
  virtual size_t write(const uint8_t *buffer, size_t size) = 0;

  size_t print(const char *text) {
    return text == nullptr ? 0 : write(reinterpret_cast<const uint8_t *>(text), strlen(text));
  }
  size_t print(char value) { return write(reinterpret_cast<const uint8_t *>(&value), 1); }
  size_t print(int value) { return printf_("%d", value); }
  size_t print(unsigned value) { return printf_("%u", value); }
  size_t print(long value) { return printf_("%ld", value); }
  size_t print(unsigned long value) { return printf_("%lu", value); }
  size_t print(long long value) { return printf_("%lld", value); }
  size_t print(unsigned long long value) { return printf_("%llu", value); }
  size_t print(double value, int digits = 2) { return printf_("%.*f", digits, value); }

  template <typename T>
  size_t println(T value) {
    const size_t written = print(value);
    return written + print("\r\n");
  }
  size_t println(double value, int digits) {
    const size_t written = print(value, digits);
    return written + print("\r\n");
  }
  size_t println() { return print("\r\n"); }

 private:
  template <typename... Args>
  size_t printf_(const char *format, Args... args) {
    char text[32];
    const int length = snprintf(text, sizeof(text), format, args...);
    if (length <= 0) return 0;
    return write(reinterpret_cast<const uint8_t *>(text),
                 static_cast<size_t>(length) < sizeof(text) ? static_cast<size_t>(length)
                                                            : sizeof(text) - 1);
  }
};

class UsbConsole : public Print {
 public:
  // Installs the driver with 256-byte queues. On a console build the IDF
  // console then writes through the driver too, so both share the FIFO.
  bool begin() {
    if (installed_) return true;
    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    config.tx_buffer_size = 256;
    config.rx_buffer_size = 256;
    installed_ = usb_serial_jtag_driver_install(&config) == ESP_OK;
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    if (installed_) usb_serial_jtag_vfs_use_driver();
#endif
    return installed_;
  }

  // Without a host reading, output is dropped instead of waiting on the FIFO.
  size_t write(const uint8_t *buffer, size_t size) override {
    if (!installed_ || buffer == nullptr || size == 0 || !usb_serial_jtag_is_connected()) {
      return 0;
    }
    const int written = usb_serial_jtag_write_bytes(buffer, size, pdMS_TO_TICKS(100));
    return written > 0 ? static_cast<size_t>(written) : 0;
  }

  // Next received byte, or -1 when none is waiting.
  int read() {
    uint8_t value = 0;
    return installed_ && usb_serial_jtag_read_bytes(&value, 1, 0) == 1 ? value : -1;
  }

 private:
  bool installed_ = false;
};

inline UsbConsole usbConsole;
