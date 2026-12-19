#pragma once

#include <Arduino.h>

// Statisches Web-Dashboard. Unveraendert aus main.cpp ausgelagert.
const char PAGE[] PROGMEM = R"HTML(<!doctype html><html lang="de"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>HeatControl</title><style>
body{font:16px system-ui;background:#111b26;color:#e7eef7;max-width:820px;margin:15px auto;padding:0 12px}section{background:#203247;border-radius:12px;padding:15px;margin:10px 0}input{font-size:16px;max-width:100%;box-sizing:border-box;padding:7px;background:#f8fbff;color:#111}input[type=checkbox]{width:auto}input[type=time]{width:120px}input[type=number]{width:90px}button{padding:10px;background:#e7a94c;border:0;border-radius:8px;font-size:15px;margin:3px;cursor:pointer}nav button{background:#35516b;color:white}nav button.sel{background:#e7a94c;color:#111}.tab{display:none}.tab.sel{display:block}.phase{display:flex;flex-wrap:wrap;align-items:center;gap:8px;padding:7px 0;border-bottom:1px solid #456}label{display:inline-block;margin:5px 8px 5px 0}small{color:#b6c4d3}.warn{color:#ffbe7a}a,a:visited{color:#8cddff;text-decoration:underline;text-underline-offset:3px}a:hover,a:focus{color:#ffffff;text-decoration-thickness:2px}
.sensor-table-wrap{overflow-x:auto;margin-top:12px}.sensor-table{width:100%;border-collapse:collapse;font-variant-numeric:tabular-nums;white-space:nowrap}.sensor-table th,.sensor-table td{padding:10px 12px;border-bottom:1px solid #496079;text-align:right}.sensor-table thead th{color:#c8d8e9;background:#17293b;font-size:14px}.sensor-table th:first-child,.sensor-table td:first-child{text-align:left}.sensor-table tbody tr:nth-child(even){background:#253b52}.sensor-summary{line-height:1.6}.temperature-cards{display:grid;grid-template-columns:repeat(auto-fit,minmax(130px,1fr));gap:8px;margin:12px 0}.temperature-card{background:#20394d;border-radius:8px;padding:12px}.temperature-card span{display:block;color:#b6c4d3;font-size:13px}.temperature-card strong{font-size:23px;font-variant-numeric:tabular-nums}[hidden]{display:none!important}.extension-toggle{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:10px 0;border-bottom:1px solid #496079}.extension-toggle input{width:24px;height:24px;flex-shrink:0}</style><h2>HeatControl by HK 2026 <small><span id="firmwareBuild">Version 0.6.1 | Build wird geladen ...</span></small></h2><p class="warn">Entwicklungsstand: Relaisausgänge nur für getrennten Niedervolt-Testaufbau freigegeben.</p>
<nav><button onclick="tab('overview')">Übersicht</button><button onclick="tab('curve')">Heizkurve</button><button id="mixerNav" hidden onclick="tab('mixer');loadMixerSettings()">Mischer</button><button onclick="tab('pump')">Pumpe</button><button onclick="tab('tank')">Öltank</button><button onclick="tab('stats')">Statistik</button><button onclick="tab('slope');loadSlopeTest()">Steilheit ermitteln</button><button onclick="tab('opt');loadOptimization()">Optimierung</button><button onclick="tab('events');loadEvents()">Ereignisse</button><button onclick="tab('sensors');loadSensorFilters()">Sensoren</button><button onclick="tab('schedule')">Schaltuhr</button><button onclick="tab('holiday')">Urlaub</button><button onclick="tab('display');loadDisplaySettings()">System</button></nav>

<section id="display" class="tab"><h3>Hardwareerweiterungen</h3>
<label class="extension-toggle"><span><strong>Vorlauf- und Rücklaufsensoren</strong><br><small>Zusätzlicher ADS1115 (0x49)</small></span><input id="extensionSensors" type="checkbox" disabled onchange="setExtension('sensors',this.checked)"></label>
<label class="extension-toggle"><span><strong>Mischer-Vorschau</strong><br><small>Reservierte Ausgänge P2/P3 bleiben physisch AUS</small></span><input id="extensionMixer" type="checkbox" disabled onchange="setExtension('mixer',this.checked)"></label>
<p id="extensionState" role="status">Hardwarekonfiguration wird geladen …</p>
<h3>LCD – Helligkeit und Abschaltung</h3>
<p><label>Helligkeit <input id="lcdBrightness" type="range" min="10" max="100" step="5" value="80" oninput="$('lcdBrightnessValue').textContent=this.value+' %'"></label> <strong id="lcdBrightnessValue">80 %</strong></p>
<p><label>Abschaltung nach <select id="lcdTimeout"><option value="0">Nie</option><option value="15">15 Sekunden</option><option value="30">30 Sekunden</option><option value="60">1 Minute</option><option value="120" selected>2 Minuten</option><option value="300">5 Minuten</option><option value="600">10 Minuten</option><option value="900">15 Minuten</option><option value="1800">30 Minuten</option><option value="3600">60 Minuten</option></select></label></p>
<button onclick="saveDisplaySettings()">LCD-Einstellungen speichern</button><p id="lcdSettingsStatus">Noch nicht geladen</p>
<p><small>Nach der eingestellten Zeit ohne Berührung wird nur die LCD-Hintergrundbeleuchtung ausgeschaltet. Die nächste Berührung weckt den Bildschirm, ohne eine Schaltfläche auszulösen. Regelung, WLAN und Aufzeichnung laufen weiter. Die Einstellungen bleiben nach einem Neustart erhalten.</small></p></section>
<section id="mixer" class="tab" hidden><h3>Mischer – Regelungsvorschau</h3>
<p class="warn">P2 (AUF) und P3 (ZU) am PCF8574 sind reserviert und bleiben in dieser Firmware physisch AUS. Die Vorschau verändert weder Kessel- noch Pumpenregelung. Eine Motorfreigabe erfordert geprüfte Hardware.</p>
<div id="mixerState">Lade Messwerte …</div>
<p><button onclick="mixerCommand('off')">Vorschau AUS</button><button onclick="mixerCommand('auto')">Automatik-Vorschau</button><button onclick="mixerCommand('manual')">Manuelle Vorschau</button></p>
<p><button onclick="mixerCommand('open')">AUF (Vorschau)</button><button onclick="mixerCommand('stop')">STOPP</button><button onclick="mixerCommand('close')">ZU (Vorschau)</button></p>
<label>Totband ±K <input id="mixDeadband" type="number" min=".5" max="5" step=".5"></label>
<label>Max. Vorlauf-Soll °C <input id="mixMaxTarget" type="number" min="25" max="70" step="1"></label>
<label>Impuls (ms) <input id="mixPulseMs" type="number" min="500" max="5000" step="500"></label>
<label>Pause (ms) <input id="mixPauseMs" type="number" min="5000" max="60000" step="1000"></label>
<button onclick="saveMixerSettings()">Einstellungen speichern</button>
<p><small>Die Solltemperatur ist vorläufig aus der Heizkurve abgeleitet und separat begrenzt. Vorschau nur bei gültigen Sensoren, aktiver Regelung und Pumpenanforderung.</small></p></section>
<section id="overview" class="tab sel"><h3>Aktueller Zustand</h3><div style="padding:12px;background:#15283b;border-radius:9px;margin:8px 0"><strong id="regulationStatus">Regelung: Status wird geladen ...</strong><p><button id="simButton" onclick="heatControlSimCommand()">Regelung starten / stoppen</button></p><small>Nur bei sicher getrennten Relaisausgaengen testen. Start kann bei Sensorfehlern oder fehlender Uhrzeit abgelehnt werden.</small></div><div id="temperatureCards" class="temperature-cards"></div><div id="state">Lade ...</div><div id="scheduleState" style="padding:8px 0">Schaltuhr: Lade ...</div><h4>Betriebsart und manuelle Steuerung</h4><div id="manualState">Lade ...</div><button onclick="setManualMode('manual')">Manuelle Steuerung</button><button onclick="setManualMode('auto')">Automatik</button><p><button onclick="setManualOutputs(1,1)">Brenner + Pumpe EIN</button><button onclick="setManualOutputs(0,1)">Nur Pumpe EIN</button><button onclick="setManualOutputs(0,0)">Beide AUS</button></p><p><small>Brennerfreigabe nur bei gültigem Außen- und Kesselsensor sowie Kesseltemperatur unter 75 °C. Keine Freigabe für einen realen Ölbrenner.</small></p><h4>Hardware-Diagnose</h4><div id="relayDiag">Lade ...</div></section><p id="feedback" role="status" style="padding:8px 12px;background:#35516b;border-radius:8px">Bereit</p>
<section id="events" class="tab"><h3>Ereignis- und Fehlerprotokoll</h3><p><small>Echte ADS1115-Messwerte und manuelle Tankbuchungen; Brenner- und Pumpenanforderungen sind Steuerbefehle, keine Rueckmeldung eines realen Brennerlaufs. Maximal 500 aktuelle Ereignisse im Web; CSV mit gespeichertem Verlauf.</small></p><label>Filter <select id="eventFilter" onchange="loadEvents()"><option value="">Alle</option><option>BRENNER</option><option>PUMPE</option><option>FREIGABE</option><option>SIMULATION</option><option>SYSTEM</option><option>DIAGNOSE</option><option>SENSORFEHLER</option><option>SENSOREN</option><option>KONFIGURATION</option><option>RAUMQUELLE</option><option>RELAIS</option><option>OELTANK</option><option>OELLIEFERUNG</option></select></label><button onclick="loadEvents()">Aktualisieren</button><a href="/api/events.csv" style="color:#82d8ff">CSV herunterladen</a> <button onclick="resetEvents()">CSV sichern und Ereignisse löschen</button><p id="eventInfo"></p><div id="eventRows" style="max-height:450px;overflow:auto"></div></section>
<section id="sensors" class="tab"><h3>Temperatursensoren (ADS1115)</h3><p>NTC-Sensoren: A0 Aussen 5 kOhm, A1 Raum 10 kOhm, A2 Kessel 5 kOhm an 0x48. <span id="circuitSensorDescription" hidden>Zusatz-ADS1115 0x49: A0 Vorlauf, A1 Rücklauf, je 10 kΩ NTC mit 10 kΩ Festwiderstand (Nennwerte bei 25 °C).</span> Die Mittelungszeit ist je NTC einstellbar; die Temperaturanzeige der Uebersicht wird alle 20 Sekunden erneuert. Im Sensor-Tab sind aktueller und gemittelter Wert direkt vergleichbar. Kennlinienannahme B=3950 K, noch nicht kalibriert.</p><label>Betriebsart <select id="inputMode"><option value="0">Temperatursimulation</option><option value="1">Reale Sensoren</option></select></label><button onclick="saveInputMode()">Betriebsart übernehmen</button><p><small>Reale Sensoren: ADS1115-Messwerte. Temperatursimulation: Temperaturen ueber den Tab Heizkurve einstellen; alle physischen Relaisausgaenge bleiben dabei AUS. Beim Wechsel wird die Regelung zunaechst gestoppt. Unabhaengige Sicherheitseinrichtungen bleiben erforderlich.</small></p><div class="sensor-summary"><h4>Raumtemperaturquelle</h4><label>Quelle <select id="roomSourceChoice"><option value="ntc">NTC</option><option value="wlan">WLAN-Thermometer</option></select></label><label>WLAN-IP <input id="roomSourceIp" placeholder="192.168.0.26"></label><button onclick="saveRoomSource()">Speichern</button><p id="roomSourceStatus"></p></div><div id="sensorState">Lade ...</div><div id="sensorFilterSettings" class="sensor-summary"><h4>Temperaturmittelung</h4><p>Gleitender Mittelwert, separat für jeden NTC. 0 Sekunden bedeutet ungefilterte Anzeige. Die Werte bleiben nach Neustart gespeichert.</p>
<p><label>Außentemperatur (Sekunden) <input type="number" id="filterOutside" min="0" max="1800" step="1" value="300"></label> 0–1800 s</p>
<p><label>Raumtemperatur (Sekunden) <input type="number" id="filterRoom" min="0" max="900" step="1" value="120"></label> 0–900 s</p>
<p><label>Kesseltemperatur (Sekunden) <input type="number" id="filterBoiler" min="0" max="120" step="1" value="20"></label> 0–120 s</p>
<div id="circuitFilterSettings" hidden><p><label>Vorlauf (Sekunden) <input type="number" id="filterFlow" min="0" max="120" step="1" value="20"></label> 0–120 s</p><p><label>Rücklauf (Sekunden) <input type="number" id="filterReturn" min="0" max="120" step="1" value="20"></label> 0–120 s</p></div><button onclick="saveSensorFilters()">Mittelung speichern</button><p><small>Die ungefilterte Kesseltemperatur bleibt für die 75-°C-Abschaltung maßgeblich. Unabhängige Sicherheitseinrichtungen bleiben erforderlich.</small></p></div></section>
<section id="curve" class="tab"><h3>Heizkurve</h3><p>Grafik der aktuell verwendeten HeatControl-Formel: Kessel-Soll = Raum-Soll + Steilheit × (Raum-Soll − Außen), zuzüglich Niveau und ggf. Testkorrektur, begrenzt auf 25–70 °C. Die gemessene Raumtemperatur beeinflusst den Kessel-Sollwert derzeit nicht; eine spätere WLAN-Raumtemperaturregelung ist vorgesehen.</p>
<svg id="curveSvg" viewBox="0 0 640 315" role="img" aria-label="Heizkurve: Außentemperatur gegen Kesselsolltemperatur" style="width:100%;height:auto;background:#142335;border-radius:10px"></svg><div id="curveLegend" style="padding:8px;color:#b6c4d3"></div><div id="curveCursorInfo" role="status" style="padding:9px 12px;margin:6px 0;background:#172d42;border-radius:8px">Maus oder Finger über die Heizkurve bewegen, um genaue Werte abzulesen.</div><span id="simulationTempFields"><label>Außen °C <input id="outside" type="number" step="0.5"></label><label>Raum °C <input id="room" type="number" step="0.5"></label><label>Kessel °C <input id="boiler" type="number" step="0.5"></label></span><label>Steilheit <input id="slope" type="number" min="0.2" max="3" step="0.1"></label><label>Niveau / Parallelverschiebung °C <input id="curveLevel" type="number" min="-15" max="15" step="0.5"></label><label>Hysterese °C <input id="hysteresis" type="number" min="2" max="15" step="0.5"></label><label>Mindestlaufzeit (s) <input id="minBurnerOn" type="number" min="0" max="600" step="1"></label><label>Mindestpause (s) <input id="minBurnerOff" type="number" min="0" max="600" step="1"></label><label><input id="automatic" type="checkbox"> Automatik</label><p><button onclick="saveCurve()">Werte übernehmen</button></p></section>
<section id="tank" class="tab"><h3>Öltankmanagement – Stahltank 4.200 Liter</h3>
<p><small>Leicht bauchiger Stahltank: Ohne Peiltabelle wird die Füllhöhe nicht in Liter umgerechnet. Der Anfangsbestand wird manuell erfasst; Lieferungen werden hinzugebucht. Bei aktiver Regelung wird der aus der Brenneranforderung und dem eingestellten Öldurchsatz geschätzte Verbrauch automatisch abgezogen. Dies ist keine tatsächliche Ölverbrauchsmessung. Der Bestand wird alle 5 Minuten gesichert.</small></p>
<div id="tankState">Lade Tankdaten ...</div><div style="height:18px;background:#0f1a26;border-radius:9px;overflow:hidden;margin:12px 0"><div id="tankBar" style="height:100%;background:#50b6ab;width:0%"></div></div>
<label>Aktueller Bestand (Liter) <input id="tankLiters" type="number" min="0" max="4200" step="1" placeholder="unbekannt"></label><button onclick="setTankLevel()">Bestand speichern</button>
<p><label>Neue Heizöllieferung (Liter) <input id="tankDelivery" type="number" min="1" max="4200" step="1"></label><button onclick="addTankDelivery()">Lieferung hinzubuchen</button></p>
<p><small>Lieferung nur buchen, wenn ein Anfangsbestand gespeichert wurde. Die Anzahl der Lieferungen und die letzte Menge werden gespeichert; Lieferungen und Bestandsaenderungen werden im Ereignisprotokoll erfasst.</small></p><h4>Tankinhalt im Zeitverlauf</h4><p><label>Zeitraum <select id="tankRange" onchange="loadTankHistory()"><option value="7">7 Tage</option><option value="30">30 Tage</option><option value="90">90 Tage</option><option value="365" selected>1 Jahr</option><option value="0">Gesamter Verlauf</option></select></label> <a href="/api/tank/history.csv">Tankverlauf als CSV herunterladen</a></p><div id="tankHistoryInfo">Noch keine Verlaufsmesswerte</div><svg id="tankHistorySvg" viewBox="0 0 700 300" style="width:100%;height:auto;background:#142335;border-radius:10px" aria-label="Tankinhalt in Litern"></svg><div id="tankHistoryCursor">Messpunkt auswählen</div>
<h4>Geschätzter Heizölverbrauch im Zeitverlauf</h4>
<p><label>Auflösung <select id="oilChartMode" onchange="loadOilChart()"><option value="hour">Stunden (l/h)</option><option value="day">Tage (Liter/Tag)</option></select></label> <button onclick="loadOilChart()">Aktualisieren</button></p>
<p><small>Aus aufgezeichneten Brenneranforderungs-Laufzeiten berechnet, keine Messung des realen Ölflusses. 5-Minuten-Historie bis 7 Tage, Stundenarchiv bis 365 Tage; fehlende Intervalle bleiben leer.</small></p>
<div id="oilChartInfo">Lade Verbrauchsdaten ...</div>
<p><label>Jahresansicht <select id="oilRange" onchange="loadOilChart()"><option value="0">5-Minuten- / bisherige Ansicht</option><option value="720">30 Tage</option><option value="2160">90 Tage</option><option value="8760">365 Tage</option></select></label> <button onclick="annualZoom('oil',0.5)">Zoom +</button> <button onclick="annualZoom('oil',2)">Zoom −</button> <button onclick="annualZoom('oil',0)">Zurücksetzen</button></p><p><label>Position <input id="oilPan" type="range" min="0" max="1000" value="1000" oninput="annualPan('oil')"></label></p><svg id="oilChartSvg" viewBox="0 0 700 290" style="width:100%;height:auto;background:#142335;border-radius:10px;touch-action:pan-y" aria-label="Geschätzter Heizölverbrauch"></svg>
<div id="oilChartCursor">Cursor: Messpunkt auswählen</div></section>
<section id="slope" class="tab"><h3>Steilheit ermitteln</h3>
<p>Gefuehrter Test: HeatControl darf nach ausdruecklichem Start die Kessel-Solltemperatur alle drei Stunden um hoechstens 1 °C veraendern. Die gesamte Abweichung ist auf ±6 °C begrenzt. Die gespeicherte Steilheit wird nicht geaendert.</p>
<p class="warn">Nur am Niedervolt-Pruefstand erprobt. Keine Freigabe zum Betrieb an einem realen Oelbrenner. Bei Sensorfehlern oder fehlender Freigabe stoppt der Versuch.</p>
<div id="slopeTestState">Lade ...</div>
<button onclick="slopeCommand('start')">Ermitteln starten</button>
<button onclick="slopeCommand('stop')">Ermitteln stoppen</button>
<button onclick="loadSlopeTest()">Aktualisieren</button>
<h4>Passive Auswertung des normalen Heizbetriebs</h4>
<div id="slopePassiveState">Lade Messwerte ...</div><p><a href="/api/slope-points.csv">Langzeit-Messpunkte als CSV herunterladen</a></p>
<p><small>Die passive Auswertung ist eine erste Orientierung aus aufgezeichneten Temperaturen. Die Kessel-Isttemperatur ist nicht die Vorlauftemperatur; eine belastbare Steilheit erfordert mehrere stabile Messphasen bei verschiedenen Aussentemperaturen.</small></p>
</section>
<section id="stats" class="tab"><h3>Betriebsstatistik – Regelungsanforderungen</h3>
<p class="warn">Bei aktiver Regelung werden Laufzeiten und Brennerstarts aus den Brenner- und Pumpenanforderungen berechnet, nicht aus Rückmeldungen angeschlossener Geräte. Der daraus geschätzte Ölverbrauch wird vom gespeicherten Tankbestand abgezogen, sofern ein Anfangsbestand erfasst ist. Betriebszähler werden alle 10 Minuten gesichert; die Statistik zeichnet alle 5 Minuten einen Messpunkt auf.</p>
<div id="statsSummary">Lade Statistik ...</div>
<label>Zeitraum <select id="statsHours" onchange="loadStats()"><option value="168" selected>7 Tage</option><option value="24">24 Stunden</option></select></label>
<div id="statsCursorReadout" style="padding:8px;margin:8px 0;background:#1b3044;border-radius:8px">Cursor: Außen – · Raum – · Kessel –</div>
<p><label>Jahresansicht <select id="tempRange" onchange="loadStats()"><option value="0">5-Minuten- / bisherige Ansicht</option><option value="720">30 Tage</option><option value="2160">90 Tage</option><option value="8760">365 Tage</option></select></label> <button onclick="annualZoom('temp',0.5)">Zoom +</button> <button onclick="annualZoom('temp',2)">Zoom −</button> <button onclick="annualZoom('temp',0)">Zurücksetzen</button></p><p><label>Position <input id="tempPan" type="range" min="0" max="1000" value="1000" oninput="annualPan('temp')"></label></p><svg id="statsSvg" viewBox="0 0 700 310" style="width:100%;height:auto;background:#142335;border-radius:10px" aria-label="Temperaturverlauf"></svg>
<div id="statsLegend" style="font-size:13px;color:#b6c4d3">Außen · Raum · Kessel</div>
<p><label>Angenommener Öldurchsatz (Liter/Stunde) <input id="oilRateInput" type="number" min="0.1" max="20" step="0.1"></label><button onclick="saveOilRate()">Öldurchsatz speichern</button></p>
<p><a href="/api/history.csv" style="color:#82d8ff">Messwerte als CSV herunterladen</a> <button onclick="resetStatistics()">Statistik zurücksetzen</button></p>
<p><small>Messintervall 5 Minuten (bis 7 Tage); Stundenarchiv bis 365 Tage. Mit LittleFS dauerhaft, andernfalls nur bis zum Neustart. Bei fehlender NTP-Uhr sind Zeitstempel 0 und nur die Laufzeit seit Neustart nutzbar.</small></p></section>
<section id="opt" class="tab"><h3>Optimierung – Empfehlungen zur Regelung</h3><p class="warn">Analyse der gemessenen Temperaturen und berechneten Schaltanforderungen. Empfehlungen sind Hinweise, keine bestaetigten Fehlerdiagnosen. Parameter werden nicht automatisch geaendert; kein gemessener Oelverbrauch.</p><div id="optSummary">Lade Analyse ...</div><p id="optAdvice"></p><label for="optHours">Zeitraum:</label> <select id="optHours" onchange="loadOptimization()"><option value="24">24 Stunden</option><option value="168">7 Tage</option></select> <button id="optRefresh" onclick="loadOptimization()">Analyse aktualisieren</button> <span id="optRefreshStatus" role="status" aria-live="polite">Noch nicht aktualisiert</span><p><small>Auswertung des gewaehlten Zeitraums. Nach Neustart oder Zuruecksetzen der Laufzeitzaehler werden Zaehlerbrueche erkannt; bei fehlender Uhrzeit ist die Auswertung eingeschraenkt. Start-/Laufzeitdifferenzen werden nur zwischen vorhandenen 5-Minuten-Messpunkten berechnet.</small></p></section>
<section id="pump" class="tab"><h3>Wilo Stratos ECO – Pumpensteuerung</h3><p class="warn">Die Pumpenanforderung ist ein Steuerbefehl. Die tatsächliche Relaisfreigabe steht in der Hardware-Diagnose.</p><label>Betriebsart <select id="pumpMode"><option value="0">Automatik</option><option value="1">Manuell EIN</option><option value="2">Manuell AUS</option></select></label><label>Nachlauf (Sekunden) <input id="pumpOverrun" type="number" min="0" max="1800" step="1"></label><label>Sommergrenze Außen (°C) <input id="summerCutoff" type="number" min="10" max="30" step="0.5"></label><label>Frostgrenze (°C) <input id="frostThreshold" type="number" min="-10" max="10" step="0.5"></label><button onclick="savePump()">Pumpeneinstellungen speichern</button><div id="pumpState">Lade ...</div><p><small>Bei gestoppter Regelung oder ungueltigen erforderlichen Sensoren wird die Pumpenanforderung abgeschaltet. Die Frostschutzanzeige ist keine sicherheitsgerichtete Frostschutzfunktion.</small></p></section>
<section id="schedule" class="tab"><h3>Wochen-Schaltuhr</h3><label><input id="scheduleEnabled" type="checkbox"> Wochenprogramm aktiv</label><p><small>Bis zu drei Komfortphasen pro Wochentag, jeweils mit eigener Solltemperatur. Außerhalb der Phasen gilt die Absenktemperatur.</small></p><label>Standard-Komfort °C (ohne Wochenprogramm) <input id="comfort" type="number" step="0.5" min="10" max="28"></label><label>Absenkung °C <input id="reduced" type="number" step="0.5" min="10" max="28"></label><p><label>Wochentag <select id="day" onchange="changeDay()"><option value="0">Montag</option><option value="1">Dienstag</option><option value="2">Mittwoch</option><option value="3">Donnerstag</option><option value="4">Freitag</option><option value="5">Samstag</option><option value="6">Sonntag</option></select></label></p><div id="phases"></div><p><button onclick="copyDay()">Diesen Tag auf alle kopieren</button><button onclick="saveSchedule()">Schaltuhr speichern</button></p><h4>Uhrzeit / WLAN</h4><p id="clockstate"></p><label>Heim-WLAN SSID <input id="ssid" placeholder="SSID"></label><label>Passwort <input id="password" type="password" placeholder="nur bei Änderung"></label><button onclick="saveWifi()">WLAN speichern</button><p><small>Uhrzeit über NTP, Zeitzone Deutschland inkl. Sommerzeit. Ohne gültige Uhrzeit sperrt ein aktives Zeitprogramm die Brenneranforderung.</small></p><h4>Offline-Testuhr</h4><label><input id="testClock" type="checkbox"> Testuhr verwenden</label><label>Tag <select id="testDay"><option value="0">Mo</option><option value="1">Di</option><option value="2">Mi</option><option value="3">Do</option><option value="4">Fr</option><option value="5">Sa</option><option value="6">So</option></select></label><label>Uhrzeit <input type="time" id="testTime" value="12:00"></label><button onclick="setTestClock()">Testuhr setzen</button></section>
<section id="holiday" class="tab"><h3>Urlaubsmodus</h3><label><input id="holidayEnabled" type="checkbox"> Urlaub aktivieren</label><p><label>Beginn <input type="datetime-local" id="holidayStart"></label><label>Rückkehr / Ende <input type="datetime-local" id="holidayEnd"></label></p><label>Urlaubstemperatur °C <input id="holidayTemp" type="number" min="10" max="20" step="0.5"></label><p><button onclick="saveHoliday()">Urlaub speichern</button><button onclick="cancelHoliday()">Urlaub beenden</button></p><p><small>Zum Rückkehrzeitpunkt wird automatisch wieder das Wochenprogramm verwendet. Der Zeitpunkt ist frei wählbar. Urlaub benötigt eine gültige NTP-Uhr; die Testuhr simuliert nur die Wochen-Schaltuhr.</small></p></section>
<script>
let init=false,program=null,loadedProgram=false,simRunning=false,simBusy=false;const $=id=>document.getElementById(id);
function feedback(msg){let x=document.getElementById('feedback');if(x)x.textContent=msg;}
function tab(id){if(id==='mixer'&&!extensionState.mixer)return;const enteringStats=id==='stats'&&!$('stats').classList.contains('sel');const enteringSchedule=id==='schedule'&&!$('schedule').classList.contains('sel');if(enteringSchedule&&program){if(currentDay>=0)collectPhases(currentDay);$('day').value=(new Date().getDay()+6)%7;renderPhases();}document.querySelectorAll('.tab').forEach(x=>x.classList.toggle('sel',x.id===id));document.querySelectorAll('nav button').forEach(x=>x.classList.toggle('sel',x.getAttribute('onclick').startsWith("tab('"+id+"')")));if(enteringStats)loadStats();if(id==='tank'&&!$('tank').dataset.historyLoaded){$('tank').dataset.historyLoaded='1';loadTankHistory();loadOilChart();}}
async function loadSensorFilters(){
 try{const j=await(await fetch('/api/sensor-filter')).json();
 $('filterOutside').value=j.outside;$('filterRoom').value=j.room;$('filterBoiler').value=j.boiler;$('filterFlow').value=j.flow;$('filterReturn').value=j.return;
 }catch(e){feedback('Mittelung konnte nicht geladen werden');}
}
async function saveSensorFilters(){
 const fields=[['filterOutside',1800],['filterRoom',900],['filterBoiler',120]];if(extensionState.sensors)fields.push(['filterFlow',120],['filterReturn',120]);
 for(const [id,max] of fields){const v=Number($(id).value);if(!Number.isInteger(v)||v<0||v>max){feedback('Ungültige Mittelungszeit');return;}}
 const values={outside:$('filterOutside').value,room:$('filterRoom').value,boiler:$('filterBoiler').value};if(extensionState.sensors){values.flow=$('filterFlow').value;values.return=$('filterReturn').value;}if(await post('/api/sensor-filter',values)){feedback('Sensor-Mittelung gespeichert');}
}
let curveCursorOutside=null;
let curveLatestStatus=null;
function updateCurveCursor(){
 const j=curveLatestStatus,svg=$('curveSvg'),info=$('curveCursorInfo');
 if(!j||!svg||!info)return;
 const marker=svg.querySelector('#curveCursorMarker');
 if(curveCursorOutside===null){if(marker)marker.setAttribute('visibility','hidden');return;}
 const a=curveCursorOutside,roomTarget=Number(j.targetRoom),slope=Number(j.slope),level=Number(j.curveLevel)||0;
 const set=Math.max(25,Math.min(70,roomTarget+slope*(roomTarget-a)+level+(Number(j.curveTestOffset)||0)));
 const W=640,H=315,L=58,R=20,T=20,B=46;
 const x=L+(a+20)/40*(W-L-R),y=T+(75-set)/50*(H-T-B);
 if(marker){marker.setAttribute('transform','translate('+x.toFixed(2)+' '+y.toFixed(2)+')');marker.setAttribute('visibility','visible');}
 const fmt=v=>v==null||!Number.isFinite(Number(v))?'—':Number(v).toFixed(1)+' °C';
 info.textContent='Cursor: Außen '+fmt(a)+' | Kessel-Soll '+fmt(set)+' | Raum-Ist '+fmt(j.room)+' | Kessel-Ist '+fmt(j.boiler)+' | Raum-Soll '+fmt(j.targetRoom);
}
function moveCurveCursor(event){
 const svg=$('curveSvg'),rect=svg.getBoundingClientRect();
 if(!rect.width)return;
 const W=640,L=58,R=20;
 const px=(event.clientX-rect.left)/rect.width*W;
 curveCursorOutside=Math.max(-20,Math.min(20,-20+(px-L)/(W-L-R)*40));
 updateCurveCursor();
}
function drawHeatingCurve(j){
 const svg=$('curveSvg');if(!svg)return;
 curveLatestStatus=j;
 const W=640,H=315,L=58,R=20,T=20,B=46;
 const x=t=>L+(t+20)/40*(W-L-R),y=t=>T+(75-t)/50*(H-T-B);
 const sp=a=>Math.max(25,Math.min(70,Number(j.targetRoom)+Number(j.slope)*(Number(j.targetRoom)-a)+(Number(j.curveLevel)||0)+(Number(j.curveTestOffset)||0)));
 let h='';for(let t=25;t<=75;t+=10)h+=`<line x1="${L}" y1="${y(t)}" x2="${W-R}" y2="${y(t)}" stroke="#3a4e61"/><text x="${L-8}" y="${y(t)+4}" text-anchor="end" fill="#c5d3e0" font-size="13">${t}°</text>`;
 for(let t=-20;t<=20;t+=10)h+=`<line x1="${x(t)}" y1="${T}" x2="${x(t)}" y2="${H-B}" stroke="#3a4e61"/><text x="${x(t)}" y="${H-B+20}" text-anchor="middle" fill="#c5d3e0" font-size="13">${t}°</text>`;
 const path=Array.from({length:81},(_,i)=>{let a=-20+i*.5;return(i?'L':'M')+x(a).toFixed(1)+' '+y(sp(a)).toFixed(1)}).join(' ');
 let a=Math.max(-20,Math.min(20,Number(j.outside))),b=sp(Number(j.outside));
 h+=`<path d="${path}" fill="none" stroke="#5bd1fa" stroke-width="3"/>${j.outside==null?"":`<circle cx="${x(a)}" cy="${y(b)}" r="6" fill="#ffb454" stroke="#fff" stroke-width="2"/>`}<g id="curveCursorMarker" visibility="hidden" pointer-events="none"><line x1="0" y1="${T-250}" x2="0" y2="250" stroke="#fff" stroke-width="1" stroke-dasharray="4 4" opacity=".65"/><circle r="7" fill="#fff" stroke="#173b54" stroke-width="2"/></g><text x="${W/2}" y="${H-5}" fill="#c5d3e0" text-anchor="middle" font-size="14">Außentemperatur (°C)</text><text x="8" y="14" fill="#c5d3e0" font-size="12">Kesselsoll (°C)</text>`;
 svg.innerHTML=h;
 svg.style.touchAction='none';
 svg.onpointermove=moveCurveCursor;
 svg.onpointerdown=moveCurveCursor;
 $('curveLegend').textContent=`Aktuell: Außen ${j.outside} °C, Raum ${j.room} °C, Soll ${j.setpoint} °C | Steilheit ${j.slope} | Niveau ${j.curveLevel||0} °C`;
 updateCurveCursor();
}
async function loadOptimization(){
 const btn=$('optRefresh'), status=$('optRefreshStatus');
 if(btn){btn.disabled=true;btn.textContent='Analysiere ...';}
 if(status)status.textContent='Daten werden ausgewertet ...';
 try{const r=await fetch('/api/optimization?hours='+$('optHours').value,{cache:'no-store'});if(!r.ok)throw Error('HTTP '+r.status);const j=await r.json();
 $('optSummary').textContent=`Zeitraum: ${j.period} | Messpunkte: ${j.samples} | Fenster: ${(j.windowSeconds/3600).toFixed(2)} h | Brenneranforderungen (Starts): ${j.burnerStarts} | Starts/h: ${j.startsPerHour.toFixed(2)} | Brenneranteil: ${j.burnerDutyPercent.toFixed(1)} % | Brenner: ${(j.burnerSeconds/3600).toFixed(2)} h | Pumpe: ${(j.pumpSeconds/3600).toFixed(2)} h | Öl (geschätzt aus Anforderung): ${j.estimatedOilLiters.toFixed(2)} L | Mittel Außen/Raum/Kessel: ${j.averageOutside}/${j.averageRoom}/${j.averageBoiler} °C`;
 $('optAdvice').textContent=j.advice;
 if(status)status.textContent='Aktualisiert: '+new Date().toLocaleTimeString('de-DE')+(j.sufficientData?' · Auswertung abgeschlossen':' · Noch zu wenig Messdaten');
 }catch(e){$('optSummary').textContent='Analysefehler: '+e.message;if(status)status.textContent='Aktualisierung fehlgeschlagen';}
 finally{if(btn){btn.disabled=false;btn.textContent='Analyse aktualisieren';}}
}
async function slopeCommand(cmd){
 if(cmd==='start'&&!confirm('Ermittlung starten? HeatControl darf die Kessel-Solltemperatur bis ±6 °C selbst veraendern.'))return;
 try{
  const r=await fetch('/api/slope-test',{method:'POST',body:new URLSearchParams({cmd})});
  if(!r.ok)throw Error(await r.text());
  await loadSlopeTest();
 }catch(e){feedback('Steilheit: '+e.message)}
}
async function loadSlopeTest(){
 try{
  const j=await(await fetch('/api/slope-test',{cache:'no-store'})).json();
  $('slopeTestState').textContent=(j.active?'Ermittlung AKTIV':'Ermittlung AUS')+
    ' | Korrektur '+j.offset+' °C | Schritte '+j.steps+
    ' | Dauer '+j.elapsedMinutes+' min | Steilheit gespeichert '+j.savedSlope+
    ' | Status: '+j.reason+
    ' | Vorlaeufige Test-Steigung '+(j.suggestedSlope==null?'nicht berechenbar':j.suggestedSlope);
  const a=await(await fetch('/api/slope-points/analysis',{cache:'no-store'})).json();
  if(a.error)throw Error(a.error);
  const historyInfo=' | Historie: '+(a.historySamples||0)+' Messwerte (5-Minuten-Aufzeichnung)';
  const errorInfo=a.averageRoomError==null?'':' | mittlere Untertemperatur '+Number(a.averageRoomError).toFixed(2)+' °C (Soll minus Ist)';
  if(!a.valid){
   $('slopePassiveState').textContent='Langzeitauswertung: '+a.observations+' Beobachtungen, '+a.count+
    ' stabile Punkte, '+a.ranges+' Außentemperaturbereiche, '+a.days+
    ' Kalendertage.'+historyInfo+errorInfo+
    ' Für eine belastbare Tendenz mindestens 12 Beobachtungen, 3 Temperaturbereiche und 3 Tage erforderlich.';
  }else{
   $('slopePassiveState').textContent='Langzeitauswertung: '+a.tendency+
    ' | '+a.observations+' Beobachtungen, '+a.count+' stabile Punkte.'+
    historyInfo+errorInfo+
    ' Noch keine verlässliche numerische Steilheitsempfehlung; keine automatische Übernahme.';
  }
 }catch(e){$('slopeTestState').textContent='Auswertung fehlgeschlagen: '+e.message}
}
const allTempSeries=[['a','#56c8ff'],['r','#69df94'],['b','#ffb454'],['v','#fc7294'],['rl','#c49bff']];
let tempSeries=allTempSeries.slice(0,3);
let tempKeys=tempSeries.map(p=>p[0]);
const tempNames=["Außen","Raum","Kessel","Vorlauf","Rücklauf"];
const validTemp=v=>v!=null&&Number.isFinite(Number(v));
const formatTemp=v=>validTemp(v)?Number(v).toFixed(1)+" °C":"—";
let statsCursorData=[],statsY=v=>20+(70-v)/90*250;
let statsShortLoaded=false;
function showStatsCursor(event){
 const data=statsCursorData,svg=$('statsSvg');
 if(!data.length)return;
 const rect=svg.getBoundingClientRect();
 if(!rect.width)return;
 const x=(event.clientX-rect.left)*700/rect.width;
 const i=Math.max(0,Math.min(data.length-1,Math.round((x-45)/639*Math.max(1,data.length-1))));
 const p=data[i],cx=45+i/Math.max(1,data.length-1)*639;
 const fmt=v=>validTemp(v)?Number(v).toFixed(1)+' °C':'–';
 const when=p.t?new Date(p.t*1000).toLocaleString('de-DE'):'Laufzeit '+Math.round(p.u/60)+' min';
 $('statsCursorReadout').textContent=when+' | '+tempKeys.map((key,i)=>tempNames[i]+' '+fmt(p[key])).join(' | ');
 const y=statsY;
 let h='<line x1="'+cx+'" x2="'+cx+'" y1="20" y2="270" stroke="white" stroke-dasharray="4 3"/>';
 for(const [key,color] of tempSeries){
  if(validTemp(p[key]))h+='<circle cx="'+cx+'" cy="'+y(p[key])+'" r="5" fill="'+color+'" stroke="white"/>';
 }
 const layer=$('statsCursorLayer');if(layer)layer.innerHTML=h;
}
function clearStatsCursor(){const layer=$('statsCursorLayer');if(layer)layer.innerHTML='';}
function formatDuration(totalSeconds){
 const n=Math.max(0,Math.floor(Number(totalSeconds)||0));
 const days=Math.floor(n/86400),hours=Math.floor(n%86400/3600);
 const minutes=Math.floor(n%3600/60),seconds=n%60;
 return days+' Tage '+String(hours).padStart(2,'0')+' Stunden '+
   String(minutes).padStart(2,'0')+' Minuten '+String(seconds).padStart(2,'0')+' Sekunden';
}

const annualViews={};
async function annualLoad(id,rate){
 const hours=Number($(id+'Range').value);
 const response=await fetch('/api/history/annual?hours='+hours,{cache:'no-store'});
 if(!response.ok)throw Error('HTTP '+response.status);
 const rows=(await response.json()).sort((a,b)=>a.t-b.t);
 const old=annualViews[id];
 annualViews[id]={rows,rate,hours,factor:old&&old.hours===hours?old.factor:1};
 if(!old||old.hours!==hours)$(id+'Pan').value=1000;
 annualDraw(id);
}
function annualZoom(id,factor){
 const v=annualViews[id];if(!v||!Number($(id+'Range').value))return;
 v.factor=factor?Math.max(1/v.hours,Math.min(1,v.factor*factor)):1;
 if(!factor)$(id+'Pan').value=1000;
 annualDraw(id);
}
function annualPan(id){if(annualViews[id]&&Number($(id+'Range').value))annualDraw(id);}
function annualDraw(id){
 const v=annualViews[id],oil=id==='oil',svg=$(oil?'oilChartSvg':'statsSvg');
 const info=$(oil?'oilChartInfo':'statsLegend'),cursor=$(oil?'oilChartCursor':'statsCursorReadout');
 const W=700,H=oil?290:310,L=55,R=52,T=22,B=42;
 const end=Math.floor(Date.now()/3600000)*3600,span=v.hours*3600,window=span*v.factor;
 const start=end-span+(span-window)*Number($(id+'Pan').value)/1000,stop=start+window;
 const daily=window>60*86400||(oil&&$('oilChartMode').value==='day');
 const dailyLow=new Map();
 const dayKey=t=>{const d=new Date(t*1000);d.setHours(0,0,0,0);return d.getTime()/1000;};
 for(const p of v.rows){if(p.alo!=null){const k=dayKey(p.t);dailyLow.set(k,Math.min(dailyLow.get(k)??Infinity,p.alo));}}
 const bins=new Map();
 for(const p of v.rows){
  if(p.t<start||p.t>stop)continue;
  const k=daily?dayKey(p.t):p.t;
  let b=bins.get(k);if(!b){b={t:k,burn:0,covered:0};bins.set(k,b);}
  b.burn+=p.burn;b.covered+=p.covered;
  for(const key of tempKeys){
   if(p[key]==null)continue;
   b[key+'sum']=(b[key+'sum']||0)+p[key];b[key+'n']=(b[key+'n']||0)+1;
   b[key]=b[key+'sum']/b[key+'n'];
   b[key+'lo']=Math.min(b[key+'lo']??Infinity,p[key+'lo']);
   b[key+'hi']=Math.max(b[key+'hi']??-Infinity,p[key+'hi']);
  }
  b.low=dailyLow.get(dayKey(p.t));
 }
 const data=[...bins.values()];
 const x=t=>L+(t-start)/Math.max(1,window)*(W-L-R);
 const temps=data.flatMap(p=>oil?[p.low]:tempKeys.flatMap(k=>[p[k+'lo'],p[k+'hi']])).filter(Number.isFinite);
 const lo=temps.length?Math.floor(Math.min(...temps)/5)*5-5:0,hi=temps.length?Math.ceil(Math.max(...temps)/5)*5+5:10;
 const maxOil=Math.max(.2,...data.map(p=>p.burn*v.rate/3600));
 const y=t=>H-B-(t-lo)/(hi-lo)*(H-T-B),yo=t=>H-B-t/maxOil*(H-T-B);
 let h='';
 for(let i=0;i<=4;i++){const t=lo+(hi-lo)*i/4,py=y(t);h+=`<line x1="${L}" x2="${W-R}" y1="${py}" y2="${py}" stroke="#3a4e61"/><text x="${oil?W-R+5:L-5}" y="${py+4}" text-anchor="${oil?'start':'end'}" fill="#70c6ff" font-size="11">${t.toFixed(1)}°</text>`;if(oil)h+=`<text x="${L-5}" y="${py+4}" text-anchor="end" fill="#50b6ab" font-size="11">${(maxOil*i/4).toFixed(1)} L</text>`;}
 for(let i=0;i<=4;i++){const t=start+window*i/4;h+=`<text x="${x(t)}" y="${H-10}" text-anchor="middle" fill="#c5d3e0" font-size="11">${new Date(t*1000).toLocaleString('de-DE',window<172800?{day:'2-digit',month:'2-digit',hour:'2-digit'}:{day:'2-digit',month:'2-digit'})}</text>`;}
 if(oil){
  const bw=Math.max(1,Math.min(40,(W-L-R)*(daily?86400:3600)/window*.7));
  for(const p of data){if(!p.covered)continue;const py=yo(p.burn*v.rate/3600);h+=`<rect x="${x(p.t)-bw/2}" y="${py}" width="${bw}" height="${H-B-py}" fill="#50b6ab"/>`;}
 }
 for(const [key,color] of oil?[['low','#70c6ff']]:tempSeries){
  let path='',prev=null;
  for(const p of data){
   if(!Number.isFinite(p[key])){prev=null;continue;}
   const px=x(p.t);
   if(!oil)h+=`<line x1="${px}" x2="${px}" y1="${y(p[key+'lo'])}" y2="${y(p[key+'hi'])}" stroke="${color}" opacity=".35"/>`;
   path+=(prev!==null&&p.t-prev<=(daily?90000:3600)?'L':'M')+px+' '+y(p[key])+' ';prev=p.t;
   if(data.length===1)h+=`<circle cx="${px}" cy="${y(p[key])}" r="3" fill="${color}"/>`;
  }
  h+=`<path d="${path}" fill="none" stroke="${color}" stroke-width="1.8"/>`;
 }
 svg.innerHTML=h+'<g id="'+id+'AnnualCursor" pointer-events="none"></g>';
 info.textContent=(daily?'Tageswerte':'Stundenwerte')+' | '+data.length+' Zeitabschnitte | '+(oil?'Öl (geschätzt) / Tagestiefsttemperatur':tempNames.slice(0,tempKeys.length).join(' / ')+': Mittelwert und Min–Max')+' | nur abgeschlossene Stunden';
 cursor.textContent=data.length?'Cursor über die Grafik bewegen':'Noch keine Daten in diesem Zeitraum';
 svg.onpointerleave=null;
 svg.onpointermove=e=>{
  if(!data.length)return;
  const rect=svg.getBoundingClientRect(),px=(e.clientX-rect.left)*W/rect.width;
  let p=data[0];for(const q of data)if(Math.abs(x(q.t)-px)<Math.abs(x(p.t)-px))p=q;
  const fmt=n=>Number.isFinite(n)?n.toFixed(1)+' °C':'–';
  cursor.textContent=new Date(p.t*1000).toLocaleString('de-DE')+' | '+(oil?(p.covered?(p.burn*v.rate/3600).toFixed(2)+' L':'Öl –')+' | Tiefst '+fmt(p.low):tempKeys.map((k,i)=>tempNames[i]+' '+fmt(p[k])+' ('+fmt(p[k+'lo'])+' bis '+fmt(p[k+'hi'])+')').join(' | '));
  $(id+'AnnualCursor').innerHTML=`<line x1="${x(p.t)}" x2="${x(p.t)}" y1="${T}" y2="${H-B}" stroke="white" stroke-dasharray="4 3"/>`;
 };
 svg.onwheel=e=>{e.preventDefault();annualZoom(id,e.deltaY<0?.75:1.333333);};
}

let statsLoading=false;
async function loadStats(){
 if(statsLoading)return;
 statsLoading=true;
 try{
  const j=await(await fetch('/api/history/status',{cache:'no-store'})).json();
  if(j.extensions&&!extensionBusy)syncExtensions(j.extensions);
  $('statsSummary').textContent=`Speicher: ${j.storage} | Punkte: ${j.samples} | Brennerstarts (Anforderung): ${j.burnerStarts} | Brenneranforderungszeit: ${formatDuration(j.burnerSeconds)} | Pumpenlaufzeit: ${(j.pumpSeconds/3600).toFixed(2)} h | Öl rechnerisch: ${j.estimatedLiters.toFixed(2)} L | Schreibfehler: ${j.writeErrors}`;
  if(document.activeElement!==$('oilRateInput'))$('oilRateInput').value=j.oilRate;
  if(Number($('tempRange').value)){await annualLoad('temp',j.oilRate);return;}
  $('statsSvg').onwheel=null;
  const data=await(await fetch('/api/history?hours='+$('statsHours').value,{cache:'no-store'})).json();
  drawShortStats(data);
 }catch(e){$('statsSummary').textContent='Statistik nicht verfügbar: '+e.message;}
 finally{statsLoading=false;}
}
function drawShortStats(data){
  statsCursorData=data;statsShortLoaded=true;
  const svg=$('statsSvg'), W=700,H=310,L=45,R=16,T=20,B=40;
  const temps=data.flatMap(p=>tempKeys.map(k=>p[k])).filter(validTemp).map(Number);
  const low=Math.min(-20,Math.floor(Math.min(...temps)/10)*10),high=Math.max(70,Math.ceil(Math.max(...temps)/10)*10);
  const x=i=>L+(i/Math.max(1,data.length-1))*(W-L-R), y=t=>T+(high-t)/(high-low)*(H-T-B);statsY=y;
  let out='';for(let t=low;t<=high;t+=10)out+=`<line x1="${L}" y1="${y(t)}" x2="${W-R}" y2="${y(t)}" stroke="#3a4e61"/><text x="${L-7}" y="${y(t)+4}" text-anchor="end" fill="#c5d3e0" font-size="12">${t}°</text>`;
  for(const [key,color] of tempSeries){
   let path='',previous=false;
   for(let i=0;i<data.length;i++){const p=data[i];if(!validTemp(p[key])){previous=false;continue;}path+=(previous?'L':'M')+x(i).toFixed(1)+' '+y(p[key]).toFixed(1)+' ';previous=true;}
   if(path)out+=`<path d="${path}" fill="none" stroke="${color}" stroke-width="2"/>`;
  }
  if(data.length>1){const n=data.length;for(let i=0;i<5;i++){const ix=Math.round(i*(n-1)/4),p=data[ix];const stamp=p.t?new Date(p.t*1000).toLocaleString('de-DE',{day:'2-digit',month:'2-digit',hour:'2-digit',minute:'2-digit'}):'+'+Math.round(p.u/60)+'m';out+=`<text x="${x(ix)}" y="${H-10}" text-anchor="middle" fill="#c5d3e0" font-size="11">${stamp}</text>`;}}
  svg.innerHTML=out+'<g id="statsCursorLayer" pointer-events="none"></g>';
  svg.onpointermove=showStatsCursor;
  svg.onpointerleave=clearStatsCursor;
  $('statsLegend').textContent=`Außen (blau) · Raum (grün) · Kessel (orange)${extensionState.sensors?' · Vorlauf (rosa) · Rücklauf (violett)':''} | ${data.length} Messpunkte`;
  $('statsCursorReadout').textContent='Cursor: '+tempNames.slice(0,tempKeys.length).join(' · ');
}
async function saveOilRate(){if(await post('/api/oilrate',{rate:$('oilRateInput').value}))await loadStats()}

async function resetEvents(){
 if(!confirm('Vor dem Löschen wird die vollständige Ereignis-CSV heruntergeladen. Danach musst du ausdrücklich bestätigen, dass du die Datei gesichert hast. Fortfahren?'))return;
 try{
  const r=await fetch('/api/events.csv',{cache:'no-store'});
  if(!r.ok)throw Error('CSV-Export fehlgeschlagen (HTTP '+r.status+')');
  const blob=await r.blob();
  if(!blob.size)throw Error('CSV-Datei ist leer');
  const url=URL.createObjectURL(blob),a=document.createElement('a');
  a.href=url;a.download='heatcontrol-events-'+new Date().toISOString().replace(/[:.]/g,'-')+'.csv';
  document.body.appendChild(a);a.click();a.remove();
  setTimeout(()=>URL.revokeObjectURL(url),60000);
  feedback('CSV-Download angestoßen. Bitte Datei kontrollieren, bevor du löschst.');
  if(!confirm('WICHTIG: Ist die CSV-Datei tatsächlich auf deinem Gerät gespeichert und überprüft? Nur OK löscht jetzt alle Ereignisse dauerhaft. Abbrechen behält sie.'))return;
  const del=await fetch('/api/events/reset',{method:'POST'});
  if(!del.ok)throw Error(await del.text());
  feedback('CSV-Sicherung bestätigt; Ereignisprotokoll gelöscht');await loadEvents();
 }catch(e){feedback('Löschen abgebrochen: '+e.message)}
}
async function resetStatistics(){
 if(!confirm('Statistik und Betriebszaehler dauerhaft zuruecksetzen? Ereignisse und Tankbestand bleiben erhalten.'))return;
 try{const r=await fetch('/api/history/reset',{method:'POST'});if(!r.ok)throw Error(await r.text());feedback('Statistik zurueckgesetzt');await loadStats();await loadOptimization();}
 catch(e){feedback('Zuruecksetzen fehlgeschlagen: '+e.message)}
}
async function loadEvents(){try{const j=await(await fetch('/api/events',{cache:'no-store'})).json();const filter=$('eventFilter').value;const rows=j.events.filter(e=>!filter||e.type===filter).reverse();$('eventInfo').textContent=rows.length+' Ereignisse | Speicher: '+j.storage+' | Schreibfehler: '+j.writeErrors;$('eventRows').replaceChildren();for(const e of rows){const div=document.createElement('div');div.style.cssText='padding:7px;border-bottom:1px solid #456';const stamp=e.t?new Date(e.t*1000).toLocaleString('de-DE'):'Uptime '+e.uptime+' s';div.textContent=stamp+' | '+e.type+' | '+e.detail;$('eventRows').appendChild(div)}}catch(e){$('eventInfo').textContent='Fehler: '+e.message}}


// Tank-Verbrauch: Differenzen der kumulierten Brenneranforderungssekunden.
// Kein Auffuellen fehlender Intervalle und kein Zusammenzaehlen ueber Neustarts.
let oilChartBusy=false;
async function loadOilChart(){
 if(oilChartBusy)return;
 oilChartBusy=true;
 try{
  const [hr,sr]=await Promise.all([fetch('/api/history?hours=168',{cache:'no-store'}),fetch('/api/history/status',{cache:'no-store'})]);
  if(!hr.ok||!sr.ok)throw Error('HTTP '+(hr.ok?sr.status:hr.status));
  const history=await hr.json(),status=await sr.json();
  const rate=Number(status.oilRate),mode=$('oilChartMode').value;
  if(Number($('oilRange').value)){await annualLoad('oil',rate);return;}
  $('oilChartSvg').onwheel=null;
  const bins=new Map();
  let prev=null,skipped=0;
  const ordered=history.filter(p=>p.t>1700000000&&Number.isFinite(Number(p.burnerSec))).sort((a,b)=>a.t-b.t);
  for(const p of ordered){
   if(prev){
    const dt=p.t-prev.t,ds=Number(p.burnerSec)-Number(prev.burnerSec);
    if(dt>0&&dt<=900&&ds>=0&&ds<=dt+2){
     // Zeitintervall einem Stunden- bzw. Tagesfenster zuordnen.
     const d=new Date(p.t*1000);
     if(mode==='hour')d.setMinutes(0,0,0);
     else d.setHours(0,0,0,0);
     const key=d.getTime(),v=bins.get(key)||{t:key,liters:0,seconds:0};
     v.liters+=ds*rate/3600;v.seconds+=dt;bins.set(key,v);
    }else skipped++;
   }
   prev=p;
  }
  const dailyLow=new Map();
  for(const p of history){
   const temp=Number(p.a);
   if(!(p.t>1700000000)||p.a==null||!Number.isFinite(temp)||temp< -40||temp>60)continue;
   const d=new Date(p.t*1000);d.setHours(0,0,0,0);
   const day=d.getTime(),old=dailyLow.get(day);
   if(old===undefined||temp<old)dailyLow.set(day,temp);
  }
  const data=[...bins.values()].sort((a,b)=>a.t-b.t);
  const lowFor=t=>{const d=new Date(t);d.setHours(0,0,0,0);return dailyLow.get(d.getTime());};
  const svg=$('oilChartSvg'),W=700,H=290,L=62,R=18,T=18,B=55;
  if(!data.length){svg.innerHTML='';$('oilChartInfo').textContent='Keine gültigen Zeitstempel oder Brennerlaufzeiten vorhanden.';$('oilChartCursor').textContent='Keine Messpunkte';return;}
  const period=mode==='hour'?3600000:86400000;
  const minT=data[0].t,maxT=data[data.length-1].t;
  const values=data.map(p=>mode==='hour'?p.liters/(p.seconds/3600):p.liters);
  const ymax=Math.max(.1,Math.ceil(Math.max(...values)*5)/5);
  const x=t=>L+(t-minT+period/2)/Math.max(period,maxT-minT+period)*(W-L-R);
  const y=v=>H-B-v/ymax*(H-T-B);
  const lows=data.map(p=>lowFor(p.t)).filter(v=>v!==undefined);
  const tmin=lows.length?Math.floor(Math.min(...lows)-1):0;
  const tmax=lows.length?Math.ceil(Math.max(...lows)+1):1;
  const yTemp=v=>H-B-(v-tmin)/Math.max(1,tmax-tmin)*(H-T-B);
  let html='';
  for(let i=0;i<=4;i++){const v=ymax*i/4;html+=`<line x1="${L}" y1="${y(v)}" x2="${W-R}" y2="${y(v)}" stroke="#3a4e61"/><text x="${L-8}" y="${y(v)+4}" text-anchor="end" fill="#c5d3e0" font-size="12">${v.toFixed(1)}</text>`;}
  const width=Math.max(3,Math.min(40,(W-L-R)*period/Math.max(period,maxT-minT+period)*.75));
  data.forEach((p,i)=>{const v=values[i],px=x(p.t);html+=`<rect x="${px-width/2}" y="${y(v)}" width="${width}" height="${Math.max(0,H-B-y(v))}" rx="2" fill="#50b6ab"/>`;});
  if(lows.length){
   for(let i=0;i<=4;i++){const v=tmin+(tmax-tmin)*i/4;html+=`<text x="${W-R+3}" y="${yTemp(v)+4}" text-anchor="start" fill="#70c6ff" font-size="11">${v.toFixed(1)}°</text>`;}
   let path='',active=false;
   data.forEach(p=>{const v=lowFor(p.t);if(v===undefined){active=false;return;}path+=(active?'L':'M')+x(p.t).toFixed(1)+' '+yTemp(v).toFixed(1)+' ';active=true;});
   html+=`<path d="${path}" fill="none" stroke="#70c6ff" stroke-width="2.5" stroke-linejoin="round"/>`;
  }
  for(let i=0;i<=4;i++){const t=minT+(maxT-minT)*i/4;html+=`<text x="${x(t)}" y="${H-18}" text-anchor="middle" fill="#c5d3e0" font-size="11">${new Date(t).toLocaleDateString('de-DE',{day:'2-digit',month:'2-digit'})}</text>`;}
  svg.innerHTML=html;
  const total=data.reduce((sum,p)=>sum+p.liters,0);
  $('oilChartInfo').textContent='Grüne Balken: Ölverbrauch · Blaue Linie: Tagestiefsttemperatur (°C, rechte Achse) | '+data.length+' Zeitabschnitte | '+total.toFixed(2)+' L geschätzt | Öldurchsatz '+rate.toFixed(2)+' l/h | '+skipped+' ausgelassene Unterbrechungen';
  const show=i=>{
   const p=data[i],v=values[i],px=x(p.t),py=y(v),stamp=new Date(p.t).toLocaleString('de-DE');
   const low=lowFor(p.t);$('oilChartCursor').textContent=stamp+' | Tagestiefsttemperatur '+(low===undefined?'keine Daten':low.toFixed(1)+' °C')+' | '+v.toFixed(2)+(mode==='hour'?' l/h (mittlere Rate im erfassten Zeitraum)':' Liter/Tag (erfasster Anteil)')+' | '+p.liters.toFixed(2)+' L';
   const prior=svg.querySelector('#oilChartMarker');if(prior)prior.remove();
   svg.insertAdjacentHTML('beforeend',`<g id="oilChartMarker" pointer-events="none"><line x1="${px}" y1="${T}" x2="${px}" y2="${H-B}" stroke="#ffb454" stroke-dasharray="4 4"/><circle cx="${px}" cy="${py}" r="5" fill="#ffb454" stroke="#fff"/></g>`);
  };
  show(data.length-1);
  svg.onpointermove=e=>{const rect=svg.getBoundingClientRect(),px=(e.clientX-rect.left)*W/rect.width;let best=0;for(let i=1;i<data.length;i++)if(Math.abs(x(data[i].t)-px)<Math.abs(x(data[best].t)-px))best=i;show(best);};
 }catch(e){$('oilChartInfo').textContent='Verbrauchsgrafik nicht verfügbar: '+e.message;}
 finally{oilChartBusy=false;}
}

let tankHistoryBusy=false;
async function loadTankHistory(){
 if(tankHistoryBusy)return;
 tankHistoryBusy=true;
 try{
  const r=await fetch('/api/tank/history',{cache:'no-store'});
  if(!r.ok)throw Error('HTTP '+r.status);
  const all=await r.json();
  const days=Number($('tankRange').value);
  const cutoff=days?Date.now()/1000-days*86400:0;
  const data=all.filter(p=>p.t>=cutoff).sort((a,b)=>a.t-b.t);
  const svg=$('tankHistorySvg'),W=700,H=300,L=55,R=18,T=18,B=42;
  const x=(t)=>data.length===1?(L+W-R)/2:L+(t-minT)/Math.max(1,maxT-minT)*(W-L-R);
  const y=(v)=>T+(4200-v)/4200*(H-T-B);
  const minT=data.length?data[0].t:0,maxT=data.length?data[data.length-1].t:1;
  let html='';
  for(let v=0;v<=4200;v+=700)html+=`<line x1="${L}" y1="${y(v)}" x2="${W-R}" y2="${y(v)}" stroke="#3a4e61"/><text x="${L-8}" y="${y(v)+4}" text-anchor="end" fill="#c5d3e0" font-size="12">${v}</text>`;
  if(data.length){
   const pts=data.map(p=>x(p.t).toFixed(1)+','+y(p.liters).toFixed(1)).join(' ');
   html+=`<polyline points="${pts}" fill="none" stroke="#50b6ab" stroke-width="3"/>`;
   for(const p of data)html+=`<circle cx="${x(p.t)}" cy="${y(p.liters)}" r="${data.length===1?6:3}" fill="${p.event==='daily'?'#50b6ab':'#ffb454'}"/>`;
   for(let k=0;k<=4;k++){const t=minT+(maxT-minT)*k/4;html+=`<text x="${x(t)}" y="${H-10}" text-anchor="middle" fill="#c5d3e0" font-size="11">${new Date(t*1000).toLocaleDateString('de-DE',{day:'2-digit',month:'2-digit',year:'2-digit'})}</text>`;}
  }
  svg.innerHTML=html;
  $('tankHistoryInfo').textContent=data.length+' Messpunkte im gewählten Zeitraum (gespeicherte Bestände, keine rückwirkende Berechnung)';
  const readout=$('tankHistoryCursor');
  const showPoint=p=>{
   const stamp=new Date(p.t*1000).toLocaleString('de-DE');
   readout.textContent=stamp+' | '+p.liters.toFixed(1)+' L | '+({daily:'Tageswert',set:'Bestand gesetzt',delivery:'Lieferung'}[p.event]||p.event);
   const px=x(p.t),py=y(p.liters);
   const label=p.liters.toFixed(1)+' L  ·  '+stamp;
   const boxX=Math.max(L,Math.min(W-R-235,px-112));
   const boxY=Math.max(5,py-55);
   const safe=label.replace(/&/g,'&amp;').replace(/</g,'&lt;');
   const previous=svg.querySelector('#tankHover');
   if(previous)previous.remove();
   svg.insertAdjacentHTML('beforeend',`<g id="tankHover" pointer-events="none"><line x1="${px}" y1="${T}" x2="${px}" y2="${H-B}" stroke="#dce9f4" stroke-dasharray="4 4" opacity=".65"/><circle cx="${px}" cy="${py}" r="6" fill="#ffb454" stroke="#fff" stroke-width="2"/><rect x="${boxX}" y="${boxY}" width="235" height="29" rx="5" fill="#eef5fa"/><text x="${boxX+9}" y="${boxY+19}" fill="#172536" font-size="12">${safe}</text></g>`);
  };
  if(data.length)showPoint(data[data.length-1]);
  else readout.textContent='Noch keine gespeicherten Messpunkte für diesen Zeitraum';
  svg.onpointermove=e=>{
   if(!data.length)return;
   const rect=svg.getBoundingClientRect();
   const px=(e.clientX-rect.left)*W/rect.width;
   let best=data[0];
   for(const p of data)if(Math.abs(x(p.t)-px)<Math.abs(x(best.t)-px))best=p;
   showPoint(best);
  };
  svg.onpointerleave=()=>{if(data.length)showPoint(data[data.length-1]);};
 }catch(e){$('tankHistoryInfo').textContent='Tankverlauf nicht verfügbar: '+e.message;}
 finally{tankHistoryBusy=false;}
}

async function loadDisplaySettings(){
 try{
  const r=await fetch('/api/display',{cache:'no-store'});if(!r.ok)throw Error('HTTP '+r.status);
  const j=await r.json();
  $('lcdBrightness').value=j.brightness;
  $('lcdBrightnessValue').textContent=j.brightness+' %';
  $('lcdTimeout').value=String(j.timeout);
  $('lcdSettingsStatus').textContent=j.sleeping?'LCD derzeit ausgeschaltet':'LCD eingeschaltet';
 }catch(e){$('lcdSettingsStatus').textContent='LCD-Einstellungen nicht verfügbar: '+e.message;}
}
async function saveDisplaySettings(){
 try{
  const body=new URLSearchParams({brightness:$('lcdBrightness').value,timeout:$('lcdTimeout').value});
  const r=await fetch('/api/display',{method:'POST',body});
  if(!r.ok)throw Error(await r.text());
  $('lcdSettingsStatus').textContent='Gespeichert – LCD eingeschaltet, Abschaltzeit neu gestartet';
 }catch(e){$('lcdSettingsStatus').textContent='Speichern fehlgeschlagen: '+e.message;}
}
async function loadTank(){try{const j=await(await fetch('/api/tank',{cache:'no-store'})).json();$('tankState').textContent=j.levelKnown?`${j.liters.toFixed(0)} / ${j.capacity.toFixed(0)} Liter (${j.percent.toFixed(1)} %) | letzte Lieferung: ${j.lastDelivery.toFixed(0)} L | Buchungen: ${j.deliveryCount}`:'Tankbestand noch nicht erfasst';$('tankBar').style.width=(j.levelKnown?j.percent:0)+'%';}catch(e){$('tankState').textContent='Tankdaten nicht verfügbar: '+e.message}}
async function setTankLevel(){if(await post('/api/tank',{action:'set',liters:$('tankLiters').value})){await loadTank();await loadTankHistory()}}
async function addTankDelivery(){if(!confirm('Heizöllieferung zum gespeicherten Bestand addieren?'))return;if(await post('/api/tank',{action:'delivery',liters:$('tankDelivery').value})){ $('tankDelivery').value='';await loadTank();await loadTankHistory()}}
let statusLoading=false;
async function load(){if(statusLoading)return;statusLoading=true;try{let j=await(await fetch('/api/status',{cache:'no-store'})).json();simRunning=!!j.simulationRunning;$('firmwareBuild').textContent='Version '+(j.version||'0.6.1')+' | Build '+(j.build||'?')+' | Git '+(j.git||'?');$('regulationStatus').textContent='Regelung: '+(simRunning?'AKTIV':'GESPERRT');$('simButton').textContent=simRunning?'Regelung STOPPEN':'Regelung STARTEN';$('simButton').disabled=false;if(!extensionBusy)syncExtensions(j.extensions);const shown=displayedTemperatures(j);renderTemperatures(shown,j);renderMixer(j);$('simulationTempFields').style.display=j.inputMode===0?'inline':'none';const phaseText=!j.scheduleEnabled?'Schaltuhr AUS':!j.clockValid?'Schaltuhr EIN – Uhrzeit ungültig':j.holidayActive?'Schaltuhr EIN – Urlaubsbetrieb':j.activePhase>=0?'Schaltuhr EIN – Phase '+(j.activePhase+1)+' AKTIV (Komfort)':'Schaltuhr EIN – keine Phase aktiv (Absenkung)';$('scheduleState').textContent=phaseText+' | Bezugstemperatur: '+j.targetRoom+' °C';$('manualState').textContent=j.manualMode?'Manuelle Steuerung':j.automatic?'Automatik':'Automatik ausgeschaltet';$('state').innerHTML=`Kessel EIN-Schwelle: ${(Number(j.setpoint)-Number(j.hysteresis)/2).toFixed(1)} °C<br>Kessel AUS-Schwelle: ${(Number(j.setpoint)+Number(j.hysteresis)/2).toFixed(1)} °C<br>Heizkurven-Bezugstemperatur: ${j.targetRoom} °C (einstellbar unter Schaltuhr: Komfort / Absenkung / Urlaub)<br>Brenneranforderung: <b>${j.burnerDemand?'EIN':'AUS'}</b><br>Heizkreispumpenanforderung: <b>${j.pumpDemand?'EIN':'AUS'}</b> – ${j.pumpReason}${j.pumpReason==='Pumpennachlauf'?' ('+j.pumpOverrunRemaining+' s)':''}<br>Mindestlaufzeit: ${j.minBurnerOn} s / Mindestpause: ${j.minBurnerOff} s<br>Schaltsperre verbleibend: ${j.burnerLockRemaining} s<br>Sensorbetrieb: ${j.inputMode===1?'Reale Sensoren':'Software'}<br>Regelung: ${j.simulationRunning?'AKTIV':'GESPERRT'}<br>Brennerhinweis: <b>${j.burnerBlockReason}</b><br>Uhrzeit: ${j.clockText||'--:--'}<br>Urlaub: ${j.holidayActive?'AKTIV':'inaktiv'}<br>Brenneranforderungen (Starts): ${j.burnerStarts}<br>Brenneranforderungszeit: ${formatDuration(j.burnerSeconds)}<br>Ölverbrauch (geschätzt): ${j.oilEstimate} l bei ${j.oilRate} l/h<br>Regelungsdauer: ${formatDuration(j.simulationSeconds)}`; if(document.activeElement!==$('inputMode'))$('inputMode').value=j.inputMode;syncSharedConfig(j);init=true;$('pumpState').innerHTML='Heizkreispumpenanforderung: <b>'+(j.pumpDemand?'EIN':'AUS')+'</b> – '+j.pumpReason+'<br>Witterungsheizbetrieb: '+(j.pumpHeatRequest?'JA':'NEIN')+'<br>Frostanforderung: '+(j.pumpFrostRequest?'JA':'NEIN')+'<br>Sommergrenze erreicht: '+(j.pumpSummerLock?'JA':'NEIN')+'<br>Nachlauf verbleibend: '+j.pumpOverrunRemaining+' s';if(!loadedProgram){await loadProgram();loadedProgram=true}await loadSensors();await loadRelayDiagnostics();drawHeatingCurve(j);await loadTank();}catch(e){$('state').textContent='Verbindung fehlgeschlagen: '+e}finally{statusLoading=false}}
const configInputs=['outside','room','boiler','slope','curveLevel','hysteresis','minBurnerOn','minBurnerOff','automatic','pumpMode','pumpOverrun','summerCutoff','frostThreshold'];
const configDrafts=new Set();
function syncSharedConfig(j){
 for(const k of configInputs){const el=$(k);if(!el||configDrafts.has(k)||document.activeElement===el)continue;
  if(k==='automatic')el.checked=!!j[k];else el.value=j[k]??'';
 }
}
function clearConfigDrafts(keys){for(const k of keys)configDrafts.delete(k);}
let extensionState={sensors:false,mixer:false},extensionKnown=false,extensionBusy=false;
function syncExtensions(config){
 if(!config)return;
 const sensors=config.sensors===true,mixer=sensors&&config.mixer===true;
 const sensorChanged=extensionState.sensors!==sensors;
 extensionState={sensors,mixer};extensionKnown=true;
 $('extensionSensors').checked=sensors;$('extensionMixer').checked=mixer;
 $('extensionSensors').disabled=extensionBusy;$('extensionMixer').disabled=extensionBusy||!sensors;
 $('extensionState').textContent=!sensors?'Grundausstattung – Erweiterungen AUS':mixer?'Zusatzsensoren und Mischer-Vorschau EIN':'Zusatzsensoren EIN, Mischer-Vorschau AUS';
 $('mixerNav').hidden=!mixer;$('mixer').hidden=!mixer;
 if(!mixer&&$('mixer').classList.contains('sel'))tab('display');
 $('circuitSensorDescription').hidden=!sensors;$('circuitFilterSettings').hidden=!sensors;
 if(sensorChanged){
  tempSeries=allTempSeries.slice(0,sensors?5:3);tempKeys=tempSeries.map(p=>p[0]);
  if(Number($('tempRange').value)&&annualViews.temp)annualDraw('temp');
  else if(statsShortLoaded)drawShortStats(statsCursorData);
  else {
   $('statsLegend').textContent=tempNames.slice(0,tempKeys.length).join(' · ');
   $('statsCursorReadout').textContent='Cursor: '+tempNames.slice(0,tempKeys.length).join(' · ');
  }
 }
}
async function setExtension(key,enabled){
 if(!extensionKnown||extensionBusy)return;
 extensionBusy=true;syncExtensions(extensionState);
 let result=extensionState;
 try{
  const r=await fetch('/api/extensions',{method:'POST',body:new URLSearchParams({[key]:enabled?'1':'0'})});
  if(!r.ok)throw Error(await r.text());
  result=await r.json();feedback('Hardwarekonfiguration gespeichert');
 }catch(e){feedback('Hardwarekonfiguration: '+e.message);}
 finally{extensionBusy=false;syncExtensions(result);}
 await load();
}
function renderTemperatures(shown,j){
 const rows=[['Außen',shown.outside],['Raum',shown.room],['Kessel',shown.boiler],['Kessel-Soll',j.setpoint]];if(extensionState.sensors)rows.push(['Vorlauf',shown.flow],['Rücklauf',shown.return]);
 $('temperatureCards').innerHTML=rows.map(([name,value])=>`<div class="temperature-card"><span>${name}</span><strong>${formatTemp(value)}</strong></div>`).join('');
}
function renderMixer(j){
 const m=j.mixer;if(!extensionState.mixer||!m)return;
 $('mixerState').textContent=m.mode+' | Vorschau: '+m.direction+' | Physische Ausgänge AUS | Vorlauf '+formatTemp(j.flow)+' / Soll '+formatTemp(m.target)+' | Rücklauf '+formatTemp(j.return)+' | Spreizung '+formatTemp(j.deltaT)+' | '+(m.valid?'Vorschau bereit':'Sensoren / Pumpe / Regelung nicht bereit');
}
async function loadMixerSettings(){
 if(!extensionState.mixer)return;
 try{const r=await fetch('/api/mixer',{cache:'no-store'});if(!r.ok)throw Error(r.status);const m=await r.json();
 $('mixDeadband').value=m.deadband;$('mixMaxTarget').value=m.maxTarget;$('mixPulseMs').value=m.pulseMs;$('mixPauseMs').value=m.pauseMs;
 }catch(e){feedback('Mischereinstellungen nicht verfügbar: '+e.message);}
}
async function mixerCommand(cmd){if(await post('/api/mixer',{cmd}))await load();}
async function saveMixerSettings(){if(await post('/api/mixer',{cmd:'settings',deadband:$('mixDeadband').value,maxTarget:$('mixMaxTarget').value,pulseMs:$('mixPulseMs').value,pauseMs:$('mixPauseMs').value})){await loadMixerSettings();await load();}}
async function loadRelayDiagnostics(){try{const r=await fetch('/api/relay',{cache:'no-store'});const j=await r.json();$('relayDiag').textContent='PCF8574 (0x20): '+(j.present?'ERKANNT':'NICHT ANGESCHLOSSEN')+' | ADS1115: 0x48 | Brenneranforderung: '+(j.burnerDemand?'EIN':'AUS')+' | Pumpenanforderung: '+(j.pumpDemand?'EIN':'AUS')+' | Relaisausgänge: '+(j.outputsEnabled?'FREIGEGEBEN (Niedervolt-Test)':'GESPERRT')+' | I2C-Fehler: '+j.errors;}catch(e){$('relayDiag').textContent='Diagnose nicht verfuegbar: '+e.message;}}
let visibleTemperatures=null,visibleTemperaturesAt=0;
function displayedTemperatures(j){const now=Date.now();if(!visibleTemperatures||now-visibleTemperaturesAt>=20000||['outside','room','boiler','flow','return'].some(k=>validTemp(j[k])!==validTemp(visibleTemperatures[k]))){visibleTemperatures={outside:j.outside,room:j.room,boiler:j.boiler,flow:j.flow,return:j.return};visibleTemperaturesAt=now;}return visibleTemperatures;}
async function loadRoomSource(){
 try{
  const r=await fetch('/api/room-source',{cache:'no-store'});
  if(!r.ok)throw Error('HTTP '+r.status);
  const j=await r.json();
  if(document.activeElement!==$('roomSourceChoice'))$('roomSourceChoice').value=j.source;
  if(document.activeElement!==$('roomSourceIp'))$('roomSourceIp').value=j.ip;
  const valid=j.wlanValid && Number.isFinite(Number(j.wlanTemperature));
  const display=valid?Number(j.wlanTemperature).toFixed(1)+' °C':'—';
  $('roomSourceStatus').textContent='WLAN-Thermometer: '+display+' · '+(valid?'verbunden':'nicht verfügbar')+' · Raumquelle: '+(j.source==='wlan'?'WLAN':'NTC');
  const row=$('wlanSensorRow');
  if(row){
    row.hidden=j.source!=='wlan';
    $('wlanSensorValue').textContent=display;
    $('wlanSensorState').textContent=valid?'Gültig':'Keine gültige Messung';
    $('wlanSensorAge').textContent=j.ageMs==null?'—':(Number(j.ageMs)/1000).toFixed(0)+' s';
  }
 }catch(e){$('roomSourceStatus').textContent='WLAN-Abfrage fehlgeschlagen: '+e.message}
}
async function saveRoomSource(){if(await post('/api/room-source',{source:$('roomSourceChoice').value,ip:$('roomSourceIp').value.trim()})){await loadRoomSource();await loadSensors();await load()}}
async function loadSensors(){
 try{
  const r=await fetch('/api/sensors',{cache:'no-store'});
  if(!r.ok)throw Error(r.status);
  const j=await r.json(),names=['Außen (0x48 A0)','Raum-NTC (0x48 A1)','Kessel (0x48 A2)','Vorlauf (0x49 A0)','Rücklauf (0x49 A1)'];
  const value=(v,d,unit)=>v==null||!Number.isFinite(Number(v))?'—':Number(v).toFixed(d)+' '+unit;
  const rows=j.channels.slice(0,j.circuitEnabled?5:3).map((c,i)=>'<tr><th scope="row">'+names[i]+'</th>'+
    (c.valid
      ?'<td>'+value(c.tempCurrent,1,'°C')+'</td><td><b>'+value(c.tempApprox,1,'°C')+'</b></td><td>'+value(c.volts,3,'V')+'</td><td>'+value(c.ohms,0,'Ω')+'</td>'
      :'<td colspan="4" style="color:#ffb0a9">Sensorfehler / ungültig</td>')+'</tr>').join('');
  const wlanRow='<tr id="wlanSensorRow" hidden><th scope="row">Raum WLAN</th><td id="wlanSensorValue">—</td><td id="wlanSensorState">—</td><td id="wlanSensorAge">—</td><td>IP siehe oben</td></tr>';
  $('sensorState').innerHTML='<div class="sensor-summary">ADS1115: '+(j.connected?'verbunden':'nicht gefunden')+
    (j.circuitEnabled?' · Zusatz-ADS1115 0x49: '+(j.circuitConnected?'verbunden':'nicht gefunden'):'')+' · I²C-Fehler: '+j.i2cErrors+' · Wiederherstellungen: '+j.recoveries+'</div>'+
    '<div class="sensor-table-wrap"><table class="sensor-table"><thead><tr><th>Sensor</th><th>Aktuell</th><th>Mittel (individuell)</th><th>Spannung</th><th>Widerstand</th></tr></thead><tbody>'+rows+'</tbody></table></div>'+
    '<p><small>Aktuell: letzter Messwert. Mittel: gleitender Temperaturmittelwert.</small></p>';
  await loadRoomSource();
 }catch(e){$('sensorState').textContent='Sensorabfrage fehlgeschlagen: '+e.message}
}
async function heatControlSimCommand(cmd){
 if(simBusy)return;
 simBusy=true;
 const button=$('simButton');button.disabled=true;
 const action=cmd|| (simRunning?'pause':'start');
 feedback('Befehl '+action+' wird ausgeführt ...');
 try{
  let r=await fetch('/api/sim?cmd='+encodeURIComponent(action)+'&_='+Date.now(),{method:'POST',cache:'no-store'});
  if(!r.ok)throw Error(await r.text());
  let j=await r.json();simRunning=!!j.simulationRunning;
  if(action==='pause'&&simRunning)throw Error('ESP32 meldet weiterhin LAEUFT');
  if(action==='start'&&!simRunning)throw Error('ESP32 meldet weiterhin PAUSE');
  feedback(simRunning?'Regelung gestartet':'Regelung gestoppt');
  await load();
 }catch(e){feedback('Fehler: '+e.message)}
 finally{simBusy=false;button.disabled=false;}
}
async function post(path,data){let r=await fetch(path,{method:'POST',body:new URLSearchParams(data)});if(!r.ok){feedback('Fehler: '+await r.text());return false}feedback('Einstellung gespeichert');return true}
async function saveInputMode(){if(await post('/api/inputmode',{mode:$('inputMode').value})){init=false;feedback('Betriebsart gespeichert; Regelung gestoppt. In der Software-Simulation bleiben die Relais AUS.');await load()}}
async function savePump(){let d={};for(let k of ['pumpMode','pumpOverrun','summerCutoff','frostThreshold'])d[k]=$(k).value;if(await post('/api/pump',d)){clearConfigDrafts(['pumpMode','pumpOverrun','summerCutoff','frostThreshold']);await load()}}
async function setManualMode(mode){if(await post('/api/manual',{mode}))await load()}
async function setManualOutputs(burner,pump){if(await post('/api/manual',{mode:'set',burner:String(burner),pump:String(pump)}))await load()}
async function saveCurve(){let d={};for(let k of ['outside','room','boiler','slope','curveLevel','hysteresis','minBurnerOn','minBurnerOff'])d[k]=$(k).value;d.automatic=$('automatic').checked?'1':'0';if(await post('/api/config',d)){clearConfigDrafts(['outside','room','boiler','slope','curveLevel','hysteresis','minBurnerOn','minBurnerOff','automatic']);await load();const r=await fetch('/api/status',{cache:'no-store'});if(r.ok){const j=await r.json();$('slope').value=j.slope;$('curveLevel').value=j.curveLevel;$('hysteresis').value=j.hysteresis;$('minBurnerOn').value=j.minBurnerOn;$('minBurnerOff').value=j.minBurnerOff;$('automatic').checked=j.automatic;feedback('Heizkurve gespeichert: Steilheit '+j.slope+', Niveau '+j.curveLevel+' °C')}}}
const toTime=m=>String(Math.floor(m/60)).padStart(2,'0')+':'+String(m%60).padStart(2,'0');const fromTime=s=>{let a=s.split(':');return +a[0]*60+(+a[1])};
function changeDay(){if(program && currentDay>=0)collectPhases(currentDay);renderPhases();}
let currentDay=-1;
function renderPhases(){if(!program)return;let d=+$('day').value;currentDay=d;$('phases').innerHTML=program.days[d].map((p,i)=>`<div class="phase"><b>Phase ${i+1}</b><label><input type="checkbox" id="en${i}" ${p[2]?'checked':''}> Aktiv</label><label>Von <input type="time" id="from${i}" value="${toTime(p[0])}"></label><label>Bis <input type="time" id="to${i}" value="${toTime(p[1])}"></label><label>Soll °C <input type="number" id="phaseTemp${i}" min="10" max="28" step="0.5" value="${((p[3]??Math.round(program.comfort*2))/2).toFixed(1)}"></label></div>`).join('')}
function collectPhases(day){let d=day===undefined?+$('day').value:day;for(let i=0;i<3;i++)program.days[d][i]=[fromTime($('from'+i).value),fromTime($('to'+i).value),$('en'+i).checked?1:0,Math.round(Number($('phaseTemp'+i).value)*2)]}
function copyDay(){collectPhases();let d=+$('day').value;for(let i=0;i<7;i++)program.days[i]=program.days[d].map(x=>x.slice());feedback('Tagesprogramm kopiert – bitte speichern.')}
async function loadProgram(){currentDay=-1;program=await(await fetch('/api/program')).json();$('scheduleEnabled').checked=program.scheduleEnabled;$('holidayEnabled').checked=program.holidayEnabled;$('comfort').value=program.comfort;$('reduced').value=program.reduced;$('holidayTemp').value=program.holidayTemp;$('clockstate').textContent=program.clockValid?'Uhrzeit gültig':'Keine gültige Uhrzeit';$('testClock').checked=program.testClock;let d=new Date(program.holidayStart*1000),e=new Date(program.holidayEnd*1000);const fmt=x=>{if(!Number.isFinite(x.getTime())||x.getFullYear()<2020)return '';let z=n=>String(n).padStart(2,'0');return x.getFullYear()+'-'+z(x.getMonth()+1)+'-'+z(x.getDate())+'T'+z(x.getHours())+':'+z(x.getMinutes())};$('holidayStart').value=fmt(d);$('holidayEnd').value=fmt(e);renderPhases()}
async function saveSchedule(){
 collectPhases();
 for(const day of program.days)for(const p of day){
  if(!Number.isFinite(p[3])||p[3]<20||p[3]>56){
   feedback('Bitte für jede Phase eine Solltemperatur von 10 bis 28 °C eingeben.');return;
  }
 }
 let data={enabled:$('scheduleEnabled').checked?'1':'0',comfort:$('comfort').value,reduced:$('reduced').value,days:JSON.stringify(program.days)};if(await post('/api/program',data)){loadedProgram=false;await load()}}
async function saveHoliday(){let a=$('holidayStart').value,b=$('holidayEnd').value;if($('holidayEnabled').checked&&(!a||!b||new Date(b)<=new Date(a))){feedback('Bitte gültigen Beginn und Rückkehrzeitpunkt angeben.');return}if(await post('/api/holiday',{enabled:$('holidayEnabled').checked?'1':'0',start:a?Math.floor(new Date(a).getTime()/1000):0,end:b?Math.floor(new Date(b).getTime()/1000):0,temp:$('holidayTemp').value})){loadedProgram=false;await load()}}
async function cancelHoliday(){$('holidayEnabled').checked=false;await saveHoliday()}
async function saveWifi(){if(await post('/api/wifi',{ssid:$('ssid').value,password:$('password').value}))alert('WLAN gespeichert. ESP32 neu starten, damit die Verbindung aufgebaut wird.')}
async function setTestClock(){await post('/api/testclock',{enabled:$('testClock').checked?'1':'0',day:$('testDay').value,minute:fromTime($('testTime').value)});loadedProgram=false;await load()}
for(const k of configInputs){const el=$(k);el.addEventListener('input',()=>configDrafts.add(k));el.addEventListener('change',()=>configDrafts.add(k));}
setInterval(load,2000);load();
</script></html>)HTML";
