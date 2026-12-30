# E-MU 0404 USB für Windows 11

[English](docs/README.en.md) · [Handbuch](docs/Handbuch.md) · [Testmatrix](TESTING.md) · [ko-fi.com/mrtreebark](https://ko-fi.com/mrtreebark) · [☕ Trinkgeld geben](https://ko-fi.com/mrtreebark/donate)

**[0404 NG · Beta 3 herunterladen](https://github.com/MrTreeBark/EMU0404_Win11_driver/releases/tag/v7.0.0-beta.3)** · Windows 11 x64 · ASIO für 32 und 64 Bit · Windows-Audio und MIDI optional

Der ASIO-Kern und die USB-Taktberechnung von 0404 NG basieren auf [Emu-USB-Audio-NG](https://github.com/bouncyball-git/Emu-USB-Audio-NG) von **[bouncyball](https://github.com/bouncyball-git)**.

![0404 NG Control Panel mit vier Aufnahmequellen, ASIO-Matrix und Hardwaresteuerung](docs/images/mix.png)

*Control Panel mit simulierten Pegeln und Beispielwerten für die Latenzkorrektur.*

## Projektziel

Die E-MU 0404 USB unter Windows 11 **ohne Testmodus** für Aufnahme und Wiedergabe nutzen. Der Windows-Treiber `WinUSB.sys` übernimmt den USB-Zugriff. Die Signaturprüfung für Kerneltreiber bleibt aktiv. Der Betrieb erfordert weder einen Creative-Treiber noch ein eigenes Stammzertifikat.

- **WinUSB-Brücke** · 0404 NG steuert die Streams im Benutzerprozess und passt die Wiedergabe an das Taktfeedback der E-MU an.
- **ASIO** · Mix und Studio unterstützen bei 48 kHz insgesamt bis zu vier gleichzeitige Clients. Andere Abtastraten und das Digitalprofil belegen das Gerät exklusiv.
- **Windows-Audio und MIDI** · Optionale Brücken über lokales USB/IP (`127.0.0.1`). ASIO funktioniert unabhängig davon.
- **[Control Panel](docs/Handbuch.md#control-panel)** · Aufnahmematrix, Pegel, Taktquelle und Latenzkorrektur.

![Die E-MU 0404 USB kommuniziert über WinUSB mit 0404 NG. ASIO greift direkt darauf zu, Windows-Audio und MIDI über lokales USB/IP.](docs/images/winusb.png)

Ein [Trinkgeld über Ko-fi](https://ko-fi.com/mrtreebark/donate) unterstützt die Weiterentwicklung von 0404 NG.

## Geräteprofile

| Gerät | Eingänge / Ausgänge | Abtastraten in kHz |
|---|---|---|
| **E-MU 0404 Studio** | 2 / 2 analog | 44,1 · 48 · 88,2 · 96 · 176,4 · 192 |
| **E-MU 0404 NG WinUSB** (Mix) | 4 / 2 mit separaten Begleitkanälen | 48 |
| **E-MU 0404 Digital** (optional) | 4 / 4 analog und S/PDIF | 44,1 · 48 · 88,2 · 96 |
| **E-MU 0404 NG** (WDM/WASAPI) | 2 / 2 mit 24 Bit | 48 |
| **E-MU 0404 MIDI** (WinMM) | 1 / 1 mit je 16 Kanälen | – |

## Installation

1. **Paket** · `EMU0404-7.0.0-beta.3-windows-x64.zip` aus den [Releases](https://github.com/MrTreeBark/EMU0404_Win11_driver/releases) oder dem [lokalen Build](docs/Handbuch.md#build) verwenden. SHA-256 mit `SHA256SUMS` vergleichen und das Archiv vollständig entpacken.
2. **Setup** · Die Setup-EXE installiert ASIO und Control Panel. Nur Windows-Audio und MIDI benötigen zusätzlich [usbip-win2](docs/Handbuch.md#2-komponenten-wählen). Dessen Installation kann USB-Hubs neu starten.
3. **USB prüfen** · E-MU einschalten und im Paketordner mit PowerShell 7 x64 `.\USB\Start-0404.ps1 -Mode Plan` ausführen. Bei `Ready` ist die Zuordnung vollständig. [Weitere Ergebnisse](docs/Handbuch.md#3-e-mu-mit-winusb-verbinden)
4. **DAW** · Für die erste Aufnahme **E-MU 0404 Studio**, 48 kHz, 512 Samples und internen Takt wählen. [Gitarre und Begleitung getrennt aufnehmen](docs/Handbuch.md#aufnahmepraxis)

## Beta-Status

- **Beta 3** behebt die MSI-Fehler 2228 und 2728. Audio- und MIDI-Code entsprechen Beta 2. Die S/PDIF-Anschlüsse und der physische MIDI-Rundlauf sind noch ungeprüft.
- **Sicherheit** · Das Setup ist unsigniert. Secure Boot und Speicherintegrität (HVCI) waren im Test bereits aus. Tests mit aktivierten Funktionen stehen noch aus. Schutzfunktionen unverändert lassen.

[Fehlersuche](docs/Handbuch.md#fehlersuche) · [Update und Entfernung](docs/Handbuch.md#update-und-entfernung) · [Teststand](docs/Handbuch.md#teststand)

**Grundlagen** · [Emu-USB-Audio-NG von bouncyball](https://github.com/bouncyball-git/Emu-USB-Audio-NG/tree/d9bb627c489cb971e03391e24f334b8738e7aa57) · [Virtual-Cables](https://github.com/tarekwasfy01/Virtual-Cables/tree/8a819c29971d30a73955178ac8a3aac00b1a5230) · [GPL-3.0-or-later](LICENSE) · [Lizenzhinweise](LICENSING.md) · [Drittkomponenten](NOTICE.txt)
