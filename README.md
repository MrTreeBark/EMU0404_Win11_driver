# E-MU 0404 USB für Windows 11

[English](docs/README.en.md) · [Installation](#installation) · [Aufnahmepraxis](#aufnahmepraxis) · [Fehlersuche](#fehlersuche) · [Build](#build) · [Testmatrix](TESTING.md)

**0404 NG** bringt die E-MU 0404 USB unter Windows 11 x64 in die DAW und auf Wunsch in die Windows-Soundeinstellungen. ASIO-Anwendungen in 32 und 64 Bit greifen über Microsoft WinUSB auf das Interface zu. Das Control Panel steuert den Aufnahmemix, die Geräteparameter und die Latenzkorrektur.

**7.0.0-beta.3 · Vorabversion.** Unabhängiges Community-Projekt auf Basis von [Emu-USB-Audio-NG von bouncyball](https://github.com/bouncyball-git/Emu-USB-Audio-NG/tree/d9bb627c489cb971e03391e24f334b8738e7aa57). Kein Windows-Testmodus, kein eigenes Stammzertifikat und kein Creative-Treiber erforderlich. Das Setup ist unsigniert. Die optionale Windows-Integration benötigt einen separat installierten USB/IP-Treiber.

> [!IMPORTANT]
> Für Windows das Release-Archiv **EMU0404-7.0.0-beta.3-windows-x64.zip** wählen und die SHA-256-Prüfsumme mit `SHA256SUMS` vergleichen. Beta 3 behebt die Installer-Fehler 2228 und 2728 der ursprünglichen Beta 2. Wer bereits eine funktionierende Beta 2 verwendet, kann im neuen Setup **Aktualisieren** wählen. Eine vorhandene, funktionsfähige WinUSB-Zuordnung bleibt bestehen.

![0404 NG Control Panel mit vier Quellen, ASIO-Matrix, Hardwarestatus und Latenzkorrektur](docs/images/mix.png)

*Vorschau mit simulierten Pegeln. Kalibrierwerte werden auf dem eigenen System gemessen.*

## Warum dieses Projekt entstanden ist

Wir wollten eine E-MU 0404 USB unter Windows 11 weiter für Aufnahmen nutzen, **ohne den Windows-Testmodus einschalten zu müssen**. Der ursprüngliche AudioNG-Weg benötigte dafür in unserem Aufbau einen eigenen, testsignierten USB-Kerneltreiber. 0404 NG verwendet für die physische Verbindung stattdessen den von Microsoft mitgelieferten Treiber `WinUSB.sys`. Die Windows-Prüfung für Kerneltreiber bleibt aktiv.

## Wie die WinUSB-Brücke funktioniert

WinUSB gibt unserem Programm Zugriff auf die USB-Schnittstellen der 0404. Die E-MU spricht darüber weiterhin ihr eigenes Protokoll. Unser Code im Benutzerprozess übernimmt das Starten der Streams, die Übertragung der Audiopakete und die Anpassung der Wiedergabe an das Taktfeedback der Hardware. Erst die ASIO-Treiber und die optionalen Windows-Brücken machen diese Daten für Anwendungen nutzbar.

```mermaid
flowchart LR
    HW["E-MU 0404 USB"] <--> USB["Microsoft WinUSB · MI_00"]
    USB <--> T["0404 NG · USB-Transport"]
    T <--> A["ASIO · Mix / Studio / Digital"]
    A <--> D["DAW"]
    T <--> W["Optionale Audio-Brücke"]
    W <--> V["Lokales USB/IP · Windows-Audio"]
    V <--> P["WASAPI / WDM"]
    T <--> M["Optionale MIDI-Brücke · IF3"]
    M <--> U["Lokales USB/IP · Windows-MIDI"]
    U <--> I["MIDI-Anwendung"]
```

- **ASIO** · Die DAW lädt die passende 32- oder 64-Bit-DLL. Bei 48 kHz teilen sich Mix und Studio einen Audioprozess (`emu0404_hub.exe`). Dieser bündelt die Wiedergabe und verteilt die Aufnahme mit einer gemeinsamen Zeitbasis an alle Clients. Im exklusiven Betrieb übernimmt der ASIO-Client den USB-Transport direkt.
- **Windows-Audio** · Die optionale Brücke hängt als weiterer Client am 48-kHz-Prozess. Über usbip-win2 stellt sie Windows ein virtuelles USB-Audiogerät bereit. Dadurch erscheinen Aufnahme und Wiedergabe auch in Anwendungen ohne ASIO.
- **MIDI** · Die MIDI-Brücke nutzt die zugehörige USB-Schnittstelle IF3. Bei laufendem Audio teilt sie sich die geöffnete WinUSB-Verbindung mit dem Audioprozess. Im Leerlauf kann sie das Gerät selbst öffnen.
- **Lokale Verbindung** · Nur die optionalen Brücken verwenden USB/IP. Sie lauschen ausschließlich auf `127.0.0.1`, Audio auf Port 32404 und MIDI auf 32405. Die Verbindung verwendet kein TLS. Beide Brücken prüfen, ob der lokale Gegenpart der Windows-Systemprozess ist. Für ASIO allein wird kein USB/IP-Treiber benötigt.

### Sicherheitszustand des Testsystems

Bei der Entwicklung lief Windows 11 Pro x64, Version 26H2, Build 26300.10253. Die folgenden Werte beschreiben die Testumgebung. **Für die Einrichtung keine Schutzfunktionen abschalten.**

| Windows-Funktion | Zustand beim Test |
|---|---|
| Testmodus / Testsignierung | Aus |
| Windows-Codeintegrität für Kerneltreiber | Ein |
| Secure Boot | Bereits aus |
| Kernisolierung → Speicherintegrität (HVCI) | Bereits aus |
| Virtualisierungsbasierte Sicherheit (VBS) | Aktiv |

[Speicherintegrität](https://learn.microsoft.com/de-de/windows/security/hardware-security/enable-virtualization-based-protection-of-code-integrity) ist eine Funktion der Kernisolierung. Sie ist von der BitLocker-Laufwerksverschlüsselung unabhängig. Das Projekt ändert keine dieser Systemeinstellungen. Der Betrieb mit aktivem Secure Boot oder aktiver Speicherintegrität ist auf diesem Testsystem noch nicht bestätigt.

## Welches Gerät auswählen?

| Anwendung | Auswahl | Eingang → Ausgang | Abtastraten in kHz |
|---|---|---|---|
| Getrennte Mikrofon-, Instrumenten- oder Line-Spuren | **E-MU 0404 Studio** | Analog A/B → Main L/R | 44,1 · 48 · 88,2 · 96 · 176,4 · 192 |
| Instrument und Begleitung gleichzeitig aufnehmen | **E-MU 0404 NG WinUSB** (Mix) | 4 Aufnahmekanäle → Main L/R | 48 |
| Analog und S/PDIF parallel | **E-MU 0404 Digital** (optional) | 4 direkte Eingänge → 4 Ausgänge | 44,1 · 48 · 88,2 · 96 |
| Browser, Windows, WASAPI, WDM-Mixer | **E-MU 0404 NG** (optional) | A/B und Stereoausgang, 24 Bit | 48 |
| MIDI-Tastatur oder Klangerzeuger | **E-MU 0404 MIDI** (optional) | 1 MIDI-Eingang und 1 Ausgang mit je 16 Kanälen | unabhängig |

Für die erste Aufnahme **Studio**, **48 kHz**, **512 Samples** und internen Takt wählen. Ist das Projekt stabil, kann die Puffergröße reduziert werden. Bei 48 kHz teilen sich Mix und Studio bis zu vier direkte ASIO-Plätze. Die Windows-Brücke hat einen eigenen Platz. Studio mit einer anderen Rate und Digital mit jeder Rate beanspruchen das Gerät exklusiv.

## Installation

### 1. Voraussetzungen prüfen

- **Hardware** · E-MU **0404 USB**, `VID_041E&PID_3F04`, USB-Funktion `MI_00`. Nur ein passendes Interface anschließen. PCI-Karten, 0202, 0204 und Tracker Pre sind nicht Ziel dieses Builds.
- **System** · Windows 11 x64, PowerShell 7 x64 für den USB-Helfer, Administratorrechte für Setup und Änderungen an der USB-Zuordnung.
- **Paket** · Das Windows-ZIP vollständig entpacken. Es enthält die Setup-EXE, den Ordner `USB` und Lizenztexte. GitHubs **Download ZIP** enthält den Quellcode. Wer aus den Quellen arbeitet, beginnt beim [Build](#build).
- **Vor dem Wechsel** · Projekte speichern. DAWs, Control Panel und laufende 0404-Brücken schließen. Belegt ein älterer Treiber dieselbe USB-Funktion oder dieselben ASIO-Namen, dessen eigenen Rückbau verwenden. Die MSI übernimmt keine fremden Registrierungen.

### 2. Komponenten wählen

Die Setup-EXE aus dem Windows-Paket öffnen. Das Interface darf für diesen Schritt getrennt bleiben. **ASIO und Control Panel** sind immer enthalten. **Windows-Audio und MIDI** sowie **ASIO Digital** sind getrennt wählbar. **Installieren** startet die systemweite Installation über UAC.

<details>
<summary>Komponentenauswahl im Installer</summary>

![Installer mit ASIO, optionaler Windows-Brücke und optionalem Digitalprofil](docs/images/setup.png)

</details>

Für **Windows-Audio oder MIDI** zuerst [usbip-win2 0.9.8.1 für x64](https://github.com/vadimgrn/usbip-win2/releases/tag/v.0.9.8.1) mit UDE und Filter separat installieren. Der Installer erkennt die Programme im Standardordner und die Dienste `usbip2_ude` und `usbip2_filter`. Nach der Installation der Abhängigkeit das 0404-Setup erneut öffnen.

> [!WARNING]
> Das externe USB/IP-Setup kann USB-Hubs neu starten. Arbeit speichern und USB-Laufwerke sicher trennen. Maus, Tastatur und andere USB-Geräte können kurz ausfallen. Für reinen ASIO-Betrieb genügt die Grundinstallation.

### 3. E-MU mit WinUSB verbinden

Die Softwareinstallation und die Zuordnung der physischen USB-Funktion sind getrennt. Die 0404 einschalten. **PowerShell 7 x64** im entpackten Windows-Paket öffnen und zuerst nur prüfen.

```powershell
.\USB\Start-0404.ps1 -Mode Plan
```

| Ergebnis | Vorgehen |
|---|---|
| `Ready` | WinUSB und die Geräteschnittstelle sind bereit. Direkt zur Geräteauswahl wechseln. |
| `Unbound` | Die Funktion meldet Code 28 ohne Treiber. Der Helfer kann Microsoft WinUSB zuordnen. |
| `MissingGuid` | WinUSB ist zugeordnet. Der Helfer kann die fehlende Geräte-GUID ergänzen. |
| `Conflict`, `DeviceError`, kein oder mehr als ein Gerät | Anhalten. Geräte-Manager, Stromversorgung, USB-Kabel und vorhandenen Treiber prüfen. Bei Code 43 muss zuerst die USB-Erkennung funktionieren. |

Nur bei **Unbound** oder **MissingGuid** die folgende Änderung ausführen. Die Gerätefunktion kann dabei neu starten. UAC bestätigen und anschließend erneut prüfen.

```powershell
.\USB\Start-0404.ps1 -Mode Apply
.\USB\Start-0404.ps1 -Mode Plan
```

Der Helfer prüft die Gerätekennung und das übergeordnete USB-Verbundgerät. Er arbeitet nur an `MI_00`. Bei einem Konflikt keine anderen USB-Geräte oder Hubs umstellen. Den Ordner `USB` für einen späteren Rückbau aufbewahren.

### 4. Audio und MIDI starten

| Startmenü | Wirkung |
|---|---|
| **0404 NG Control Panel** | Hardware auslesen, Matrix und ASIO-Vorgaben einstellen, Diagnose öffnen |
| **0404 NG Windows Audio - Start** / **- Stop** | Windows-Wiedergabe und -Aufnahme bereitstellen bzw. entfernen |
| **0404 NG MIDI - Start** / **- Stop** | MIDI-Port unabhängig von Windows-Audio bereitstellen bzw. entfernen |

ASIO lässt sich nach der USB-Einrichtung direkt in der DAW auswählen. Für Windows-Audio und MIDI die jeweilige Brücke **vor** der Anwendung starten. Die Namen der Windows-Endpunkte hängen von der Sprache und eigenen Umbenennungen ab. Beim ersten Verbinden die Windows-Standardgeräte für Wiedergabe, Aufnahme und Kommunikation prüfen.

Eine Neuinstallation richtet keinen Autostart ein. Für einen automatischen Start bei der Anmeldung `Win + R` drücken, `shell:startup` öffnen und eine **Kopie** der gewünschten Startverknüpfung hineinlegen. Stop-Verknüpfungen gehören nicht in diesen Ordner.

## Control Panel

- **Auslesen** fragt die E-MU im Leerlauf ab. Bei laufendem Audio zeigt das Panel unter anderem die aktuelle Rate, den Takt, den digitalen Eingang, die Firmware, die Zahl der Streams und USB-Verluste.
- **Hardware** wirkt unmittelbar am Gerät. Hier lassen sich der Soft Limiter, das digitale Ausgangsformat, die Taktquelle und die Geräterate wählen. Takt und Geräterate nur im Leerlauf ändern. Für eine manuell gewählte Geräterate den internen Takt verwenden.
- **ASIO** speichert die bevorzugte Studio-Rate und die Puffergröße für das nächste Öffnen. Die DAW kann diese Vorgaben ersetzen. Im Mix gilt immer 48 kHz. Die Geräterate im Leerlauf und die ASIO-Vorgabe sind getrennte Einstellungen.
- **Übernehmen** speichert die Matrix und die ASIO-Vorgaben für das aktuelle Windows-Konto. Laufende, bereits für die Matrix eingerichtete Clients können den neuen Mix übernehmen. **Verwerfen** lädt die gespeicherten Werte und setzt keine direkt geänderten Hardwareparameter zurück.

## Aufnahmepraxis

### Gitarre und Begleitung auf getrennten Spuren

1. Windows-Audio starten. Die Begleitung aus dem Browser oder einem Mixer an den **E-MU 0404 NG**-Wiedergabeausgang schicken. In der DAW **E-MU 0404 NG WinUSB** mit 48 kHz öffnen.
2. Im Panel **Einzelspuren** wählen. Für die Matrix in Ardour **Mix für alle DAWs** aktivieren und **Übernehmen** drücken. Nach einem Profilwechsel das Audiogerät erneut öffnen.
3. In der DAW eine Monospur an ASIO 1 für Eingang A und eine Stereospur an ASIO 3/4 für die Begleitung anschließen. Eingang B steht separat auf ASIO 2 zur Verfügung. Beide gewünschten Spuren aufnahmebereit schalten.
4. Zum direkten Abhören der Gitarre **Direct Monitor** an der E-MU verwenden. Den gleichen Eingang in der DAW und im Windows-Mixer nicht nochmals auf die Lautsprecher zurückführen. Andernfalls hört man ein verzögertes Doppel.
5. Für den nächsten Take die externe Begleitung stummschalten. Die aufgenommene Stereospur in der DAW abspielen und nur die neue Instrumentenspur aufnehmen.

**Woher kommt Backing L/R?** Der gemeinsame 48-kHz-Prozess liefert die Wiedergabe der jeweils anderen Clients, einschließlich der Windows-Brücke. Der eigene DAW-Ausgang wird abgezogen. So wird eine bereits aufgenommene Spur beim Overdub nicht automatisch mitkopiert. Ein Browser auf einem anderen Audiogerät erscheint hier nur, wenn sein Signal zusätzlich zur E-MU geroutet wird. Die Hardware-Direktabhöre und die Stellung des Kopfhörerreglers sind kein Teil des Aufnahmemixes.

### Aufnahmematrix und Pegel

Jede Spalte ist eine Quelle, jede Zeile ein ASIO-Eingang der DAW. Aktivierte Felder addieren die Quellen dieses Kanals. Die vier Presets ändern die Zuordnung. Fader und Stummschaltungen separat kontrollieren.

| Preset | ASIO 1 | ASIO 2 | ASIO 3 | ASIO 4 |
|---|---|---|---|---|
| Einzelspuren | A | B | Backing L | Backing R |
| Backing | Backing L | Backing R | A | B |
| Gitarre | A | A | B | stumm |
| Mix | A + Backing L | B + Backing R | A | B |

**Eine Gitarre mittig im Stereomix** · Das Preset **Mix** legt A links und B rechts ab. In der Zeile **ASIO 2** das Feld **Eingang B** ausschalten und **Eingang A** einschalten. **Backing R** bleibt aktiv. So liegt die Gitarre auf beiden Seiten und die Begleitung bleibt stereo. Für eine spätere Pegelkorrektur die Quellen auf getrennten Spuren aufnehmen.

Die Quellmeter zeigen den Pegel **vor** den Fadern, die ASIO-Summe den Pegel **danach**. Eine reine WDM-Wiedergabe kann Quellpegel liefern, während die ASIO-Summe inaktiv bleibt. Sie folgt einem aktiven ASIO-Client mit eingeschalteter Matrix.

Die Fader reichen von −60 bis +24 dB. Doppelklick setzt einen Fader auf 0 dB. **M** schaltet die Quelle stumm. Die Matrix summiert in Gleitkomma ohne automatische Pegelabsenkung. Bei mehreren Quellen ausreichend Reserve lassen. Die Hardwarefunktion **Soft Limiter** ist von dieser Summierung getrennt.

Die Matrix gilt standardmäßig für erkannte Audacity-Prozesse. **Mix für alle DAWs** erweitert sie auf weitere Mix-Clients. Studio und Digital bleiben direkt. Voicemeeter und die Windows-Brücke sind vom Matrixmix ausgenommen.

### Ardour, Audacity und Voicemeeter

- **Ardour** · Im Audio/MIDI-Setup PortAudio und ASIO wählen. Ein- und Ausgang auf dasselbe 0404-Profil stellen. In der Routing-Matrix die Spureingänge zuweisen. Für MIDI **WinMME** auswählen und **E-MU 0404 MIDI** aktivieren.
- **Audacity** · Bei einem Build mit ASIO-Unterstützung den tatsächlichen 0404-Treiber in beiden Richtungen wählen. Für getrennte Quellen vier Aufnahmekanäle und neue Spuren verwenden. Vorhandene Stereospuren übernehmen keine vier unabhängigen Eingänge. Ohne ASIO-Unterstützung die Windows-Brücke für Stereo nutzen.
- **Voicemeeter** · Für den direkten ASIO-Weg bei **A1** das 0404-Profil wählen und die Eingänge im ASIO-Patch zuordnen. Für einen anderen Hauptausgang kann die E-MU über WDM angebunden werden. Bei mehreren Ausgängen deren zusätzliche Verzögerungen und eventuelle doppelte Monitorwege prüfen.

### Latenz und Spurausrichtung

Die Puffergrößen sind **128, 256, 512 und 1.024 Samples**. Die im Panel angezeigte Zeit pro Puffer beschreibt nur einen Teil der Laufzeit. Eine Messung ordnet später aufgenommene Spuren zeitlich ein. Die Verzögerung eines Software-Monitorwegs bleibt hörbar.

1. Andere Audiostreams schließen. **Main Out L** per Klinkenkabel mit **Eingang A** verbinden. Direct Monitor und Phantomspeisung ausschalten, Gain niedrig einstellen und Lautsprecher leise stellen. Keine Software-Rückführung aktivieren.
2. Im Panel gewünschte Rate und Puffergröße auswählen. **Messen** startet nach Bestätigung vier leise Impulse. Ein gültiger Wert wird für diese Kombination im Benutzerkonto gespeichert.
3. **Messwert melden** aktivieren, **Übernehmen** wählen und den ASIO-Treiber neu öffnen. Eine manuelle Zusatzkorrektur in der DAW prüfen, damit die Laufzeit nicht doppelt kompensiert wird.
4. Für weitere verwendete Kombinationen wiederholen. Für die interne Ausrichtung der Begleitung ist die Messung **48 kHz / 128 Samples** relevant, auch wenn die DAW einen größeren Puffer verwendet.

Ohne passenden Messwert schätzt der Treiber die Softwarelaufzeiten. Das Digitalprofil verwendet keine analoge Kalibrierung.

## MIDI

Die optionale Brücke stellt einen USB-MIDI-1.0-Port mit 16 Kanälen je Richtung bereit. MIDI OUT der Tastatur mit MIDI IN der 0404 verbinden. Für einen externen Klangerzeuger MIDI OUT der 0404 mit dessen MIDI IN verbinden. MIDI überträgt Steuerdaten. Für einen hörbaren Synthesizer eine Instrumentenspur oder den Audioausgang des externen Geräts verwenden.

**MIDI aktiv** zeigt die USB-Verbindung zur Hardware an. **MIDI wartet** bedeutet, dass der Zugriff noch aussteht. In der Diagnose stehen Ein- und Ausgangszähler sowie Überläufe. Vor einem Gerätewechsel Noten beenden und SysEx-Übertragungen abschließen. Beim Wechsel zwischen MIDI- und Audioprozess oder nach Hotplug können Ereignisse verloren gehen.

## S/PDIF und Takt

Das optionale Profil **E-MU 0404 Digital** bietet analog A/B und Main L/R auf 1/2 sowie S/PDIF links/rechts auf 3/4. Andere Audiostreams schließen. Die DAW bestimmt Rate und Puffer. Die acht Pegel sind bei aktivem Digitalstream im Panel sichtbar.

Koaxial oder optisch wird am Gerät ausgewählt. **Digital Out** im Panel stellt das Datenformat S/PDIF oder AES Pro ein. Im Leerlauf die Taktquelle auswählen. Bei externem Takt zuerst ein passendes Signal anlegen und die DAW auf dieselbe Rate setzen. Der Start benötigt eine bestätigte Verriegelung. Keine Taktschleife erzeugen. [Gerätehandbuch](https://files.creative.com/manualdn/Manuals/TSD/11592/0x8166DF7E/0404-USB-EN.pdf#page=19)

<details>
<summary>Vorschau des experimentellen Digitalprofils</summary>

![Acht Pegel für analoge und digitale Ein- und Ausgänge im exklusiven Digitalprofil](docs/images/digital.png)

</details>

## Fehlersuche

| Symptom | Zuerst prüfen |
|---|---|
| ASIO fehlt | Anwendung nach der Installation neu starten. ASIO-Unterstützung des Hosts prüfen. Die Windows-Soundliste zeigt nur die optionalen Windows-Endpunkte. |
| Windows-Audio und MIDI im Setup ausgegraut | USB/IP-Abhängigkeit, Installationsordner und beide Dienste prüfen. Setup neu öffnen. |
| Kein Ton oder kein Aufnahmegerät | USB-Plan auf `Ready` prüfen. Im Panel **Auslesen** wählen. Windows-Brücke starten, Endpunkt und Standardrollen prüfen. |
| Rate lässt sich nicht ändern | Andere 0404-Streams beenden, gegebenenfalls Windows-Audio stoppen. Für andere Raten als 48 kHz Studio oder Digital auswählen. Externen Takt prüfen. |
| MIDI-Port fehlt in der DAW | MIDI separat starten. In der DAW Geräte neu suchen oder sie neu öffnen. Windows-Port und Panel-Status unabhängig prüfen. |
| Verzerrter Ton oder Aussetzer | Diagnosezähler vor einem Neustart ablesen. Rate, Takt, Puffer, Übersteuerung und den Signalweg prüfen. Einen direkten ASIO-Test ohne zusätzliche Mixer vergleichen. |
| Nach dem Wiederverbinden kein Stream | Gerät vollständig erkennen lassen. Audiogerät im Host neu öffnen. Falls nötig die betroffene Brücke stoppen und erneut starten. |
| Aufnahme verschoben | Treiberprofil, Rate, Puffer, Messwert und zusätzliche DAW-Korrektur vergleichen. Den Hörweg separat prüfen. |

Für Fehlerberichte bitte Windows-Version, Anwendung und Architektur, Profil, Rate, Puffergröße und reproduzierbare Schritte nennen. Den Bericht unter **Diagnose** vor dem Teilen auf persönliche Angaben prüfen. Keine vollständigen Registry-Exporte oder Speicherabbilder in öffentliche Issues stellen.

## Update und Entfernung

Laufende Audioanwendungen, Panel und beide Brücken beenden. Mit demselben Setup **Ändern / Reparieren** oder **Deinstallieren** wählen. Bei einem neueren Paket **Aktualisieren** verwenden. Alternativ lässt sich die Software über **Einstellungen → Apps → Installierte Apps** entfernen.

USB-Bindung, persönliche Einstellungen, eigene Autostartverknüpfungen und die separate USB/IP-Installation bleiben erhalten. Selbst angelegte Startverknüpfungen bei Bedarf entfernen. Zum Rückbau der vom Helfer protokollierten USB-Zuordnung das betreffende Gerät anschließen und im entpackten Paket ausführen.

```powershell
.\USB\Start-0404.ps1 -Mode Undo
```

Bei einer bereits vor der Installation vorhandenen WinUSB-Zuordnung ohne Einrichtungsprotokoll gibt es für den Helfer nichts zurückzusetzen.

## Teststand

Beta 3 ändert den Installer, seine Prüfungen und die Dokumentation. Der Audio- und MIDI-Code ist gegenüber Beta 2 unverändert. Die folgenden Geräteergebnisse stammen von der korrigierten Beta 2. Die [Testmatrix](TESTING.md) trennt diese Messungen von den Paketprüfungen für Beta 3.

| Bereich | Bisher geprüft | Noch offen |
|---|---|---|
| ASIO | Mix und Studio über die registrierten x86- und x64-DLLs bei 48 kHz / 1.024 Samples im Vollduplexbetrieb. Gleichzeitiger Betrieb mit Windows-Audio. | Weitere Hosts, längere Aufnahmen und alle Studio-Raten auf mehreren Systemen |
| Windows-Audio | Gemeinsamer und exklusiver WASAPI-Betrieb, gleichzeitiger ASIO-Zugriff | Beim ersten Start nach Installation zu wenige Frames. Sechs folgende Prüfungen bestanden. Kaltstart weiter untersuchen. |
| MIDI | WinMM-Eingang und -Ausgang gleichzeitig geöffnet. Ardour 9.12 erkennt über sein installiertes PortAudio-Backend den aktiven WinMME-Port. | Physischer DIN-Rundlauf, Timing, SysEx und Wiederanlauf unter Last |
| Digital | Beide COM-Architekturen, Kanalzahl und simulierte USB-Pakete | Koaxial und optisch, externer Takt, Kanaltrennung und Lock-Verlust |
| Installation | Korrigierte MSI auf einem bestehenden Windows-11-System mit vorhandener WinUSB-Zuordnung. Einstellungen und Kalibrierungen blieben erhalten. | Frische USB-Zuordnung, vollständige Wartungs- und Deinstallationsmatrix, Hotplug und Standby der Beta |

Vor einem wichtigen Take eine kurze Aufnahme mit dem geplanten Routing abhören.

## Build

Benötigt werden Windows 11 x64, PowerShell ab 7.2, Visual Studio 2022 oder dessen Build Tools mit MSVC v143 für x86 und x64, Windows SDK, .NET Framework 4.8, CMake ab 3.24, Python 3 und Go ab 1.22 für Windows amd64.

```powershell
.\NG-WinUSB\installer\Build.ps1
```

Der [Build](NG-WinUSB/installer/Build.ps1) verwendet die mitgelieferten AudioNG-Quellen und lädt keine weiteren Pakete herunter. Er führt CTest für beide Architekturen, Brückentests, Go-Prüfungen, UI-Vorschauen sowie die MSI- und Archivprüfung aus. `-Go` akzeptiert den Pfad zur Go-EXE. `-NativeOnly` lässt die Paketierung aus. Die Tests öffnen keinen physischen Audiostream.

- Fertige Paketdateien einschließlich `SHA256SUMS` liegen unter `NG-WinUSB/artifacts/release/<Version>/`. Für die Weitergabe den vollständigen Inhalt verwenden.
- Lokale Testergebnisse und gerenderte Vorschauen liegen unter `NG-WinUSB/build/release/`.
- [VERSION](VERSION) steuert Paket- und Dateiversion. Unterstützt werden `X.Y.Z` und `X.Y.Z-beta.N` mit N von 1 bis 98. Geänderte Veröffentlichungen benötigen eine neue Version und den zugehörigen Quellstand.

### Architektur und Quellcode

| Bereich | Aufgabe |
|---|---|
| [ASIO und WinUSB](NG-WinUSB/asio/) | COM-Treiber, gemeinsamer Audioprozess, USB-Streaming, Taktfeedback, MIDI und Wiederanlauf |
| [Control Panel](NG-WinUSB/mixer/) | Hardwaresteuerung, Aufnahmezuordnung, Pegel, Diagnose und Kalibrierung |
| [Windows-Brücken](NG-WinUSB/windows/emu-uac1/) | Virtuelle USB-Geräte über lokale USB/IP-Verbindungen. Audio nutzt `127.0.0.1:32404` und MIDI `127.0.0.1:32405`. |
| [USB-Helfer](NG-WinUSB/Start-0404.ps1) | Prüfung und gezielte Zuordnung von MI_00 zu WinUSB |
| [Installer](NG-WinUSB/installer/) | WPF-Oberfläche, MSI-Datenbank, Versionsprüfung und Pakettests |
| [AudioNG-Quellen](sources/AudioNG/) | Unveränderte Ausgangsdateien für den [Generator](NG-WinUSB/asio/prepare.py) |

## Herkunft und Lizenzen

Der ASIO-Kern und die USB-Taktberechnung stammen aus [Emu-USB-Audio-NG von bouncyball](https://github.com/bouncyball-git/Emu-USB-Audio-NG/tree/d9bb627c489cb971e03391e24f334b8738e7aa57). Der Windows-Port ersetzt den Zugriff auf dessen Kerneltreiber durch WinUSB im Benutzerprozess. Die optionalen USB/IP-Brücken verwenden Teile von [Virtual-Cables](https://github.com/tarekwasfy01/Virtual-Cables/tree/8a819c29971d30a73955178ac8a3aac00b1a5230).

Das Projekt steht unter [GPL-3.0-or-later](LICENSE). Die jeweiligen Bedingungen der Fremdkomponenten stehen in [NOTICE.txt](NOTICE.txt) und den [Lizenz- und Freigabehinweisen](LICENSING.md). ASIO ist eine eingetragene Marke der Steinberg Media Technologies GmbH. Dieses unabhängige Projekt ist kein offizielles Produkt von Creative, E-MU oder Steinberg.
