# RTL8821CU for macOS — native Wi-Fi, AirDrop and Bluetooth

> **Experimental.** Makes a Realtek **RTL8821CU** USB Wi-Fi + Bluetooth
> adapter work like a built-in Mac card on macOS Tahoe 26: the normal Wi-Fi
> menu, AirDrop over AWDL, and Bluetooth. AirDrop works at short range so far.

Tested with the **TP-Link Archer T2UB Nano** (`0bda:c820`) on macOS Tahoe
26.7.3 (25G342), Intel, OpenCore.

## What's in this repo

Three kexts, each in its own folder:

| Kext | Folder | Does |
|---|---|---|
| `TahoeRealtekWiFi.kext` | `kext/`, `src/`, `include/`, `vendor/` | USB Wi-Fi radio driver (rtw88 based), RTL8821CU only |
| `RTL88AirLayer.kext` | `airlayer/` | makes macOS treat the adapter as an Apple Wi-Fi card: `en1` Wi-Fi, `awdl0` AirDrop |
| `RealtekBluetoothFirmware.kext` | `bluetooth/` | loads the Bluetooth firmware; macOS's own Bluetooth stack does the rest |

```
 Wi-Fi menu · AirDrop · Bluetooth                 (macOS, unchanged)
        │                               │
 RTL88AirLayer.kext                 BlueToolFixup + RealtekBluetoothFirmware.kext
        │  rtlRadio* calls              │
 TahoeRealtekWiFi.kext                  │
        │  USB (Wi-Fi interface)        │  USB (Bluetooth interface)
 RTL8821CU combo adapter ───────────────┘
```

## Status

| Feature | State |
| --- | --- |
| Native Wi-Fi (scan, join, DHCP, data) | ✅ works |
| Fast joins (1–2 s), auto-reconnect | ✅ |
| Nearby networks kept in the Wi-Fi menu | ✅ (what the radio hears) |
| Activity LED (on with Wi-Fi, blinks with traffic) | ✅ |
| Bluetooth | ✅ |
| AirDrop iPhone → Mac | ✅ at ~10–50 cm, a photo in ~2 s |
| AirDrop Mac → iPhone | ✅ with the iPhone set to **Everyone for 10 Minutes** |
| AirDrop with no Wi-Fi network joined | ✅ (finding each other can take a few tries) |
| Unplugging / replugging the adapter while running | ✅ |
| AirDrop at 1 m or more | ❌ not reliable yet |

Use a **5 GHz network**, ideally on channel 149, the AirDrop channel. A USB
extension cable that puts the adapter in the open helps range.

Where the adapter sits matters more than anything else for AirDrop: AirDrop
first finds devices over the adapter's Bluetooth (4.2, low power), and the
iPhone only starts when it hears the Mac well. In tests a rear port next to the
HDMI cable gave about 30 dB less Bluetooth signal than a front port at the same
distance. Use a front port or an extension cable, away from HDMI and USB 3
cables.

By default the radio uses the lowest transmit power allowed in any country
(on 5 GHz channel 149 that is 7 dBm). `rtwregd=<region>` selects your
country's power table instead; see the boot-arg table below. Choosing the
region is your responsibility.

For Mac → iPhone, set the iPhone's AirDrop to **Everyone for 10 Minutes**
(it switches itself back to Contacts Only). In Contacts Only mode the iPhone
ignores the Mac's request, and the Mac reports "Declined". From a new iPhone,
the first transfer may ask for a code; if it then hangs, turn AirDrop off and
on on the iPhone.

## Supported adapters

The 12 RTL8821CU / RTL8811CU USB IDs the driver matches: `0bda:c820`,
`0bda:c811`, `0bda:c82b`, `0bda:2006`, `0b05:18e9` (ASUS USB-AC51),
`2001:331d` (D-Link DWA-171 C), and TP-Link `2357:0112`, `0113`, `0114`,
`0128`, `0129`, `012c`. Only `0bda:c820` has been tested. The Bluetooth kext
also matches other Realtek Bluetooth chips.

## Build

Needs an Intel Mac with full Xcode. The kernel SDK is downloaded on the first
build.

```sh
./build-all.sh          # all three kexts -> Release/
```

or one at a time:

```sh
./build.command                       # Release/TahoeRealtekWiFi.kext
cd airlayer && ./build_airlayer.sh    # airlayer/Build/RTL88AirLayer.kext
cd bluetooth && make                  # bluetooth/build/RealtekBluetoothFirmware.kext
```

## Install (OpenCore)

1. Copy to `EFI/OC/Kexts/`: `TahoeRealtekWiFi.kext`, `RTL88AirLayer.kext`,
   `RealtekBluetoothFirmware.kext`, plus from Acidanthera
   [**Lilu**](https://github.com/acidanthera/Lilu/releases) and
   [**BlueToolFixup**](https://github.com/acidanthera/BrcmPatchRAM/releases)
   (in the BrcmPatchRAM release; tested with 2.7.2, unmodified). BlueToolFixup
   is a Lilu plugin that lets macOS 12 and later use a non-Apple Bluetooth
   controller; RealtekBluetoothFirmware loads the firmware into it.
2. `config.plist` → `Kernel` → `Add`, in this order (as tested):

   | # | Kext | MinKernel |
   |---|---|---|
   | 1 | `Lilu.kext` | |
   | 2 | `RealtekBluetoothFirmware.kext` | 20.0.0 |
   | 3 | `TahoeRealtekWiFi.kext` | 22.0.0 |
   | 4 | `BlueToolFixup.kext` | 21.0.0 |
   | 5 | `RTL88AirLayer.kext` (always **after** `TahoeRealtekWiFi`) | |

   Other kexts can sit in between.
3. Boot-args (`NVRAM` → `Add` → `7C436110-AB2A-4BBB-A880-FE41995C9F82`):

   ```
   rtlair=2 rtlawdl=1 rtlawdl_tx=1 rtlawdl_mcc=1 rtlawdl_ratemax=2 rtlairtrust=<your build>
   ```

   `<your build>` is `sw_vers -buildVersion`, for example `25G342`.
4. Bluetooth NVRAM reset: in the same `7C436110-…` section, add
   `bluetoothExternalDongleFailed` (Data `00`) and
   `bluetoothInternalControllerInfo` (Data, 14 zero bytes), and list both
   under `NVRAM` → `Delete` → `7C436110-…`. macOS otherwise can remember a
   USB Bluetooth dongle as failed and stop using it.
5. **Do not** load IO80211FamilyLegacy, IOSkywalkFamily or AirPortBrcmNIC,
   and no Broadcom Bluetooth kexts (BrcmPatchRAM3, BrcmFirmwareRepo).
6. Reboot and join a 5 GHz network. For AirDrop: Finder → AirDrop → "Allow
   me to be discovered by: Everyone".

Keep a known-good EFI to fall back to while testing.

| Boot-arg | Effect |
| --- | --- |
| `rtlair=2` | native Wi-Fi |
| `rtlawdl=1` | create `awdl0` |
| `rtlawdl_tx=1` | AWDL transmit (needed for AirDrop) |
| `rtlawdl_mcc=1` | serve AirDrop time slots while connected to Wi-Fi |
| `rtlawdl_ratemax=2` | cap AirDrop data at 24 Mb/s (more robust at a distance) |
| `rtlairtrust=<build>` | start the AirLayer on a macOS build not yet in its validated list |
| `rtwregd=<region>` | optional transmit power table: `world` (default, lowest of all), `fcc`, `etsi`, `mkk`, `ic`, `kcc`, `acma`, `chile`, `ukraine`, `mexico`, `cn`, `qatar`, `uk`. Check with `ioreg -rc RTWUSBController -l -w0 \| grep -E 'RTW88(Region\|TxPower)'` |

## Troubleshooting

**No networks, LED stays off.** The LED lights up when the radio starts,
which happens when macOS turns Wi-Fi on and asks for the first scan. Check:

1. Wi-Fi is on: `networksetup -getairportpower enX` (enX = the Wi-Fi port
   from `networksetup -listallhardwareports`).
2. The boot-args are really active (`sysctl kern.bootargs`). If your config
   has them but this doesn't, list `boot-args` under `NVRAM` → `Delete` and
   reset NVRAM once.
3. The original "Tahoe Wi-Fi USB" app is **not** installed: its helper
   talks to the driver directly and conflicts with the AirLayer.
4. Why the driver refuses to start the radio, if it does:

   ```
   ioreg -rc RTWUSBController -l -w0 | grep -E 'RTWRadioNotReady|RTWRadioStartFailed|RTWRadioFault|RTW88PowerDefaults|RTWDiag(Attached|Present|Sleeping|Running|CoreError|UserRadioDisabled)'
   ```

   `RTWRadioNotReady` names the request that was refused and the state that
   caused it (for example `sleeping 1`). A value starting with
   `radio started; earlier:` is fine: the radio came up after that refusal
   (AirDrop asks before macOS turns Wi-Fi on at boot). `RTWRadioStartFailed`, if present, names
   the radio start step that failed and the board values involved. `RTW88PowerDefaults` counts transmit-power
   entries that are blank in the adapter's EEPROM and use Realtek's default
   values instead (0 on a fully programmed adapter; some RTL8821CU copies
   ship with a partly blank EEPROM). `RTWRadioFault` appears when any step of a
   scan or join stops the radio (for example `auth: station config` or
   `run: rates`) and shows the radio's state at that moment. Please include it in an issue,
   together with the AirLayer log:
   `ioreg -l -w0 | grep '"RTLAirLayerLog"' | head -1 | tr ',' '\n' | tail -40`
5. AirDrop finds no one: open AirDrop on the other device (unlocked, next to
   the Mac) and run, about 30 seconds later:

   ```
   ioreg -l -w0 | grep -oE '"(RTWAwdlRxDiag|RTLAwdlRx|RTWCoexDiag)" = "[^"]*"'
   ```

   `RTWAwdlRxDiag` counts the AirDrop frames the adapter received (with the
   receive filter registers), `RTLAwdlRx` how many of them the AirLayer
   accepted, and `RTWCoexDiag` how the driver shares the antenna with
   Bluetooth. `frames 0` while the other device is in AirDrop means it never
   started AirDrop towards this Mac: AirDrop first finds devices over
   Bluetooth LE. From an iPhone, keep its share sheet open next to the Mac for
   10-20 seconds: the Mac can take a while to appear there. If the Mac is
   joined to that iPhone's Personal Hotspot and `frames` stays at 0, turn the
   hotspot off and on again on the iPhone and rejoin: on the test Mac this
   brought the frames back once, when restarting the Mac's Wi-Fi did not. On one test Mac
   AirDrop stopped working until a macOS update, with the same driver; frames
   arriving (`frames` rising) mean the radio side works.

   AirDrop found but the transfer is slow or fails: during the transfer run
   `ioreg -l -w0 | grep -oE '"RTLAwdlRxDiag2" = "[^"]*"'`. `drop …` says where
   received frames were discarded, `old`/`dup` count frames the other device
   sent again (with `retry`: it did not hear the Mac's acknowledgement), and
   `restart`/`resync` how often it started its numbering over. Also include
   `ioreg -rc RTWUSBController -l -w0 | grep -E 'RTWAwdl(ResendDiag|PortDiag)'`:
   `resent after received` should stay a small part of `unicast`. Before
   v1.0.15 it was about 85% on the test Mac, because the adapter did not
   acknowledge AirDrop frames.
6. Wi-Fi keeps disconnecting: after a drop, run

   ```
   ioreg -rc RTWUSBController -l -w0 | grep RTWLinkLog
   ```

   It lists the last 16 connection events with the uptime in seconds:
   `deauth received, reason N` (the access point ended the connection),
   `state RUN -> SCAN` without one (beacons lost), key messages, and the
   Mac's own `deauth sent` when you disconnect. Please include it in an issue.
   Also include `ioreg -rc RTWUSBController -l -w0 | grep RTWDiagRX`:
   `RTWDiagRXRejectReceiver` counts frames for other devices that the driver
   ignored (a slowly rising number is normal).

## Origin

This repo is cut down from
[schorpy/TahoeRealtekWiFi](https://github.com/schorpy/TahoeRealtekWiFi)
(branch `unified-airlayer`), which supports 14 Realtek chips. Everything for
the other chips is removed: their backends, firmware, tables, docs, tests, and
the original menu-bar app (not needed with the AirLayer). The RTL8821CU code
path is unchanged.

## Credits

- **MaLd0n / DNMTechLabs**: the Tahoe Wi-Fi USB driver this is based on
  ([danielnmaldonado/TahoeRealtekWiFi](https://github.com/danielnmaldonado/TahoeRealtekWiFi)).
- **DrogaBox**: the AirLayer, the radio ABI design and the reverse engineering
  of the macOS AWDL stack ([RTL8814Native](https://github.com/DrogaBox/RTL8814Native)).
- **thegwchr**: RealtekBluetoothFirmware, a port of Linux's `btrtl.c`.
- The Linux **rtw88** and OpenBSD **net80211** / **rtwn** projects.

Full third-party notices: [CREDITS.md](CREDITS.md).

## License

GPL-2.0, see [LICENSE-GPL-2.0.txt](LICENSE-GPL-2.0.txt).
[airlayer/LICENSE](airlayer/LICENSE) (GPL-2.0) and
[bluetooth/LICENSE](bluetooth/LICENSE) (GPL-2.0-or-later) cover their
folders. Firmware: [firmware/LICENCE.rtlwifi_firmware.txt](firmware/LICENCE.rtlwifi_firmware.txt).
