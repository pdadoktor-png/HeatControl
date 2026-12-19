# HeatControl v0.6.0 – LCD/Web und Zusatzkreis (Entwicklungsstand)

Basis: feature/tank-oil-consumption-chart, e00b6a56. Kein Wechsel am Board,
an den OTA-Einstellungen, an NVS-Namen oder an der LittleFS-Partition.
Nur am getrennten Niedervolt-Prüfstand testen.

## Oberflächen

- LCD: Menue mit zwölf Funktionsseiten; Übersicht mit sechs Temperaturfeldern.
- LCD und Web: gleiche Sollwertberechnung (inklusive Niveau und Testkorrektur,
  Begrenzung 25–70 °C), dieselben Zustandsdaten und Parameter in NVS.
- LCD: Heizkurve (Steilheit, Niveau, Hysterese), Wochenprogramm, Urlaub,
  Pumpeneinstellungen, Vorschau-Mischer, Mittelung, Display-Einstellungen.
- LCD: Öltank, Statistik, Ereignisse und Optimierung als kompakte Statusseiten.
  Jahresdiagramm, CSV, Tankbuchungen, Ereignisfilter, umfangreiche
  Optimierungsanalyse, WLAN-Konfiguration bleiben im Webinterface.
- Bei fehlender Messung wird kein Ersatzwert angezeigt. Die Bedienseite
  unterscheidet Anforderung von echtem Relaiszustand.

## Zusatzkreis (elektrischer Entwurf, noch ungeprüft)

| Modul | Eingang/Ausgang | Zweck |
|---|---|---|
| ADS1115 0x48 | A0/A1/A2 | bisher Außen/Raum/Kessel, unverändert |
| ADS1115 0x49 | A0 | Vorlauf, 10 kΩ NTC bei 25 °C |
| ADS1115 0x49 | A1 | Rücklauf, 10 kΩ NTC bei 25 °C |
| PCF8574 0x20 | P0/P1 | bisher Brenner/Pumpe |
| PCF8574 0x20 | P2/P3 | für AUF/ZU reserviert; beide dauerhaft AUS |

Der zweite ADS1115 verwendet denselben I²C-Bus (17/18), ADDR an VDD,
3,3 V Versorgung, 10 kΩ Referenzwiderstand von 3,3 V zum Messeingang,
NTC vom Messeingang nach GND. B3950 ist eine Annahme; realen Sensor
und Widerstand vor Kalibrierung prüfen. 0x49 darf fehlen, ohne die alte
Regelung zu sperren. Mittelungszeiten 0–120 s, Standard je 20 s.
Keine gültigen Werte bei Kurzschluss/Leitungsunterbrechung.

### Mischer

Dreipunkt-Vorschau mit Sollwert aus Heizkurve, separat begrenzt; ein
Impuls AUF oder ZU, nie gleichzeitig, dann Wartezeit. Einstellbar:
Totband, Impulsdauer, Pause und Sollwertgrenze. Neustart: Vorschau AUS.
Bei fehlenden Sensoren, Pumpenanforderung oder Regelungsfreigabe wird
ein laufender Vorschauimpuls gestoppt. **PCF P2/P3 werden in jeder
Schreiboperation auf AUS erzwungen.** Es gibt keine Motorfreigabe oder
Positionsrückmeldung. Für den Anschluss des Aktors fehlen Bauart,
Spannung, Laufzeit, Endschalter, Stellrichtung, Hydraulik, externe
Verriegelung und unabhängige Abschaltung bei Fehler/Kommunikationsverlust.
Die Vorschau beeinflusst die bisherige Kesselregelung nicht.

## Statistik und OTA

Bestehende /history.csv mit neun Feldern lesbar; neue Zeilen erhalten
zwei Felder am Ende (INT16_MIN = fehlender Messwert). Die exportierte
CSV hat Vorlauf/Rücklauf als zusätzliche Spalten. Vorhandene
/annual-*.bin bleiben im alten Format und werden gelesen; neue
/annual2-*.bin erweitern das Stundenformat. Die API liest beide Formate,
die Web-Jahresansicht stellt alle fünf Temperaturen mit Zoom dar.
Altwerte für Vorlauf/Rücklauf bleiben leer. Es wird nicht formatiert.
Vor OTA trotzdem ein unabhängiges LittleFS-Backup erstellen; bei einem
Downgrade kennt die alte Firmware die neuen Spalten/Archivblöcke nicht.

## Prüfungen

Host-Test (C++11): g++ -std=c++11 -Wall -Wextra -Werror tests/circuit_control_test.cpp -o /tmp/circuit-test && /tmp/circuit-test
JavaScript-Syntax: Skript aus WebDashboardPage.h extrahieren, node --check.
ESP32-Firmware-Build und Hardware-Test erforderlich:
pio run -e esp32-4827S043R-ota
Kein OTA-Flash ohne erfolgreichen Build und Prüfung des getrennten Aufbaus.
