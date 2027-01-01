#include "control_settings.h"
#include "keyboard_profiles.h"
#include "../stage1_input/config.h"
#include <Preferences.h>
#include <mutex>

namespace {
using namespace controlSettings;
constexpr char kNamespace[] = "mykey-input";
constexpr char kKey[] = "config-v1";
constexpr char kOrientationKey[] = "orient-deg";
std::mutex lock;
std::mutex writeLock;
Config current{
    {calibration::kMinX, calibration::kCenterX, calibration::kMaxX},
    {calibration::kMinY, calibration::kCenterY, calibration::kMaxY},
    17, 12, true, {0x50, 0x4f, 0x52, 0x51, 0x28}, 0, 1,
};

uint16_t read16(const uint8_t *b) { return b[0] | (uint16_t(b[1]) << 8); }

bool validAxis(Axis a) {
  return a.maximum <= 4095 && a.center >= int(a.minimum) + 100 &&
         a.maximum >= int(a.center) + 100;
}

bool decode(const uint8_t *b, size_t n, Config &out) {
  if (n != kPacketSize || b[0] != 1 || b[13] < 5 || b[13] > 45 || (b[14] & 0x60)) return false;
  out.x = {read16(b+1), read16(b+3), read16(b+5)};
  out.y = {read16(b+7), read16(b+9), read16(b+11)};
  out.deadZonePercent = b[13];
  out.pointerSpeed = b[14] & 0x1f;
  out.repeat = !(b[14] & 0x80);
  if (!validAxis(out.x) || !validAxis(out.y) || out.pointerSpeed < 1 || out.pointerSpeed > 24) return false;
  for (size_t i = 0; i < out.keys.size(); ++i) {
    const uint8_t key = b[15+i];
    if (!keyboardProfiles::validUsage(key)) return false;
    out.keys[i] = key;
  }
  return true;
}
}

void controlSettings::load() {
  Preferences store;
  if (!store.begin(kNamespace, true)) return;
  Config loaded = get();
  Packet bytes{};
  if (store.getBytesLength(kKey) == bytes.size() &&
      store.getBytes(kKey, bytes.data(), bytes.size()) == bytes.size()) {
    Config decoded = loaded;
    if (decode(bytes.data(), bytes.size(), decoded)) loaded = decoded;
  }
  const uint16_t degrees = store.getUShort(kOrientationKey, 0);
  if (degrees < 360) loaded.orientationDegrees = degrees;
  std::lock_guard<std::mutex> guard(lock);
  current = loaded;
}

controlSettings::Config controlSettings::get() {
  std::lock_guard<std::mutex> guard(lock);
  return current;
}

controlSettings::Packet controlSettings::encode() {
  const Config c = get();
  const uint16_t axes[] = {c.x.minimum, c.x.center, c.x.maximum, c.y.minimum, c.y.center, c.y.maximum};
  Packet data{};
  data[0] = 1;
  for (size_t i = 0; i < 6; ++i) {
    data[1+i*2] = axes[i] & 0xff;
    data[2+i*2] = axes[i] >> 8;
  }
  data[13] = c.deadZonePercent;
  data[14] = c.pointerSpeed | (c.repeat ? 0 : 0x80);
  for (size_t i = 0; i < c.keys.size(); ++i) data[15+i] = c.keys[i];
  return data;
}

bool controlSettings::save(const uint8_t *bytes, size_t size) {
  Config next{};
  if (!decode(bytes, size, next)) return false;
  std::lock_guard<std::mutex> writer(writeLock);
  Preferences store;
  if (!store.begin(kNamespace, false) || store.putBytes(kKey, bytes, size) != size) return false;
  std::lock_guard<std::mutex> guard(lock);
  next.orientationDegrees = current.orientationDegrees;
  next.revision = current.revision + 1;
  current = next;
  return true;
}

bool controlSettings::saveOrientation(uint16_t degrees) {
  if (degrees >= 360) return false;
  std::lock_guard<std::mutex> writer(writeLock);
  if (get().orientationDegrees == degrees) return true;
  Preferences store;
  if (!store.begin(kNamespace, false) || store.putUShort(kOrientationKey, degrees) != sizeof(degrees)) return false;
  std::lock_guard<std::mutex> guard(lock);
  current.orientationDegrees = degrees;
  ++current.revision;
  return true;
}
