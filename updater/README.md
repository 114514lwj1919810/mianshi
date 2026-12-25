# AnimalRace USB Updater

This directory contains the standalone Android updater source. It listens for
boot and USB-mount events, validates the game package, skips identical SHA-256
packages, installs a newer signed APK, and can send the signed GD32 package
through the board serial link.

Build with `build.ps1` after setting:

- `JAVA_HOME`
- `ANIMALRACE_GRADLE_LAUNCHER`
- `ANIMALRACE_UPDATER_KEYSTORE`
- `ANIMALRACE_UPDATER_STORE_PASSWORD`
- `ANIMALRACE_UPDATER_KEY_ALIAS`
- `ANIMALRACE_UPDATER_KEY_PASSWORD`

The [cabinet setup guide](../docs/从空板到整机验收.md) links the designated signed
release APKs. Keystores, passwords, generated build outputs, and
device-specific package files are intentionally excluded from the repository.
