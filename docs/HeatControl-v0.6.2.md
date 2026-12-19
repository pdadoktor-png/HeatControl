# HeatControl v0.6.2 – LCD-Start und Speicherbedarf

Basis: v0.6.1 (4941b45), Branch feature/mixer-control.

## Fehlerbild und Korrektur

Nach dem Update ist der Controller per Ping erreichbar, das LCD zeigt aber
eine verstümmelte Darstellung und HTTP antwortet nicht. Ein möglicher Grund
ist Speichermangel im LVGL-Allocator beim bisherigen gleichzeitigen Anlegen
sämtlicher LCD-Seiten. Ohne serielle Startausgabe ist das nicht bestätigt.

- Nur der gemeinsame Kopf/Fuß und die aktuelle Inhaltsseite werden angelegt.
  Beim Seitenwechsel werden die Inhaltsobjekte außerhalb der LVGL-Ereignis-
  callbacks gelöscht, die Referenzen zurückgesetzt und die neue Seite erstellt.
- Jeder Temperaturfilter erhält einen für seine maximale Mittelungszeit
  dimensionierten Ringpuffer. Die fünf Filter benötigen zusammen 8160 statt
  24000 Bytes für Messwerte. Die Maximalzeiten bleiben 1800/900/120/120/120 s.
- HTTP-Start, Smartdisplay-Initialisierung, Seitenaufbau, freier Heap und
  Hauptschleifenstart werden seriell ausgegeben.
- GET /api/health liefert Version, Git-Commit, freien/minimalen Heap, freien
  PSRAM, LCD-Initialisierungsstatus und aktuelle Seitennummer.
- Die beiden Erweiterungsoptionen, die physische Sperre von P2/P3, das
  Datenformat und die bisherigen Regelungsparameter bleiben unverändert.

## Test

Im Repository-Verzeichnis:

    g++ -std=c++11 -Wall -Wextra -Werror tests/circuit_control_test.cpp -o /tmp/circuit-test && /tmp/circuit-test
    node tests/web_dashboard_test.js
    python3 tests/lcd_page_lifecycle_test.py

Host-Tests erfolgreich: alle Seitenwechsel (mit nachgebildeten LVGL-Objekten),
Referenzen, Erweiterungsschalter, Filter-Ringpuffer und Web-Dashboard.
Ein vollständiger ESP32-Build mit PlatformIO und der Test am realen LCD
stehen aus. Nur am getrennten Niedervolt-Prüfstand testen.

    git switch feature/mixer-control
    git pull --ff-only
    pio run -e esp32-4827S043R-ota

OTA nur bei erreichbarem OTA-Dienst. Andernfalls USB-Upload:

    pio run -e esp32-4827S043R -t upload
    pio device monitor -b 115200

Keine Flash-Löschung und kein uploadfs, damit Einstellungen und Statistik
erhalten bleiben. Nach dem Neustart /api/health und /api/status prüfen;
falls HTTP nicht antwortet, serielle Startausgabe und Resetursache erfassen.
