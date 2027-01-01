# Parked work

## Host clock sync and battery timestamps

- Try reading the host's Bluetooth Current Time Service (`0x1805`) and
  Current Time characteristic (`0x2A2B`) on the existing BLE connection
  after a full power-on. Apple documents the service for iPhone and iPad.
  Check it on real hardware before relying on it, especially on macOS.
  [Apple accessory guidelines, §57.12.4](https://developer.apple.com/accessories/Accessory-Design-Guidelines.pdf#page=353)
- Sync from the companion on hosts that don't expose the service. Ordinary
  HID pairing doesn't provide the clock. Retain time through deep sleep and
  skip discovery while the clock is valid. The mechanical power switch
  clears the clock, so sync again after power-on.
  [Bluetooth Current Time Service](https://www.bluetooth.com/specifications/specs/current-time-service-1-1/)
  · [ESP32-C3 system time](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/system/system_time.html)
- Use the clock to timestamp manual battery readings. Estimating battery
  drain from time spent active, idle, and asleep still needs measured
  current for those states.
