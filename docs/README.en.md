# E-MU 0404 USB on Windows 11

[Deutsch](../README.md) · [Installation](#installation) · [Recording](#recording) · [Troubleshooting](#troubleshooting) · [Building from source](#building-from-source)

**0404 NG** connects the E-MU 0404 USB to 32-bit and 64-bit ASIO applications on Windows 11 x64. The optional Windows bridges provide recording, playback and MIDI ports for other applications. The physical interface uses Microsoft's in-box WinUSB driver. No test mode, custom root certificate or Creative driver is required.

This independent port builds on [Emu-USB-Audio-NG by bouncyball](https://github.com/bouncyball-git/Emu-USB-Audio-NG/tree/d9bb627c489cb971e03391e24f334b8738e7aa57). The installer is unsigned. The control panel and installer currently use German labels. The names below match the interface.

> [!IMPORTANT]
> **7.0.0-beta.3 · Pre-release.** For Windows, choose **EMU0404-7.0.0-beta.3-windows-x64.zip** and compare its SHA-256 hash with `SHA256SUMS`. Beta 3 fixes installer errors 2228 and 2728 in the original Beta 2 package. If a working Beta 2 is already installed, choose **Aktualisieren** in the new setup. Keep the existing WinUSB binding.

![Control panel preview with four recording sources, routing grid and hardware controls](images/mix.png)

*Simulated meters and settings. Measure latency on your own system.*

## Why this project exists

We wanted to keep recording with the E-MU 0404 USB on Windows 11 **without enabling Windows Test Mode**. The original AudioNG path on our test setup relied on a test-signed USB kernel driver. This port uses Microsoft's in-box `WinUSB.sys` for the physical interface. Windows continues to enforce kernel-mode code integrity.

## How the WinUSB bridge works

WinUSB gives the application access to the 0404's USB interfaces. Our user-mode transport implements the device protocol, starts the streams, transfers audio packets and adjusts playback to the hardware clock feedback. ASIO and the optional Windows bridges expose those streams to applications.

```mermaid
flowchart LR
    HW["E-MU 0404 USB"] <--> USB["Microsoft WinUSB · MI_00"]
    USB <--> T["0404 NG · USB transport"]
    T <--> A["ASIO · Mix / Studio / Digital"]
    A <--> D["DAW"]
    T <--> W["Optional audio bridge"]
    W <--> V["Local USB/IP · Windows audio"]
    V <--> P["WASAPI / WDM"]
    T <--> M["Optional MIDI bridge · IF3"]
    M <--> U["Local USB/IP · Windows MIDI"]
    U <--> I["MIDI application"]
```

- **ASIO** · The DAW loads a 32-bit or 64-bit DLL. At 48 kHz, Mix and Studio share `emu0404_hub.exe`, which combines playback and distributes capture on the same clock. Exclusive ASIO streams own the USB transport directly.
- **Windows audio** · The optional bridge joins the 48 kHz hub as another client. Through usbip-win2 it presents a virtual USB audio device to Windows. Applications without ASIO can use its playback and recording endpoints.
- **MIDI** · The MIDI bridge accesses the associated USB interface IF3. It shares the active audio process's WinUSB connection or opens the device itself when audio is idle.
- **Local transport** · Only the optional bridges use USB/IP. Both listen exclusively on `127.0.0.1`, port 32404 for audio and 32405 for MIDI. The TCP connections use no TLS. Both bridges check that the local peer is the Windows System process. Direct ASIO needs no USB/IP driver.

### Security settings on the test system

Development used Windows 11 Pro x64, version 26H2, build 26300.10253. These are observations from that system. **Keep your security settings in place.**

| Windows feature | Observed state |
|---|---|
| Test Mode / test signing | Off |
| Kernel-mode code integrity enforcement | On |
| Secure Boot | Already off |
| Core isolation → Memory integrity (HVCI) | Already off |
| Virtualization-based security (VBS) | Running |

[Memory integrity](https://learn.microsoft.com/en-us/windows/security/hardware-security/enable-virtualization-based-protection-of-code-integrity) is part of Core isolation. It is separate from BitLocker drive encryption. This project does not change any of these settings. Operation with Secure Boot or memory integrity enabled has yet to be verified on this system.

## Choose an audio path

| Device | Use | Channels | Rates in kHz |
|---|---|---|---|
| **E-MU 0404 Studio** | Direct analog recording | A/B in, Main L/R out | 44.1, 48, 88.2, 96, 176.4, 192 |
| **E-MU 0404 NG WinUSB** (Mix) | Capture instruments and backing tracks together | 4 in, 2 out | 48 |
| **E-MU 0404 Digital** | Optional experimental analog and S/PDIF profile | 4 in, 4 out | 44.1, 48, 88.2, 96 |
| **E-MU 0404 NG** | Optional Windows audio for WASAPI and WDM applications | 24-bit stereo in and out | 48 |
| **E-MU 0404 MIDI** | Optional MIDI 1.0 ports | 1 in and 1 out, 16 channels each | Independent |

Start with **Studio**, **48 kHz**, **512 samples** and internal clock. At 48 kHz, Mix and Studio share up to four ASIO client slots. The Windows audio bridge has a separate slot. Studio at other rates and Digital at all rates require exclusive access.

## Installation

1. **Check the hardware.** This project targets a single E-MU 0404 USB, `VID_041E&PID_3F04`, function `MI_00`. Other E-MU models and PCI cards are outside this build's scope. Save your work and close DAWs, the panel and existing 0404 bridges. If another package owns the device or ASIO registrations, use its own uninstaller first.
2. **Choose the components.** ASIO and the control panel are included. For Windows audio or MIDI, separately install [usbip-win2 0.9.8.1 x64](https://github.com/vadimgrn/usbip-win2/releases/tag/v.0.9.8.1) with UDE and filter support in its default location. Setup looks for the executables and the `usbip2_ude` and `usbip2_filter` services. ASIO alone works without this dependency.
3. **Extract the entire Windows package.** It contains the setup EXE, license notices and a `USB` folder. GitHub's **Download ZIP** is a source archive. See [Building from source](#building-from-source) for that route.
4. **Open setup.** Select **Windows-Audio und MIDI** and/or **ASIO Digital** if needed, then **Installieren**. Confirm UAC for the machine-wide installation. You can install with the interface disconnected. USB binding is a separate step.

> [!WARNING]
> The external USB/IP installer may restart USB hubs. Save open work and safely disconnect USB storage first. Input devices and USB audio may temporarily disconnect.

<details>
<summary>Installer preview</summary>

![Setup component selection](images/setup.png)

</details>

### Check WinUSB

Power on the interface. In 64-bit PowerShell 7, open the extracted Windows package directory and run the read-only check.

```powershell
.\USB\Start-0404.ps1 -Mode Plan
```

| Result | Next step |
|---|---|
| `Ready` | The driver and interface are present. No binding changes are needed. |
| `Unbound` | Code 28 with no assigned driver. The helper can bind Microsoft WinUSB. |
| `MissingGuid` | WinUSB is present. The helper can register the missing interface GUID. |
| `Conflict`, `DeviceError`, zero or multiple devices | Stop and check Device Manager, power, cabling and the existing driver. Resolve Code 43 before binding. |

Only for **Unbound** or **MissingGuid**, close audio applications and run the following. UAC will appear and the device function may restart. The helper checks the composite parent and targets only MI_00.

```powershell
.\USB\Start-0404.ps1 -Mode Apply
.\USB\Start-0404.ps1 -Mode Plan
```

### Start the optional ports

The Start menu provides **0404 NG Control Panel**, **0404 NG Windows Audio - Start** and **0404 NG MIDI - Start**. Audio and MIDI each have a separate **- Stop** shortcut. Start the required bridges before opening an application. Check the Windows default playback, recording and communications devices after connecting for the first time.

A fresh installation does not enable automatic startup. To run a bridge at sign-in, copy its **Start** shortcut into the folder opened by **Win + R** → `shell:startup`. ASIO needs neither bridge.

## Recording

### Recording a guitar and a backing track on separate tracks

1. Route the browser or mixer backing track to the **E-MU 0404 NG** Windows output. Open **E-MU 0404 NG WinUSB** in the DAW at 48 kHz.
2. Choose **Einzelspuren** in the panel. In Ardour, enable **Mix für alle DAWs** to use the matrix. Press **Übernehmen** and reopen the driver after changing the scope.
3. Assign ASIO input 1 to a mono guitar track and inputs 3/4 to a stereo backing track. Input 2 carries analog B. Arm the tracks you want to record.
4. Monitor the guitar with the physical Direct Monitor control. Disable the delayed second monitor path in the DAW or mixer.
5. For overdubs, mute the browser, play the recorded backing track from the DAW and arm only the new instrument track.

**Backing L/R** carries other clients' playback through the shared 48 kHz engine, including the Windows audio bridge. The client's own playback is subtracted. Only signals routed to this interface enter the backing channels. The physical headphone level and the direct monitor blend are separate from recording levels.

### Mixer and control panel

Each column is a source. Each row is a DAW input. Active cells sum into that input. Presets change the routing, so check faders and mutes separately.

| Preset | ASIO 1 | ASIO 2 | ASIO 3 | ASIO 4 |
|---|---|---|---|---|
| Einzelspuren | A | B | Backing L | Backing R |
| Backing | Backing L | Backing R | A | B |
| Gitarre | A | A | B | Silent |
| Mix | A + Backing L | B + Backing R | A | B |

**One guitar in the center of a stereo mix** · Start with **Mix**. On row **ASIO 2**, switch off **Eingang B** and switch on **Eingang A**. Leave **Backing R** selected. Input A now reaches both sides and the backing stays in stereo. For later level adjustments, record separate tracks instead.

Input meters are pre-fader and **ASIO-Summe** is post-fader. Windows playback alone may light up source meters while the ASIO sum remains idle. The sum follows an active matrix-enabled ASIO client. The faders range from −60 to +24 dB. Double-click to reset to unity. **M** mutes the source. The floating-point mix adds sources without automatic attenuation. Leave headroom for peaks.

The matrix defaults to recognized Audacity processes. **Mix für alle DAWs** extends it to other Mix hosts. Studio and Digital stay direct. Voicemeeter and the Windows bridge bypass the matrix.

**Auslesen** reads hardware status. The panel displays firmware, clock, digital input status, stream count and USB losses. Hardware controls take effect immediately. Set clock and device rate while idle. The Studio rate and buffer are preferences for the next ASIO open. **Übernehmen** saves settings for this Windows account. **Verwerfen** discards pending edits and leaves applied hardware changes in place.

### Host setup

- **Ardour** · Select PortAudio, ASIO and the same 0404 profile for input and output. Assign track inputs in the routing grid. For MIDI choose **WinMME** and enable **E-MU 0404 MIDI**.
- **Audacity** · In an ASIO-capable build, choose the actual 0404 profile in both directions. Select four recording channels and record to new tracks for separate sources. For stereo in other builds, use the Windows bridge.
- **Voicemeeter** · For direct ASIO, select the interface on **A1** and patch the inputs. If another device is the master, use the WDM endpoints. Check output delays and duplicate monitoring.

### Latency calibration

The driver offers 128, 256, 512 and 1,024 samples. Reported buffer time is only part of round-trip latency. Compensation aligns recorded takes. It cannot remove a delayed software monitoring path.

1. Stop other streams. Connect **Main Out L** to **Input A** with a jack cable. Disable Direct Monitor and phantom power. Lower input gain and speaker volume. Disable software feedback paths.
2. Choose the rate and buffer. Click **Messen**, then confirm the four quiet pulses. A valid measurement is stored per rate and buffer in the current user's profile.
3. Enable **Messwert melden**, apply and reopen ASIO. Check for additional manual offsets in the DAW to avoid double compensation.
4. Repeat for the combinations you use. The backing alignment uses the **48 kHz / 128 samples** measurement even if the host requests larger buffers.

Without a valid value the driver estimates software latency. The Digital profile bypasses analog compensation.

## MIDI and S/PDIF

Connect keyboard MIDI OUT to 0404 MIDI IN, or 0404 MIDI OUT to the external instrument's MIDI IN. MIDI carries events. Use a virtual instrument or the external instrument's audio output to hear sound.

**MIDI aktiv** indicates USB hardware access. **MIDI wartet** means access is pending. **Diagnose** shows event counters and overflows. Finish held notes and SysEx transfers before unplugging or changing the audio engine. Events may be lost during handover or reconnection.

**E-MU 0404 Digital** maps analog A/B and Main L/R to channels 1/2, and S/PDIF left/right to 3/4. Close other audio streams. The host sets rate and buffer. Choose coaxial or optical on the interface. **Digital Out** sets the S/PDIF or AES Pro format. For external clock, supply a matching signal and select the source while idle. Confirm lock and avoid clock loops. [Hardware manual](https://files.creative.com/manualdn/Manuals/TSD/11592/0x8166DF7E/0404-USB-EN.pdf#page=19)

<details>
<summary>Experimental digital profile preview</summary>

![Digital profile with four input and four output meters](images/digital.png)

</details>

## Troubleshooting

| Symptom | Check |
|---|---|
| No ASIO device | Confirm that the host supports ASIO. Restart it after installation. The Windows Sound list only shows the optional Windows endpoints. |
| Windows component disabled | Check the USB/IP dependency and both services. Reopen setup. |
| No audio | Check for `Ready`, read the hardware status and verify the selected profile, bridge and output. |
| Cannot change rate | Close other streams and stop Windows audio if necessary. Use Studio or Digital outside 48 kHz. Check clock lock. |
| No MIDI port | Start MIDI separately, check the panel status and rescan or restart the host. |
| Distortion or dropouts | Read diagnostics before restarting. Check clock, sample rate, headroom and buffer size. Compare direct ASIO with the mixer path. |
| No stream after reconnecting | Wait for enumeration, reopen the host engine and restart the affected bridge if necessary. |
| Misaligned takes | Verify rate, buffer, calibration and additional host offsets. Check monitoring separately. |

For a useful bug report, include Windows version, host and architecture, profile, rate, buffer and reproduction steps. Review **Diagnose** output for private information before sharing it. Keep registry exports and memory dumps private.

## Maintenance and removal

Close audio applications, the panel and both bridges. Reopen the current setup for **Ändern / Reparieren** or **Deinstallieren**. A newer package offers **Aktualisieren**. You can also uninstall through Windows Settings → Apps → Installed apps.

USB binding, per-user settings, manually created startup shortcuts and usbip-win2 remain separate. Remove any startup copies you made. To undo a binding recorded by the helper, reconnect the same interface and run this command from the extracted Windows package.

```powershell
.\USB\Start-0404.ps1 -Mode Undo
```

## What has been tested?

Beta 3 updates the installer, package checks and documentation. The audio and MIDI source code is unchanged from Beta 2. The hardware results below were obtained with the corrected Beta 2 installation. See the [test matrix](../TESTING.md) for the separate Beta 3 package checks.

- The corrected MSI installed on a Windows 11 system with WinUSB already bound. User settings and calibrations were preserved. Fresh binding, repair, upgrade and removal still need broader testing.
- Registered x86 and x64 Mix and Studio drivers passed full-duplex tests at 48 kHz / 1,024 samples. Shared and exclusive WASAPI and concurrent ASIO/WASAPI passed. The first Windows audio run delivered too few frames. Six subsequent checks passed. Cold starts need more investigation.
- Windows opened the MIDI input and output simultaneously. Ardour 9.12's installed PortAudio backend reported the WinMME port available and enabled. Physical DIN timing, SysEx and handover still require testing.
- Digital registration, four-channel enumeration and simulated packets were tested. Coaxial and optical loopback, external clock and lock loss remain unverified. Long recordings, higher rates, hotplug and suspend/resume need further testing. See the [test matrix](../TESTING.md).

## Building from source

Use Windows 11 x64, PowerShell 7.2+, Visual Studio 2022 or Build Tools with MSVC v143 for x86 and x64, Windows SDK, .NET Framework 4.8, CMake 3.24+, Python 3 and Go 1.22+ for Windows amd64. From the repository root run

```powershell
.\NG-WinUSB\installer\Build.ps1
```

The [build](../NG-WinUSB/installer/Build.ps1) uses the included sources and runs native tests, Go checks, UI previews and MSI validation without opening an audio stream. Use `-Go` for a custom Go executable path and `-NativeOnly` to skip packaging. Test results are in `NG-WinUSB/build/release/`. Distribute the complete output under `NG-WinUSB/artifacts/release/<version>/` including `SHA256SUMS` and license notices. [VERSION](../VERSION) controls binary and package versions.

The [ASIO engine](../NG-WinUSB/asio/) uses a shared user-mode hub at 48 kHz. The [control panel](../NG-WinUSB/mixer/) manages routing and calibration. The [optional bridges](../NG-WinUSB/windows/emu-uac1/) use local USB/IP connections on `127.0.0.1:32404` for audio and `127.0.0.1:32405` for MIDI.

## Credits and licensing

The ASIO engine and USB clock logic derive from [Emu-USB-Audio-NG by bouncyball](https://github.com/bouncyball-git/Emu-USB-Audio-NG/tree/d9bb627c489cb971e03391e24f334b8738e7aa57). The Windows port replaces access to the upstream kernel driver with WinUSB from user space. The USB/IP bridges incorporate parts of [Virtual-Cables](https://github.com/tarekwasfy01/Virtual-Cables/tree/8a819c29971d30a73955178ac8a3aac00b1a5230).

[GPL-3.0-or-later](../LICENSE). Third-party notices and terms are in [NOTICE.txt](../NOTICE.txt) and [LICENSING.md](../LICENSING.md). ASIO is a registered trademark of Steinberg Media Technologies GmbH. This community project is independent of Creative, E-MU and Steinberg.
