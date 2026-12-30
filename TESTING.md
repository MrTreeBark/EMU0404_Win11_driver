# Prüfumfang der Beta

## Paketprüfung für 7.0.0-beta.3

Beta 3 korrigiert die MSI-Datenbank und aktualisiert die Dokumentation. Der Quellstand für Audio, USB-Transport und MIDI ist unverändert. Für eine reproduzierbare Prüfung den Build aus dem entpackten Quellarchiv in einem neuen Ordner ausführen.

1. CTest für x64 und Win32, beide Richtungen des MIDI-Prozesswechsels und die Go-Prüfungen ausführen. Die ASIO-Tests öffnen die lokal gebauten Bibliotheken ohne Systemregistrierung.
2. Der Build prüft die Spalte `Directory_Parent` über eine eigene Abfrage. Eine zweite Abfrage liest die für AppSearch erforderlichen Dateiattribute der leeren Tabelle `Signature`. Die Tabelle muss vorhanden sein und für die hier verwendete Registry-Suche leer bleiben. Das deckt die früheren Fehler 2728 und 2228 ab.
3. Das vollständige Windows-Archiv entpacken und alle Einträge aus `SHA256SUMS` prüfen. Die Setup-EXE mit `--self-test` und `--inspect` ausführen. Bei einer passenden, bereits installierten Beta 2 wird `Update` erwartet, auf einem freien System `Install`. Beide Optionen ändern keine Installation.
4. Unter Windows die Erkennung der Vorgängerversion und die Ermittlung der Zielpfade für alle vier Kombinationen von Digital und Windows-Audio prüfen. Die interne MSI-Version der Beta 3 ist `7.0.3`. Die Paketfamilie bleibt gleich, der Produktcode muss sich gegenüber Beta 2 ändern.

Eine erfolgreiche Paketprüfung bestätigt noch kein ausgeführtes Upgrade, keinen Rückbau und keine neue Messung am Interface.

## Ergebnisse mit 7.0.0-beta.2

Auf einem Windows-11-x64-System mit vorhandener WinUSB-Zuordnung und usbip-win2 wurde die korrigierte MSI mit allen drei Komponenten installiert. Alle elf Programmdateien entsprachen dem ursprünglichen Beta-2-Manifest. Die MSI-Datenbank und die Paketprüfung wurden nach dem ersten Build korrigiert. Diese Ergebnisse lassen sich nicht auf die ursprüngliche MSI im alten Quellstand übertragen.

| Prüfung | Beobachtung | Grenze der Aussage |
|---|---|---|
| Vorhandene Einstellungen | Panel-Export einschließlich aller 24 Kalibrierungen bytegleich. Die sechs Windows-Standardrollen blieben erhalten. | Ein einzelner bestehender Rechner. Windows kann beim ersten Verbinden andere Standardeinträge wählen. |
| ASIO Mix und Studio | Registrierte COM-Treiber für x86 und x64 mit 48 kHz, 1.024 Samples und digitaler Stille im Vollduplexbetrieb. Alle vier Prüfungen ohne gemeldete Verluste oder Überläufe. | Kurze Funktionstests. Keine neue Laufzeitmessung per Kabel. |
| WDM und WASAPI | Beim ersten Start nach Installation kam das erste Eingangspaket nach 672 ms. Im zweisekündigen Test kamen zu wenige Frames an. Vier weitere Shared-Tests, ein Exklusivtest und ein paralleler ASIO-Test bestanden. | Die Zeit bis zum ersten Paket beschreibt den Start und ist keine Abhörlatenz. Ursache für die Abweichung offen. |
| Parallelbetrieb | ASIO und Windows-Audio liefen gemeinsam. Währenddessen ließen sich MIDI-Ein- und -Ausgang gleichzeitig öffnen und schließen. | Keine MIDI-Nachrichten an externe Geräte gesendet. |
| MIDI-Erkennung | WinMM meldete je einen Ein- und Ausgang. Das installierte PortAudio-Backend von Ardour 9.12 meldete den WinMME-Port als verfügbar und aktiviert. | Separater Prüfprozess mit isolierter Konfiguration. Noch kein physischer DIN-Rundlauf. |
| ASIO Digital | Beide COM-Architekturen geöffnet und vier Ein- sowie vier Ausgänge erkannt. | Kein physischer Digitalstream. |

## Automatisch, ohne angeschlossenes Gerät

Der Build führt CTest für x64 und Win32 aus. Die Tests laden die lokalen ASIO-Bibliotheken ohne Registrierung und verwenden simulierte Streams. Geprüft werden unter anderem die sechs Studio-Raten, die vier Digital-Raten, Puffer mit 128 bis 1024 Samples, vertauschte Kanäle, 24-Bit-Grenzwerte, Stereo- und Vierkanalpakete, Pegeltrennung, Zeitbasis, Wiederanlauf und simulierte Geräteereignisse. Weitere Prüfungen betreffen die Windows-Brücke, die Geräteauswahl, die MSI-Datenbank, den Inhalt des eingebetteten Archivs und die gerenderten Ansichten. Dabei wird nichts installiert.

## Vor einer Freigabe auf einem eigenen Windows-Testsystem

- Das korrigierte Paket auf einem frischen Testsystem installieren. Vorhandene Registrierungskonflikte in beiden Registry-Ansichten müssen die Installation blockieren. AppSearch und die Ermittlung der Zielverzeichnisse müssen bei einem freien System durchlaufen.
- Die erste Audioöffnung nach Installation und Anmeldung getrennt von wiederholten Starts prüfen. Die Zeit bis zum ersten Paket, übertragene Frames je Richtung und gemeldete Lücken in gleich langen Zeitfenstern erfassen.
- Ersteinrichtung ohne angeschlossenes Gerät und ohne USB/IP. ASIO in beiden Architekturen öffnen. Abbruch der UAC und fremde ASIO-Einträge separat prüfen.
- Alle vier Kombinationen der beiden optionalen Komponenten durchspielen. Danach Komponenten ändern, eine fehlende Datei reparieren und die Deinstallation über Windows prüfen. Auch den Fall testen, dass USB/IP später entfernt wurde.
- Ein Testpaket mit höherer Versionsnummer bauen und installieren. Es darf nur eine verwaltete Installation bleiben. Das ältere Paket muss den Vorgang verweigern. USB-Bindung und Einstellungen müssen erhalten bleiben.
- MI_00 auf einer ungebundenen 0404 einrichten, prüfen und wieder lösen. Vorhandene Bindungen und andere Geräte müssen unverändert bleiben.
- Mehrclientbetrieb, WDM-Anschlüsse und Wechsel der Studio-Raten prüfen. Hotplug bei laufender Aufnahme testen. Standby nur auf einem geeigneten Testrechner prüfen.

## Digitaler Hardwaretest

1. Alle anderen Clients schließen. Direct Monitor ausschalten, Abhörlautstärke absenken und die Ausgänge in der DAW zunächst stummschalten. Keine Rückführung des Aufnahmebusses auf das sendende Kanalpaar einrichten.
2. Digital mit internem Takt bei 48 kHz starten. Die DAW muss vier Eingänge und vier Ausgänge sehen. Den Stream mit Stille auf USB-Verluste und Feedback prüfen.
3. Koaxialen S/PDIF-Ausgang mit koaxialem Eingang verbinden. Koaxial am Gerät auswählen. Leise, getrennte Impulse auf Ausgang 3 und 4 senden und die Zuordnung an Eingang 3 und 4 prüfen. Auf 1 und 2 darf kein digitales Testsignal erscheinen. Mit TOSLINK und optischer Eingangswahl wiederholen.
4. Bei 44,1, 88,2 und 96 kHz wiederholen. Paketgrenzen, Verriegelung, Impulsabstände und Pegel je Kanal vergleichen. Die physische Bestätigung ist besonders für die beiden Raten mit halben Millisekunden pro Intervall wichtig.
5. Für externen Takt eine unabhängige Quelle verwenden. Keine Taktschleife erzeugen. Korrekten Start bei passender Rate, Startverweigerung bei fehlendem Lock und Rückkehr zum internen Takt prüfen.

## MIDI

Die Offline-Tests ersetzen die physischen IF3-Aufrufe durch simulierte USB-Transfers. Beide Architekturen prüfen Übertragung, Abbruch, Überlauf, Generationenwechsel und Vorrang für Audio. Weitere Tests koppeln Win32 und x64 in beiden Richtungen. Eine eigene Test-DLL ohne Gerätezugriff überprüft die Grenze zwischen Go und C++. Ein reiner Speichertest simuliert USB/IP-Steuerung, gleichzeitige Bulk-Endpunkte, SysEx-Fragmente, Echtzeitereignisse, abgebrochene Leseoperationen und Sitzungsende.

Die weiteren Prüfungen auf Windows 11 betreffen den separaten MIDI-Start und die physische Übertragung.

1. MIDI ohne Windows-Audio starten. Die Erkennung von genau einem MIDI-Ein- und Ausgang und die sichtbaren Namen in Windows und der DAW prüfen.
2. Nur für den Rundlauftest MIDI OUT mit MIDI IN über ein fünfpoliges DIN-Kabel verbinden. Alle MIDI-Thru- und Echo-Wege schließen. Zuerst einzelne Controller-Ereignisse senden und die Reihenfolge aller 16 Kanäle vergleichen. Danach Programmwechsel, Echtzeitereignisse und einen langen Testblock mit experimenteller SysEx-ID prüfen. Kein externes Instrument für diesen Test anschließen.
3. Mit laufender MIDI-Verbindung Studio, Mix, Digital und Windows-Audio starten und stoppen. Übergangslücken, wiederholte Ereignisse, MIDI-Verluste und Audioaussetzer messen. Während der Übergänge keine gehaltenen Noten verwenden.
4. Hotplug, getrenntes Beenden von Audio und MIDI sowie Freigabe des virtuellen Ports prüfen. Fehlende Ereignisse und physische Zeitabweichungen vor der Freigabe dokumentieren.
