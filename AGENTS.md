# MyKey contributor instructions

- Keep the desktop companion and native Android companion in sync.
  `companion/MyKey.html` is the shared UI and settings logic. The Android
  Gradle build packages it directly. Make UI changes there and update the
  Android Bluetooth bridge when the shared page needs a new capability.
- When changing shared companion behavior or the Bluetooth settings contract,
  check the browser and Android paths together. Build and lint Android, verify
  that the APK contains the current HTML, and publish an updated signed APK
  with the matching `MyKey.html` as release assets. Deploy GitHub Pages from
  the published release after checking that its HTML matches the APK.
  Verify the live page against those assets. Preserve compatibility with
  existing firmware and companion versions where practical.
- Build firmware changes and flash the connected MyKey when the task calls for
  a device update. Report any checks that still require a physical device.
- Use CodeGraph first to locate or understand code when a `.codegraph/`
  directory exists. Keep indexing a user decision.
- Commit and push completed changes to the MyKey repository over SSH. Use the
  repository author Karthikeyan G A <g.a.karthikeyan@gmail.com>. Keep APK signing
  keys and credentials outside Git. Follow the Android release process in
  `README.md` when publishing an APK.
