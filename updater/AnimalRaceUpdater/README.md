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

The updater is installed once through ADB. It then handles boot and USB mount
broadcasts independently from the Unity game.
