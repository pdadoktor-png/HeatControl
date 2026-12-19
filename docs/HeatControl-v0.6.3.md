# HeatControl v0.6.3 – deutsche LCD-Zeichen

Basis: v0.6.2 (c1a6a46), Branch feature/mixer-control.

Die integrierte Montserrat-14-Schrift von LVGL 9.6 enthält ASCII, das
Gradzeichen und Symbole, aber keine deutschen Umlaute oder das Eszett.
Dadurch erschien z.B. „Keine Störung“ mit einem Ersatzsymbol.

Die bisherige Schrift bleibt unverändert. Eine kleine native LVGL-Fallback-
Schrift ergänzt ÄÖÜäöüßẞ, Halbgeviertstrich, Geviertstrich und Auslassungszeichen.
Die Bitmaps belegen 489 Bytes plus Deskriptoren. Sie wurden aus Montserrat
Regular in 14 px / 4 bpp erzeugt; Lizenz: OFL-Montserrat.txt. Das Skript
scripts/generate_lcd_german_font.py dokumentiert die Erzeugung. Pillow und
TTF sind für den Firmware-Build nicht erforderlich.

LCD-Labels, Buttons, Menüs und Touch-Kalibrierung nutzen die erweiterte
Schrift. Feste LCD-Texte wurden auf deutsche Schreibweise umgestellt.
Beim Start wird die Auflösung aller elf Zeichen mit der echten LVGL-API
geprüft; erwartete serielle Meldung: DISPLAY: Zeichensatz Deutsch OK.

Die Regelung, Relaisfreigabe, NVS-Einstellungen, Statistik und der
speichersparende Seitenwechsel bleiben unverändert.

Host-Tests:
    python3 tests/lcd_font_test.py
    python3 tests/lcd_page_lifecycle_test.py
    node tests/web_dashboard_test.js
    g++ -std=c++11 -Wall -Wextra -Werror tests/circuit_control_test.cpp -o /tmp/circuit-test && /tmp/circuit-test

Ein ESP32-Build und die Sichtprüfung auf dem realen LCD stehen aus.
