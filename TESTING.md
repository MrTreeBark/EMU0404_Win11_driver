# Prüfumfang der Beta

## Automatisch, ohne angeschlossenes Gerät

Der Build führt CTest für x64 und Win32 aus. Die Tests laden die lokalen ASIO-Bibliotheken ohne Registrierung und verwenden simulierte Streams. Geprüft werden unter anderem die sechs Studio-Raten, die vier Digital-Raten, Puffer mit 128 bis 1024 Samples, vertauschte Kanäle, 24-Bit-Grenzwerte, Stereo- und Vierkanalpakete, Pegeltrennung, Zeitbasis, Wiederanlauf und simulierte Geräteereignisse. Weitere Prüfungen betreffen die Windows-Brücke, die Geräteauswahl, die MSI-Datenbank, den Inhalt des eingebetteten Archivs und die gerenderten Ansichten. Dabei wird nichts installiert.

## Vor einer Freigabe auf einem eigenen Windows-Testsystem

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

Für die noch offene Geräteprüfung auf Windows 11 sind diese Schritte vorgesehen.

1. MIDI ohne Windows-Audio starten. Die Erkennung von genau einem MIDI-Ein- und Ausgang und die sichtbaren Namen in Windows und der DAW prüfen.
2. Nur für den Rundlauftest MIDI OUT mit MIDI IN über ein fünfpoliges DIN-Kabel verbinden. Alle MIDI-Thru- und Echo-Wege schließen. Zuerst einzelne Controller-Ereignisse senden und die Reihenfolge aller 16 Kanäle vergleichen. Danach Programmwechsel, Echtzeitereignisse und einen langen Testblock mit experimenteller SysEx-ID prüfen. Kein externes Instrument für diesen Test anschließen.
3. Mit laufender MIDI-Verbindung Studio, Mix, Digital und Windows-Audio starten und stoppen. Übergangslücken, wiederholte Ereignisse, MIDI-Verluste und Audioaussetzer messen. Während der Übergänge keine gehaltenen Noten verwenden.
4. Hotplug, getrenntes Beenden von Audio und MIDI sowie Freigabe des virtuellen Ports prüfen. Fehlende Ereignisse und physische Zeitabweichungen vor der Freigabe dokumentieren.
