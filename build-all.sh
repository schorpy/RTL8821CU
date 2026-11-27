#!/bin/bash
# Build all three kexts into Release/. Does not install or load anything.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"
./build.command --kext
(cd airlayer && ./build_airlayer.sh)
(cd bluetooth && make)
rm -rf Release/RTL88AirLayer.kext Release/RealtekBluetoothFirmware.kext
cp -R airlayer/Build/RTL88AirLayer.kext Release/
cp -R bluetooth/build/RealtekBluetoothFirmware.kext Release/
echo
shasum -a 256 Release/TahoeRealtekWiFi.kext/Contents/MacOS/TahoeRealtekWiFi \
  Release/RTL88AirLayer.kext/Contents/MacOS/RTL88AirLayer \
  Release/RealtekBluetoothFirmware.kext/Contents/MacOS/RealtekBluetoothFirmware
echo "[OK] Kexts in $ROOT/Release/"
