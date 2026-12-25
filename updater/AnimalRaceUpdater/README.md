# Animal Race USB Updater

Standalone updater for the RK3128 Android board.

- [Download the signed updater APK](release/AnimalRaceUpdater_12140001.apk?raw=true)
- [Cabinet setup and boot autostart](../../docs/从空板到整机验收.md)

For a local release build, use `build.ps1` with JDK 8, the Android SDK and the
Gradle launcher. See [signing environment variables](../README.md).

## USB package names

The first matching APK is processed:

1. `/IAP/AnimalRace.apk`
2. `/IAP/AnimalRace_GD32_V32.apk`
3. `/AnimalRace.apk`
4. `/AnimalRace_GD32_V32.apk`

The APK must use package `com.example.animalrace` and the same signing
certificate as the installed game.

## Result files

- `<apk-name>.processed`: SHA256, version code, and successful update time.
- `AnimalRaceUpdater.log`: update history beside the APK.
- Internal log: `/data/data/com.example.animalrace.updater/files/update.log`.

After the first ADB install, remove the update card and trigger the updater
once. It has no launcher icon:

```powershell
adb shell am broadcast --include-stopped-packages -a com.example.animalrace.updater.FIRST_START -n com.example.animalrace.updater/.UpgradeReceiver
```

This starts the updater once; it does not change the Android boot policy.
Allow the updater in the cabinet system's autostart/background launch settings
where applicable, then reboot without a card and verify that the game opens.
Do not configure a second autostart entry for the game itself.
