# E-MU 0404 USB on Windows 11

[Deutsch](../README.md) · [User guide](Guide.en.md) · [Test matrix](../TESTING.md) · [ko-fi.com/mrtreebark](https://ko-fi.com/mrtreebark) · [☕ Quick tip](https://ko-fi.com/mrtreebark/donate)

**[Download 0404 NG · Beta 3](https://github.com/MrTreeBark/EMU0404_Win11_driver/releases/tag/v7.0.0-beta.3)** · Windows 11 x64 · 32-bit and 64-bit ASIO · Optional Windows audio and MIDI

The ASIO engine and USB clock calculations in 0404 NG are based on [Emu-USB-Audio-NG](https://github.com/bouncyball-git/Emu-USB-Audio-NG) by **[bouncyball](https://github.com/bouncyball-git)**.

![0404 NG control panel with four recording sources, ASIO routing matrix and hardware controls](images/mix.png)

*Control panel with simulated levels and sample latency measurements.*

## Project scope

Recording and playback on the **E-MU 0404 USB without Windows Test Mode**. Microsoft's built-in `WinUSB.sys` driver handles USB access. Windows continues to enforce kernel-mode code integrity. No Creative driver or custom root certificate is required.

- **WinUSB bridge** · The user-mode transport controls streaming and adjusts playback to the hardware clock feedback.
- **ASIO** · At 48 kHz, Mix and Studio support up to four concurrent clients in total. Other sample rates and the Digital profile require exclusive access.
- **Windows audio and MIDI** · Optional bridges use local USB/IP (`127.0.0.1`). ASIO works independently.
- **[Control panel](Guide.en.md#mixer-and-control-panel)** · Recording matrix, levels, clock source and latency compensation.

![The E-MU 0404 USB connects to 0404 NG through WinUSB. ASIO connects directly. Windows audio and MIDI use local USB/IP.](images/winusb.png)

A [tip on Ko-fi](https://ko-fi.com/mrtreebark/donate) supports continued development of 0404 NG.

## Device profiles

| Device | Inputs / outputs | Sample rates in kHz |
|---|---|---|
| **E-MU 0404 Studio** | 2 / 2 analog | 44.1 · 48 · 88.2 · 96 · 176.4 · 192 |
| **E-MU 0404 NG WinUSB** (Mix) | 4 / 2 with separate backing channels | 48 |
| **E-MU 0404 Digital** (optional) | 4 / 4 analog and S/PDIF | 44.1 · 48 · 88.2 · 96 |
| **E-MU 0404 NG** (WDM/WASAPI) | 2 / 2 at 24 bits | 48 |
| **E-MU 0404 MIDI** (WinMM) | 1 / 1 with 16 channels each | – |

## Installation

1. **Package** · Use `EMU0404-7.0.0-beta.3-windows-x64.zip` from [Releases](https://github.com/MrTreeBark/EMU0404_Win11_driver/releases) or a [local build](Guide.en.md#building-from-source). Verify the SHA-256 hash against `SHA256SUMS` and extract the full archive.
2. **Setup** · Run the setup EXE to install ASIO and the control panel. Only Windows audio and MIDI require [usbip-win2](Guide.en.md#installation). Installing this dependency may restart USB hubs. Setup and the control panel use German labels.
3. **USB check** · Power on the interface. In PowerShell 7 x64, run `.\USB\Start-0404.ps1 -Mode Plan` from the extracted package. `Ready` confirms the WinUSB binding. [Other results](Guide.en.md#check-winusb)
4. **DAW** · Start with **E-MU 0404 Studio**, 48 kHz, 512 samples and internal clock. [Record guitar and backing on separate tracks](Guide.en.md#recording)

## Beta status

- **Beta 3** fixes MSI errors 2228 and 2728. Audio and MIDI code is unchanged from Beta 2. Physical S/PDIF connections and MIDI DIN loopback still need testing.
- **Security** · Setup is unsigned. Secure Boot and memory integrity (HVCI) were already off on the test system. Operation with these features enabled remains unverified. Leave security settings unchanged.

[Troubleshooting](Guide.en.md#troubleshooting) · [Maintenance and removal](Guide.en.md#maintenance-and-removal) · [Test coverage](Guide.en.md#test-coverage)

**Based on** · [Emu-USB-Audio-NG by bouncyball](https://github.com/bouncyball-git/Emu-USB-Audio-NG/tree/d9bb627c489cb971e03391e24f334b8738e7aa57) · [Virtual-Cables](https://github.com/tarekwasfy01/Virtual-Cables/tree/8a819c29971d30a73955178ac8a3aac00b1a5230) · [GPL-3.0-or-later](../LICENSE) · [Licensing](../LICENSING.md) · [Third-party notices](../NOTICE.txt)
