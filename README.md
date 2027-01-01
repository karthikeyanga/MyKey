# ESP32-C3 page turner

Stage 1 reads the KY-023 joystick axes and three switches and streams CSV over
USB serial. It does not use BLE or the battery/power circuitry.

## Toolchain and board

Arduino CLI with Espressif's Arduino-ESP32 core is the recommended toolchain
for this stage. The local environment has Arduino CLI 1.6.0 and the
`esp32:esp32` core 3.3.12 installed. Arduino CLI lists both MakerGO and Nologo
ESP32-C3 SuperMini board definitions. The exact board maker/revision is not
identified yet, so select the matching board definition after checking its
silkscreen or purchase record. If uncertain, `esp32:esp32:esp32c3` (ESP32C3
Dev Module) is a reasonable generic target; confirm upload settings against
the actual board before flashing. The included `platformio.ini` is optional.

## Wiring

![MyKey wiring map showing the KY-023 joystick, GPIO5 and GPIO10 switches, 3.3 V battery power path, and GPIO0 voltage divider](docs/assets/mykey-wiring.svg)

Power the ESP32-C3 by USB-C. Connect joystick VCC to 3V3 and GND to GND;
connect VRx to GPIO3, VRy to GPIO4, and SW to GPIO6. Connect the two optional
buttons between GPIO5/GPIO10 respectively and GND. Firmware enables internal
pull-ups, so switch inputs are active-low. Do not connect the battery divider
or power-switch module in this stage. Check the physical pin labels and board
revision before connecting anything; avoid the stated boot-strapping pins.

## Build and flash

With Arduino CLI and the ESP32 core installed, from the project root:

```sh
arduino-cli compile --fqbn esp32:esp32:esp32c3 firmware/stage1_input
arduino-cli upload -p PORT --fqbn esp32:esp32:esp32c3 firmware/stage1_input
arduino-cli monitor -p PORT -c baudrate=115200
```

Replace `PORT` with the port shown by `arduino-cli board list`. Use the
verified SuperMini FQBN instead of the generic target when known.

## Calibration and test

Keep the stick untouched and observe `x_raw` and `y_raw` for several seconds.
Record their typical resting values, then move each axis fully in both
directions and record the observed minima and maxima. Update `kCenterX` and
`kCenterY` in `firmware/stage1_input/config.h`; set `kDeadZone` larger than
normal idle variation but smaller than the smallest intentional movement.
The values in `config.h` use the measured resting centers below. Recalibrate
if you replace the joystick. Direction columns show `-`, `+`, or `0`. Press each switch and
confirm its column changes from 0 to 1; debounce is 30 ms. Axis data is
sampled at 10 Hz, so resting near center does not generate queued events.

Successful output begins with a CSV header like:

```text
ms,x_raw,y_raw,x_dir,y_dir,joy_sw,button1,button2
```

At rest, direction columns should remain `0` and button columns `0`. Moving
the stick should change raw values and the corresponding direction; presses
should briefly show `1`. Record center and endpoint values as the Stage 1
calibration results before moving on to BLE.

### Stage 1 hardware results

| Axis | Resting center | Observed range |
|---|---:|---:|
| X | 2156 | 22–4095 |
| Y | 2120 | 0–4095 |

The center switch changed state in the serial capture. Both extra buttons
on GPIO5 and GPIO10 passed the user's hardware check.

## Stage 2: BLE keyboard

Keep the Stage 1 wiring and USB power. The keyboard uses the BLE HID library
bundled with Espressif Arduino-ESP32 3.3.12. The sketch advertises as
**MyKey**. Change `kDeviceName` in the Stage 2 sketch to rename it.

```sh
FQBN=esp32:esp32:esp32c3:CDCOnBoot=cdc
PORT=/dev/cu.usbmodem2101  # Replace with the port from arduino-cli board list.
arduino-cli compile --fqbn "$FQBN" --build-path /tmp/tappy-stage2 firmware/stage2_keyboard
arduino-cli upload --fqbn "$FQBN" --build-path /tmp/tappy-stage2 -p "$PORT" firmware/stage2_keyboard
arduino-cli monitor -p "$PORT" -c baudrate=115200
```

| Input | Action |
|---|---|
| Joystick directions | Arrow keys |
| Center click | Enter |
| Hold GPIO5 and move up or down | Volume Up or Volume Down |
| Hold GPIO10 and move up or down | Page Up or Page Down |
| Hold GPIO10 and click the stick | Escape |

Volume uses keyboard HID usages in this build. Whether those keys control
system volume depends on the host, so check them separately from the arrows.

Pair in **System Settings → Bluetooth** on the Mac. In TextEdit, type a few
lines and check that the cursor moves in the expected direction and the click
inserts a newline. Hold the stick off center and verify it sends only one
keypress. Return to center before the next move. Check Page Up and Page Down
in a long document, Escape in a menu or dialog, and volume with the macOS
sound controls. Power cycle the board and check that it reconnects and the
controls still work. USB serial logs the boot reset reason, BLE connection,
encryption and bonding status, report subscriptions, disconnect code, and
each action sent.

After the Mac test passes, disconnect from the Mac, pair on Android, and
repeat the basic input and reconnect checks before trying the commands in
Kindle.

## Stage 3: BLE mouse and keyboard

Keep the Stage 1 wiring and power over USB. MyKey starts in mouse mode and
exposes mouse, keyboard, and volume reports through one Bluetooth pairing.
Stage 3 uses NimBLE-Arduino 2.6.1 because the bundled Arduino core library
skips additional HID reports with the same characteristic UUID.

```sh
arduino-cli lib install 'NimBLE-Arduino@2.6.1'
FQBN=esp32:esp32:esp32c3:CDCOnBoot=cdc
PORT=/dev/cu.usbmodem2101  # Replace with the port from arduino-cli board list.
arduino-cli compile --fqbn "$FQBN" --build-path /tmp/mykey-stage3 firmware/stage3_mouse
arduino-cli upload --fqbn "$FQBN" --build-path /tmp/mykey-stage3 -p "$PORT" firmware/stage3_mouse
arduino-cli monitor -p "$PORT" -c baudrate=115200
```

| Input | Mouse mode | Keyboard mode |
|---|---|---|
| Joystick directions | Move pointer | Arrow keys |
| Center click | Left click | Enter |
| GPIO10 | Right click | Hold for shortcuts |
| GPIO5 press | Switch to keyboard | Switch to mouse |
| Hold GPIO10 and move horizontally | — | Volume Down or Up |
| Hold GPIO10 and move vertically | — | Page Up or Down |
| Hold GPIO10 and center click | — | Escape |

If upgrading from Stage 2, forget the old Bluetooth entry, then pair again
so the host reads the new HID report map. Start on the Mac. Check that the
pointer stays still with the stick centered, speeds up as you push farther,
and stops when released. Try a center click on a button and GPIO10 on the
desktop to open its context menu. Press GPIO5, then test arrows and Enter
in TextEdit. Press GPIO5 again and verify the pointer works without a new
pairing. Check that neither click stays held through a mode switch.

Adjust `kMouseMaxStep` in `stage3_mouse.ino` to change pointer speed.

In keyboard mode, MyKey scales both sides of each axis from the measured
center and travel limits and chooses the axis with the greater deflection.
A flick sends one arrow tap. Hold that direction for 450 ms and MyKey sends
another tap, then repeats every 280 ms near the dead zone down to 100 ms at
full travel. The rate follows the current deflection without a return to
center. Repeats pause if the stick leaves the original direction, and both
axes must settle at center for 50 ms before a new direction can start.
The center click and shortcuts send single taps.

For click-delay troubleshooting, the serial log records raw and debounced
GPIO6 transitions, mouse button reports, and the first movement report after
release. When keyboard mode is waiting to arm, the log shows which inputs or
BLE state block it, along with raw X/Y readings.
USB serial logging is best effort so the controls can run with the monitor closed.

## Automatic sleep and power settings

MyKey enters deep sleep after **15 minutes** without joystick or button input.
A held button or a stick outside the dead zone keeps it awake. Press GPIO5 to
wake and reconnect Bluetooth using the existing pairing. Automatic sleep has
no timer wake. It restores the previous mouse or keyboard mode, and the wake
press itself does not switch modes.

The idle timeout is stored in the ESP32's nonvolatile settings. Open the USB
serial monitor at 115200 baud and send a line ending with these commands:

| Command | Effect |
|---|---|
| `P` | Read the current timeout in seconds |
| `P 900` | Set the 15-minute default |
| `P 30` | Set a short timeout for bench testing |
| `P 0` | Disable automatic sleep |

Nonzero values can be 30 through 86,400 seconds. The future companion app
can expose the same setting through the configuration service using the
`powerSettings` getter and setter. No app connection is needed for it to work.

### Connected power saving

Regular Arduino builds poll inputs at 5 ms while active and 20 ms after
3 seconds of idle. The first new button or stick input restores fast polling.
While disconnected, advertising uses a 100–150 ms interval.

The ESP-IDF build in `firmware/low_power` uses the same sketch with BLE modem
sleep, dynamic CPU frequency, and automatic light sleep enabled. The radio
can idle between BLE events without dropping the connection. The build uses
the main crystal and keeps it powered in light sleep, so it does not require
an external 32 kHz crystal. With USB Serial/JTAG connected, automatic light
sleep is suppressed for debugging. For power and reconnection checks use a
USB power supply without a USB data connection.

With ESP-IDF 5.5.6 installed and its environment active:

```sh
cd firmware/low_power
idf.py set-target esp32c3
idf.py build
idf.py -p /dev/cu.usbmodem2101 flash monitor
```

Compare input latency, BLE reconnection, and current draw while moving the
stick, sitting idle while connected, advertising while disconnected, and in
deep sleep. Measure at the board's power input with the joystick connected.
The board regulator, LEDs, and powered joystick can still draw current while
the ESP32-C3 sleeps. Full cut-off is a later hardware step using the external
power switch.

## Manual sleep checks

With the ESP32 powered by USB, open the serial monitor at 115200 baud and
send one uppercase command. MyKey releases its reports and closes Bluetooth
before entering sleep. It advertises again when it wakes. Light sleep resumes
the current mode, while deep sleep boots back into mouse mode.

| Command | Sleep state | Wake source |
|---|---|---|
| `L` | Light sleep | GPIO5 button or 20-second timer |
| `D` | Deep sleep | GPIO5 button or 20-second timer |
| `T` | Deep sleep | 8-second timer only |
| `W` | Stay awake | Print the last wake reason |

For `L` and `D`, leave GPIO5 released while entering sleep. Press it before
the timer expires to verify GPIO wake. Look for `Sleep check: wake=GPIO`
or `wake=timer` in serial output. USB may disappear during sleep. If the
monitor exits, rediscover the port and reopen it after wake. Send `W` if
you missed the wake log. Verify that the
Mac reconnects and that mouse or keyboard input works without pairing again.

The manual sleep checks explicitly disconnect Bluetooth. Automatic deep sleep
also disconnects it. Connected idle power saving uses the separate ESP-IDF
build described above.

## Future companion app calibration

Guide the user through releasing the joystick to capture its resting center,
then moving it through its full travel to capture the minimum and maximum of
each axis. Accept the measured endpoints, which can differ by joystick and
axis. For example, this unit's X axis bottoms out at 22 while Y reaches 0.
Scale each side of center using its own measured travel. Send the calibration
to the ESP32 over the configuration service and persist it on the device so
it survives a restart and works when the companion app is disconnected.
