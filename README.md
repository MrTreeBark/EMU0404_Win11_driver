# 0404 NG für Windows 11

Unabhängige Community-Software für die **E-MU 0404 USB** an Windows 11 x64. Der USB-Transport verwendet Microsoft WinUSB. Die Software läuft ohne Testmodus, ohne eigene Stammzertifikate und ohne Creative-Treiber. Das Setup ist unsigniert.

Der ASIO-Kern und die USB-Taktberechnung basieren auf [Emu-USB-Audio-NG von bouncyball](https://github.com/bouncyball-git/Emu-USB-Audio-NG/tree/d9bb627c489cb971e03391e24f334b8738e7aa57). Diese Variante ersetzt den Zugriff auf dessen Kerneltreiber durch einen eigenen WinUSB-Transport im Benutzerprozess. Die optionale Windows-Brücke verwendet Teile von [Virtual-Cables](https://github.com/tarekwasfy01/Virtual-Cables/tree/8a819c29971d30a73955178ac8a3aac00b1a5230).

## Audiowege

| Auswahl in der Anwendung | Kanäle | Sampleraten in kHz |
|---|---|---|
| E-MU 0404 NG WinUSB | Vier Aufnahmequellen im Mix, zwei Ausgänge, mehrere Clients | 48 |
| E-MU 0404 Studio | Analog A und B, Main L und R. Mehrclientbetrieb bei 48 kHz, sonst exklusiv | 44,1 · 48 · 88,2 · 96 · 176,4 · 192 |
| E-MU 0404 Digital | Analog und S/PDIF mit je vier direkten Ein- und Ausgängen, exklusiv, experimentell | 44,1 · 48 · 88,2 · 96 |
| Windows-Audio | Stereoaufnahme A/B und Stereowiedergabe über die optionale WDM-/WASAPI-Brücke | 48 |
| E-MU 0404 MIDI | Ein MIDI-Eingang und ein MIDI-Ausgang, je 16 Kanäle, experimentell | unabhängig |

**Beta-Status.** Der Digitalpfad wurde mit simulierten Audiopaketen geprüft. Die Bestätigung an koaxialen und optischen Kabeln steht aus. Der MIDI-Transport ist mit einer USB-Simulation geprüft. Die Windows-Erkennung und der physische DIN-Rundlauf sind offen. Die erste Installation, Wartung und Entfernung des MSI-Pakets müssen noch auf einem separaten Testsystem erprobt werden. Vor Produktivaufnahmen auch hohe Studio-Raten auf Aussetzer prüfen.

## Installation und Wartung

1. Das Windows-ZIP vollständig entpacken. Audioanwendungen, Panel und eine laufende 0404-Brücke schließen. Das Interface darf während der Softwareinstallation getrennt bleiben.
2. Die enthaltene Setup-EXE öffnen. ASIO für 32 und 64 Bit sowie das Control Panel sind enthalten. Bei Bedarf die Option **Windows-Audio und MIDI** oder das experimentelle Digitalprofil auswählen. Erst die Aktion im Fenster fordert Administratorrechte an.
3. Die USB-Zuordnung separat prüfen. Das Panel lässt sich aus dem Startmenü aufrufen. Die DAW nach dem ersten Einrichten neu starten.
4. Zum Ändern der Komponenten oder Reparieren dasselbe Setup erneut starten. Für Updates das neue Paket öffnen. Die Auswahl der installierten Komponenten wird vorgeschlagen. Eine andere Installation mit denselben ASIO-Einträgen zuerst mit deren eigener Deinstallation entfernen.
5. Über **Einstellungen → Apps → Installierte Apps** oder das Setup der aktuellen Version deinstallieren. Die USB-Zuordnung, persönliche Einstellungen und separat installierte Abhängigkeiten bleiben erhalten.

## USB-Voraussetzung

Das Setup installiert ASIO und das Panel auch ohne angeschlossene Hardware. Für Audio muss das echte Interface unter MI_00 an Microsoft WinUSB gebunden sein. Die separate Bindung betrifft die 0404 mit VID 041E und PID 3F04. Sie verwendet den Windows-Inbox-Treiber. Keine Creative-Software installieren.

Im entpackten Windows-Paket mit PowerShell 7 x64 prüfen.

```powershell
.\USB\Start-0404.ps1 -Mode Plan
```

`Ready` erfordert keine Änderung. `Unbound` bedeutet Code 28 ohne vorhandenen Treiber. `MissingGuid` steht für WinUSB ohne Projekt-GUID. Für diese beiden Fälle liegt ein separater Einrichtungsweg mit `-Mode Apply` und UAC bei. Er kann die Audiofunktion neu starten. Vorher alle Audioanwendungen schließen. Der optionale USB-Schritt ist noch an einem frischen Rechner zu erproben. Bei Code 43, mehreren 0404 oder fremdem Treiber die Ursache vor dem Fortfahren klären. Der Helfer entfernt keine Fremdtreiber. `-Mode Undo` setzt nur die vom Helfer protokollierte Bindung zurück und benötigt dafür das angeschlossene Gerät. Er ist vom Rückbau der Anwendungen unabhängig.

## Windows-Audio

Die optionale Brücke benötigt [usbip-win2 für x64](https://github.com/vadimgrn/usbip-win2/releases/tag/v.0.9.8.1) mit UDE und Filter. Das externe Setup kann USB-Hubs neu starten. Vorher Arbeit speichern und USB-Laufwerke sicher trennen. 0404 NG installiert diesen Filter nicht. Die Vorprüfung erkennt die Programmdateien im Standardordner und die beiden Dienste. Sie garantiert keine Kompatibilität mit anderen Client-Versionen.

Im Startmenü unter **0404 NG Windows Audio** starten oder stoppen. Die Brücke arbeitet im Benutzerkonto über die lokale Adresse 127.0.0.1 auf Port 32404. Windows kann beim ersten Verbinden die Standardgeräte ändern. Das Paket legt keinen Autostart an.

## MIDI nutzen

1. Im Setup **Windows-Audio und MIDI** auswählen. Beide Funktionen verwenden den separat installierten USB/IP-Client. Die Startmenü-Einträge sind unabhängig. Für MIDI muss kein Windows-Audiostream laufen.
2. **0404 NG MIDI - Start** öffnen. Erst dann in der DAW die MIDI-Anschlüsse neu suchen. Der vorgesehene Portname lautet **E-MU 0404 MIDI**. Für eine Tastatur den MIDI-Ausgang des Instruments mit MIDI IN der 0404 verbinden. Für ein externes Instrument MIDI OUT der 0404 an dessen Eingang anschließen.
3. Das Control Panel zeigt den Status des USB-MIDI-Transports. Bei „MIDI wartet“ ist die Verbindung zur Hardware noch offen. Die Diagnose zählt USB-MIDI-Ereignisse und Pufferüberläufe. Ein aktiver USB-Transport allein bestätigt noch keine vollständige Windows-Erkennung.
4. Zum Beenden **0404 NG MIDI - Stop** verwenden. Der Port startet nicht automatisch. Das Beenden von Windows-Audio hat einen eigenen Menüeintrag.

Der MIDI-Dienst verwendet USB-MIDI 1.0 und überträgt Ereignisse auf Kabel 0. Die lokale USB/IP-Verbindung nutzt 127.0.0.1 auf Port 32405. Während eines Audiostreams verwendet MIDI die geöffnete WinUSB-Verbindung des Audioprozesses. Ohne Audiostream übernimmt die MIDI-Brücke die Schnittstelle. Beim Wechsel des USB-Besitzers, beim Abziehen und beim Wiederanlauf kann es eine Lücke geben. Laufende Noten oder SysEx-Übertragungen vorher beenden. Im Fehlerfall die Panic-Funktion der DAW oder des Instruments verwenden. Ausstehende Ereignisse werden beim Wechsel verworfen.

## Mit der DAW aufnehmen

Für mehrere Programme bei 48 kHz den Mix oder Studio verwenden. Für direkte Analogspuren Studio wählen. Das Control Panel speichert gemessene Laufzeiten pro Rate und Puffergröße im Benutzerkonto. Ohne Messung liefert ASIO eine Schätzung. Eine zweite Korrektur in der DAW kann die Aufnahme verschieben.

Für Digital alle anderen 0404-Streams beenden. Kanäle 1 und 2 sind analog, 3 und 4 sind S/PDIF links und rechts. Die DAW stellt Rate und Puffer ein. Der Aufnahmemix und die analoge Laufzeitkorrektur werden umgangen. Das Panel zeigt die acht Spitzenpegel während eines laufenden Digitalstreams an.

Koaxial oder optisch wird mit der S/PDIF-Taste am Gerät ausgewählt. Die Formatauswahl im Panel schaltet zwischen S/PDIF und AES Pro. Für einen externen Takt zuerst ein passendes Eingangssignal anlegen, die Rate angleichen und den Takt im Leerlauf auswählen. Bei externer Synchronisation verlangt der Streamstart eine bestätigte Verriegelung. Siehe [E-MU-Handbuch, Digitalanschlüsse und Synchronisation](https://files.creative.com/manualdn/Manuals/TSD/11592/0x8166DF7E/0404-USB-EN.pdf#page=19).

Die Lizenztexte stehen unter **Lizenzen** im Setup und im Paket. ASIO ist eine eingetragene Marke der Steinberg Media Technologies GmbH.

## Aus den Quellen bauen

Windows 11 x64, PowerShell 7.2 oder neuer, MSVC v143 und Windows SDK aus Visual Studio 2022, .NET Framework 4.8, CMake ab 3.24, Python 3 und Go ab 1.22 für Windows amd64 werden benötigt. Die verwendeten AudioNG-Dateien unter `sources/AudioNG` sind unverändert enthalten. Der Generator prüft sie vor dem Build. Der Build benötigt keine Downloads und öffnet keinen Audiostream.

```powershell
.\NG-WinUSB\installer\Build.ps1
```

Die Ausgabe liegt im Versionsordner unter `NG-WinUSB/artifacts/release`. Mit `-Go` lässt sich der Pfad zu Go angeben. `-NativeOnly` baut und testet die Komponenten ohne Setup. Der vollständige Build prüft zusätzlich die MSI-Tabellen, die eingebetteten Dateien, die Versionsauswahl und die Oberfläche. Die gerenderten Ansichten liegen unter `NG-WinUSB/build/release`.

Die Datei [VERSION](VERSION) steuert Paket- und Dateiversion. Unterstützt werden X.Y.Z und X.Y.Z-beta.N mit N von 1 bis 98. Die dritte MSI-Zahl ist Patch × 100 plus die Betanummer, für stabile Releases plus 99. Die Paketfamilie bleibt gleich, jede neue Version erhält eine eigene Produkt-ID. Eine veröffentlichte Version darf nicht für einen geänderten Build wiederverwendet werden.

Vor der Veröffentlichung die [Lizenz- und Freigabehinweise](LICENSING.md) und die [Testmatrix](TESTING.md) prüfen.
