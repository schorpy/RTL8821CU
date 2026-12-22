# Radio ABI notes (TahoeRealtekWiFi + RTL radio ABI)

State of the code at v1.0.15. The radio ABI is the set of `rtlRadio*` calls
that `RTL88AirLayer.kext` (the IO80211 and AWDL layer) uses to drive the radio
in `TahoeRealtekWiFi.kext`. The driver began as a fork of
danielnmaldonado/TahoeRealtekWiFi (v0.14.20 line), which had no AWDL support.
The ABI design and AirLayer are DrogaBox's work
([RTL8814Native](https://github.com/DrogaBox/RTL8814Native)).

## Where it lives

- `include/rtw/RTLRadioABI.h`: ABI-2 port of DrogaBox's header, with the same
  symbol names and layouts. It documents every call.
- `include/rtw/RTLRadioABIGlue.h` and a tap in
  `vendor/itl80211/openbsd/net80211/ieee80211_input.c`
  (`ieee80211_enqueue_data`): the data hook takes delivered Ethernet frames.
- `kext/RTWUSBController.{hpp,cpp}`: `callPlatformFunction` overrides and a
  dispatcher that runs every call on the driver's command gate.
- `kext/RTWControl.h` and `tools/rtwradio.c`: test access from user space.

## Calls

| Call | State |
|---|---|
| Abi, Mac, SetMac, Status, Channels | implemented |
| ScanStart, ScanCopy, Join, Leave | implemented; Join takes open and WPA2-PSK (CCMP) networks, WPA3-SAE is refused |
| DataHook, Tx | implemented (Ethernet frames) |
| AwdlHook, Tx80211 | implemented (raw AWDL frames) |
| SetChannel | implemented; parks the radio at 20 MHz while not associated |
| AwdlOffch | implemented; see "Time sharing" |
| AwdlPort | implemented; see "Port 1" |
| AwdlRate, AwdlTxStat | implemented; see "Limits" |
| AwdlAgg | `kIOReturnUnsupported`: AirLayer sends single frames |
| AwdlAfStat, AwdlWidth, AwdlPeers | not implemented, answer `kIOReturnUnsupported` |

## Port 1 (AwdlPort)

`awdl0` has its own MAC address, so the chip must acknowledge unicast frames
for a second address. `apply88AwdlPort` sets up port 1:

- `0x700`: the MAC address of `awdl0`; `0x708`: the AWDL BSSID.
- `0x102` bits 3:2: port 1 in ad-hoc mode.
- `0x551` bit 3: the port 1 function bit. Without it the chip does not
  acknowledge these frames. On the test Mac an iPhone then sent about 85% of
  its unicast frames again; with it (since v1.0.15), less than 1%.

The registers are lost when the radio stops, so they are written again at each
start. `RTWAwdlPortDiag` in ioreg shows them.

## Time sharing (AwdlOffch)

- macOS gives AirLayer a 16-slot channel sequence. AirLayer decides which
  slots to serve and when to move (`txTick`, `mccChannel` in
  `airlayer/Source/AirLayer/AWDLInterface.cpp`). The driver only carries out
  "go to this channel" and "back to the network" (channel 0).
- Leaving sends a null frame with PM set, holds the data queues and retunes.
  Returning retunes, sends PM clear and releases the queues.
- The call is synchronous (USB register writes). In one logged RTL8821CU run
  it took 17.5 ms on average and 30 ms at most, so AirLayer starts it early.
- If the switch fails, the driver goes back to the network's channel. It stops
  the radio only if that fails too. `RTWAwdlOffchDiag` counts both cases.

## Limits

- `AwdlOffch` always uses 20 MHz in the AWDL slot.
- The driver does not use MACID sleep, so frames can still arrive from the
  access point during a slot and are lost there.
- `AwdlTxStat`: the 8821C's TX report has only a tag and an acknowledged bit.
  `clean`, `lost` and `reports` are real; `retried` and `retried2` stay 0.
- When the network is on 6, 44 or 149, AirLayer stays on that channel and does
  not serve AWDL slots on the others.

## Build

    ./build.command --kext          # -> Release/TahoeRealtekWiFi.kext
    clang -O2 -Wall tools/rtwradio.c -framework IOKit -framework CoreFoundation \
        -o tools/rtwradio

`rtwradio` commands: `status | channels | scan | results | tx <hex> |
setchannel <ch> | offch <ch|0> | rate <idx|0> | txstat`.

## Status

- Runs on real hardware: TP-Link Archer T2UB Nano (RTL8821CU, `0bda:c820`),
  Intel, macOS 26.7.4 (25G429). Wi-Fi and AirDrop in both directions work.
- Still experimental: AirDrop discovery is not reliable every time, above all
  at a distance. Keep a known-good EFI to fall back to.
- There is no automated test for the radio ABI.

See [README.md](README.md) for installation, boot-args and troubleshooting.
