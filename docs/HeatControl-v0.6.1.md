# HeatControl v0.6.1 – optionale Hardwareerweiterungen

Basis: v0.6.0 (a8721bd), Branch feature/mixer-control.

## System → Hardwareerweiterungen (LCD und Web)

Beide Schalter sind bei der erstmaligen Installation von v0.6.1 **AUS**.
Die drei bisherigen Fühler am ADS1115 0x48 sind weiterhin wie bisher in Betrieb.
Eine Erweiterung wird erst durch ausdrückliche Aktivierung berücksichtigt.

| Zusatzsensoren | Mischer-Vorschau | Verhalten |
|---|---|---|
| AUS | AUS | Grundausstattung: 0x49 wird nicht abgefragt. |
| EIN | AUS | Vorlauf/Rücklauf am ADS1115 0x49 messen und aufzeichnen. |
| EIN | EIN | Zusätzlich Mischer-Vorschau im Menü verfügbar. |
| AUS | EIN | Unzulässig. |

Deaktivieren der Zusatzsensoren deaktiviert auch die Mischer-Vorschau.
Deaktivieren der Mischer-Vorschau lässt die Zusatzsensoren eingeschaltet.
Die beiden Flags werden als ein Bitfeld (NVS extFlags) gespeichert. Ein
fehlender oder unzulässiger gespeicherter Wert ergibt Grundausstattung.
Die Mischer-Vorschau bleibt nach Neustart im Modus AUS, auch wenn sie
im System aktiviert ist. Automatik/Manuell der Vorschau wird separat
auf der Mischer-Seite gewählt. P2/P3 sind weiter physisch gesperrt:
die Schalter sind keine Freigabe zur Motoransteuerung.

Wenn Zusatzsensoren ausgeschaltet sind, werden keine I²C-Abfragen an
0x49 ausgeführt, keine Zusatzsensorfehler erzeugt und die Livewerte
und Filter verworfen. LCD-Übersicht zeigt vier statt sechs Kacheln;
Web zeigt dieselben vier Werte. Sensorseite, Diagramm, Cursor und
Legende passen sich an. Chronik und CSV-Daten werden nicht gelöscht.
Bei erneutem Einschalten werden alte Vorlauf-/Rücklaufdaten wieder
sichtbar. Intervalle ohne Messung bleiben leer.

## Gemeinsame Schnittstelle

GET /api/extensions → {"sensors":false,"mixer":false}.
POST /api/extensions, Formularparameter sensors=0/1 und/oder mixer=0/1.
Ungültige Parameter: HTTP 400; Mischer ohne Zusatzsensoren: HTTP 409.
Nur nach erfolgreicher Speicherung werden Änderungen übernommen.
Status und Statistikstatus enthalten das Objekt extensions. Sensor-JSON
enthält circuitEnabled, bei deaktiviertem Zusatzkreis drei Kanäle.
LCD und Web verwenden dieselbe Konfiguration ohne Neustart.

## Prüfen

- g++ -std=c++11 -Wall -Wextra -Werror tests/circuit_control_test.cpp -o /tmp/circuit-test && /tmp/circuit-test
- node tests/web_dashboard_test.js
- pio run -e esp32-4827S043R-ota

Die Host-Tests prüfen die drei zulässigen Konfigurationen, das Zurücksetzen
des Mischers, abgesicherte NTC- und Vorschau-Logik, das Ein-/Ausblenden
der Temperaturen und der Diagrammkurven sowie die laufende Web-Statusaktualisierung.
Ein ESP32-Build und Prüfung am realen LCD/Niedervolt-Prüfstand sind noch erforderlich.
