# ESP32-C3 page turner

**[Open MyKey Companion](https://karthikeyanga.github.io/MyKey/)** to configure
the remote from a browser. The signed Android APK and matching HTML download
are available in [GitHub Releases](https://github.com/karthikeyanga/MyKey/releases).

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

For the **Stage 1 USB-only input test**, power the ESP32-C3 by USB-C.
Connect joystick VCC to 3V3 and GND to GND.
Connect VRx to GPIO3, VRy to GPIO4, and SW to GPIO6. Connect the two optional
buttons between GPIO5/GPIO10 respectively and GND. Firmware enables internal
pull-ups, so switch inputs are active-low. Use USB power for this stage and
leave the battery wiring disconnected. Check the physical pin labels and board
revision before connecting anything; avoid the stated boot-strapping pins.

The current MyKey firmware supports battery sensing on **GPIO0**. See
[mechanical power switch and battery sensing](#mechanical-power-switch-and-battery-sensing)
for the enclosure wiring.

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
| Joystick directions | Move pointer | Directions for the selected profile |
| Center click | Left click | Enter |
| GPIO10 short press | Right click | Shortcut for the selected profile |
| GPIO10 two-second hold | Right click | Cycle to the next keyboard profile |
| GPIO5 press | Switch to keyboard | Switch to mouse |

Default uses arrow keys and Escape. Navigation maps Left to Home, Right to
End, Up to Page Up, Down to Page Down, and GPIO10 to Tab. A long hold cycles
through Default, Navigation, and any synced custom profiles without sending a
shortcut on release. Switching back from mouse mode selects Default.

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
the ESP32-C3 sleeps. On battery power, the enclosure's mechanical switch
disconnects the converter and joystick when switched off.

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

## Open the companion

### Android APK

Install the signed APK from [GitHub Releases](https://github.com/karthikeyanga/MyKey/releases)
on Android 8.0 or later. Pair MyKey in Android Bluetooth settings, wake it,
and hold GPIO5 for five seconds. In the app, choose **Connect MyKey** and
allow the requested Bluetooth permissions. On Android 8–11, grant location
access and turn on Location for Bluetooth discovery.

The APK packages the same `companion/MyKey.html` and uses native Android
Bluetooth for the connection. Device settings, profiles, and battery
calibration sync through MyKey. Profiles saved only to the browser library stay
in that browser or app until applied to MyKey.

To build the Android project with JDK 17 and Android SDK Platform 36, run
`cd companion/android && ./gradlew :app:assembleDebug`. Gradle copies the
shared HTML during the build. For a release, sign the release APK with your
local signing key, place it in `companion/android/releases` as
`MyKey-<version>.apk`, and push the matching `android-v<version>` tag.
GitHub publishes the APK and matching HTML together. After the release succeeds,
the Pages workflow deploys the HTML from the highest published Android version
after checking that it matches the page inside that APK. Unreleased changes to
the companion source stay off the live site until the next Android release.

### Browser

Open the [live companion](https://karthikeyanga.github.io/MyKey/) in Chrome or
Edge. You can also download the matching `MyKey.html` from the Android
release and open it locally in desktop Chrome. The companion communicates
directly over BLE and needs a MyKey firmware
build containing the settings service. The same firmware acts as a Bluetooth
mouse and keyboard and exposes a separate settings service on the same device.
There is no configuration mode to switch into. Tap GPIO5 to switch mouse and
keyboard mode on release, or hold it for five seconds to advertise the settings
service for 60 seconds while HID remains active. A wake press is consumed as
wake, so release it before starting a hold. MyKey accepts one Bluetooth host at
a time. If the browser blocks Bluetooth for a
local file, run this from the repository root and open
**http://localhost:8765/MyKey.html** in Chrome or Edge:

```sh
python3 -m http.server 8765 --bind 127.0.0.1 --directory companion
```

On Android, you can try opening the saved file in Chrome first. If the file
viewer or Chrome does not allow Bluetooth for that local file, open it from
an HTTPS origin in Chrome instead. A desktop `localhost` address is only
accessible on the desktop. For a USB debugging
session, `adb reverse tcp:8765 tcp:8765` forwards Android Chrome's localhost
to the desktop server. No native app or internet connection is required in
that setup. The Bluetooth chooser requires a browser that supports Web
Bluetooth and a secure context, such as a local file that the browser trusts,
localhost, or HTTPS.

Wake MyKey, pair it in the host's Bluetooth settings, hold GPIO5 to open
discovery, then choose **Connect MyKey**. Disconnect it from other hosts first. If it is already paired but the
browser cannot find the settings service after a firmware update, forget it
and pair again so the host reads the updated Bluetooth service table.

- **Keyboard:** Choose a profile on MyKey to edit its four directions, center
  click, GPIO10 shortcut, and repeat behavior.
- **Profile cycle:** Name the current mapping and choose **Create custom
  profile** to add it to MyKey's cycle. You can also save it to the browser
  library for later. Select a
  library profile, including Reading, and choose **Add to cycle**. Select a
  custom profile under **Profile on MyKey** to edit it or move it up or down.
  Default and Navigation stay first, followed by up to four custom profiles.
  **Apply to MyKey** saves the mappings and order and selects Default.
- **Pointer and joystick orientation:** Adjust speed, dead zone, and clockwise
  rotation from 0° to 359°. Rotation applies to both pointer movement and
  keyboard gestures. Keyboard mode picks the dominant rotated direction before
  applying the active profile's mappings. At 90°,
  a physical Up gesture moves Right. At 270° it moves Left. The angle is
  stored on MyKey and takes effect when the controls are at rest.
- **Calibration:** Start readings, release the stick and capture center,
  then sweep the full travel and use the measured extremes. Each side of
  each axis scales with its own measured travel. Pointer and keyboard input
  continue during live readings.
- **Power:** Configure the existing deep-sleep timeout.
- **Battery voltage:** With MyKey awake, hold the battery-check button for about
  half a second, then select **Refresh battery**. The page also loads the last
  measurement when it connects. MyKey keeps the value through deep sleep and
  clears it after a full power cycle. To calibrate, measure across the battery
  terminals with a multimeter while capturing the GPIO0 reading. Refresh the
  reading, enter the meter voltage, and select **Save calibration**. MyKey
  divides the reference voltage by the captured GPIO0 voltage and stores the
  new multiplier in flash so it survives a full power cycle.
  MyKey also reports an estimated percentage over the standard Bluetooth
  Battery Service. Compatible hosts can show the last captured estimate in
  their Bluetooth interface. The value updates on a new button reading and
  uses the same calibration as the companion voltage. The voltage-to-charge
  estimate can vary with load and charging.
- **Companion session:** Configure hold and discovery times, the browser's
  five-minute idle timeout, and whether the companion closes after Apply.
- **Blue LED:** Configure startup, activity, discovery, and mode indications.
  By default it lights for two seconds on power-up, flashes once on input,
  pulses during discovery, and blinks twice for mouse or three times for
  keyboard. It is dark while connected and idle. The red power LED is separate.

Choose **Apply to MyKey** to save settings on the remote. Changes to joystick
controls take effect once the stick and buttons are at rest. By default the
browser closes its settings session after a confirmed save or five minutes of
page inactivity; it does not ask the ESP32 to disconnect the HID host. Unsaved
form values remain on the page after an idle disconnect. Settings and synced
profiles survive power cycles and work without the companion connected. The
browser library can hold additional profiles for later use.

### Mechanical power switch and battery sensing

**Firmware status:** GPIO0 manual voltage capture, companion calibration,
and Bluetooth reporting of the last captured battery level are implemented.
The assembled enclosure still needs an end-to-end battery test.

Connect the single-cell LiPo to **B+ and B−** on the TP4056 protection module.
Run **OUT+** through the enclosure's mechanical switch. Its output feeds both
the TPS631000 input and the manual battery-check branch. Use **OUT−** as
the common ground for the converter, ESP32-C3, joystick, and divider.

```text
TP4056 OUT+ ── Case switch ──┬── TPS631000 IN+ → 3.3 V → ESP32-C3 and joystick
                             └── Battery-check button ── 56 kΩ ──●── 33 kΩ ── OUT−
                                                                 └── GPIO0
```

Use a normally open momentary button in the divider branch for the current
manual-check firmware. An optional **100 nF** ceramic capacitor goes from
GPIO0 to OUT−. A full 4.2 V LiPo should read about **1.56 V** at GPIO0 while
the button is held. The firmware waits for a near-zero reading before it arms
for each press. A divider wired directly to the case-switch output draws
about 44 µA at 3.9 V while the case switch is on and needs a different capture
mode.

Charge through the TP4056 with the case switch off. The case switch controls
main power mechanically. GPIO1 and GPIO7 are available.

Companion clients can read the encrypted battery characteristic
`7fdc0008-9c13-49cf-8e97-a58d6434abfe`. Its two bytes are the last measured
battery voltage in millivolts, little-endian. Zero means no reading yet.

The encrypted calibration characteristic `7fdc0009-9c13-49cf-8e97-a58d6434abfe`
reads as four little-endian 16-bit fields in order: captured GPIO0 millivolts,
sample ID, multiplier times 10,000, and corrected battery millivolts. To save a
calibration, a bonded client writes the sample ID followed by the multimeter
reference in millivolts, both as little-endian 16-bit fields, then reads back
the saved multiplier.

The encrypted orientation characteristic `7fdc000a-9c13-49cf-8e97-a58d6434abfe`
reads and writes the clockwise angle as a little-endian 16-bit integer from
0 through 359. Axis calibration continues to use physical GPIO readings.
