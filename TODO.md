
# General

- Anzeige der Widget defaults im Sensor Setup als Tab im Info Dialog
- add write of victron registers to WEBIF

## HTML widgets - JS snippets

- new kind 'js' in the table 'htmlwidgets' (no schema change): CODE is an ES module, 'export default class
  extends HTMLElement', loaded by import() of a Blob URL, registered as 'hc-snippet-<id>-<version>' (a tag
  can't be defined twice, a new version after each store)
- the WEBIF sets element.sensors = { <key>: sensor } (only the used ones) on each update and element.params,
  element.api = { toggle(key), set(key, value), chart(key), title(key) }, later chart data (history)
- CSS of the snippet nested into '.htmlw-<id>' as for 'html'; editor with a JS mode (CodeMirror simple mode)
- errors of import / connectedCallback / updates caught, shown in the widget instead of its content
- imports of libraries only by absolute URL (/lib/... of htdocs, CDN not for offline kiosks), relative
  imports don't work from a Blob URL
- storing stays admin only, the code runs with the rights of each viewer (his websocket)
- use cases: sliders (dimming, blind position), animated bars / energy flow (Growatt), puffer graphic (P4)
  with color gradient, sparkline of the last 24 h, loops over a list of parameters

## HTML widgets (optional)

- option 'isoliert' per snippet: render it in a Shadow DOM (isolation in both directions, the theme variables
  still inherit, the MDI CSS has to be loaded into the shadow root) - only if WEBIF styles really disturb

## Shading (shade.c)

- Lux sensor (Aqara Light Sensor T1, GZCGQ11LM, via deCONZ) still missing, waiting for the shop
  (fallback: DIY ESP32-C6 Zigbee sensor); then pair it, set up the shading of Blumenfenster (HMB:0x02)
  and Küche (HMB:0x04) - windows face 224°, start with azimuth ~180-290° - and calibrate the thresholds;
  activate only with the sensor (without it the brightness is not checked)

## Zigbee (zigbee.c, Setup -> Zigbee)

- 'API-Key holen' / 'Neu registrieren' not yet tested

## HomeMatic (hmmqtt)

- pairing / removing is implemented but not yet tested with a real device -> test with the next new actor

## Light rules / time control
- actor follows actor: e.g. DZL:0x3d (Steckdose Terrasse, Lichterkette) off when HMB:0x01 (Rollladen Terrasse)
  closes - also when closed by hand / earlier; today solved by the same time (22:30) in both time controls
  (09.11.); trigger: state change of an actor (light on/off, blind closed/open/position), action as the rules
  (an / aus / umschalten / folgen), targets lights, groups, outputs, blinds
- rules of switches / motion sensors: optional date range ('Gültig' DD.MM from - to, as the ranges of the time
  control already have - rangeDateValid()), e.g. a rule only at Christmas

## Lua rules for special cases (optional, not needed for the Node-RED replacement)

- [ ] Regel-Skripte (eigene Tabelle oder Dateien), Editor im WEBIF (CodeMirror ist vorhanden)
- [ ] `on(type, addr, fn)`: Auslöser (nutzt die Ereignisse aus Phase 3)
- [ ] `at("sunset-30", fn)` / `at("06:30", fn)`: Zeit-Ereignisse
- [ ] Sonnenzeiten: `sun.rise`, `sun.set`, `sun.dawn`, `sun.dusk`, `isNight([offStart, offEnd])`
- [ ] `set(type, addr, {state=, bri=, transition=, level=})`: Aktoren schalten (DZL, DO, GPIO, HMB, ...)
- [ ] `after(name, sec, fn)`: nachtriggerbarer Timer, `cancel(name)`
- [ ] Logging / Fehleranzeige pro Regel

# Help and WEBIF in German and English

## Help (README.md, doc/)

- done: config item 'Sprache der Hilfe' (`helpLanguage`, Automatisch = LANG), translations in doc/de/<same name>, the
  english page is shown if the translation is missing, `make doc-check` lists the missing / outdated ones
- a heading of a translation needs the english anchor in front of it (`<a id="..."></a>`) if its slug differs, the
  '?' buttons and the links use the english anchors
- translated: README.md and all pages of doc/; not translated: the READMEs of the components (thetford/, tpms/, ...)

## WEBIF (plan)

The texts are mostly german and part of the code, some are english (menu, page titles, 'Setup -> IO Setup').
Extent (01/2027, rough): 33000 lines JS with about 500 - 900 texts, 100 config items, 140 answers of the daemon.

1. Base
   - config item 'Sprache' (Automatisch = LANG / Deutsch / English) for WEBIF and help, replaces `helpLanguage`;
     optional per user / browser (localStorage), a guest may need an other language than the installation
   - htdocs/i18n.js: `tr('german text', { name: value })`, the german text is the key -> no change for german, a
     missing translation shows the german text, the code stays readable; dictionary htdocs/i18n/en.json, loaded
     before the first page is built
   - placeholders '{name}' instead of texts put together with '+', plural by two keys
   - `make i18n-check`: all tr() keys of the JS files without translation and unused entries of en.json
2. Format: `dateLocale`, moment.locale() and the fixed 'de-DE' by the language (date, time, decimal separator); inputs
   ('DD.MM', 'HH:MM') keep their format
3. Pages, one after the other, each usable on its own: menu and footer, dashboard with the info dialog, chart, list,
   user; then the setup pages (IO setup, widget setup, config, alerts, groups, commands, syslog), at last the special
   ones (GPS, activities, S 3200, HASP, Zigbee, dnsmasq, HomeMatic, VDR, music, schema)
4. Texts of the daemon
   - config items (title, description, category), commands, options of the choices: translated in the WEBIF by en.json
     (key = german text), the daemon stays unchanged; the values stored in the config ('Automatisch', 'Aus') stay german
   - answers (replyResult()) with values: send the text and its parameters separately, translated by the WEBIF
   - HTTP interface (webapi.c), mails, log: the language of the installation, own step, log stays english
5. Not translated: texts of the user (titles of sensors, groups, dashboards, rules, scenes), texts of the devices
   (S 3200 menu and errors), the values the logic compares (states like 'Heizen' of `p4FillDelayStates`)
   - titles of sensors created by the daemon (`valuefacts.title`) are stored in the database: only for new sensors
6. Check each page in english for the layout (longer / shorter texts, buttons of the small displays)

Open decisions: openHASP panel (own texts in the pages, separate project), language per user or only per installation.
Start with step 1, 2 and the menu + dashboard as pilot, then decide about the rest.

# Motorhome tire pressure (TPMS) - test in March 2027

- open: the 6th cap ID; mount the ESP32 in the double floor above the rear axle, powered by D+ / ignition;
  spring test: reception of all axles (aluminium walls, steel rims), WLAN of the motorhome
- spring in the motorhome: Make.user there (WLAN, MQTT_HOST, TPMS_PORT / TPMS_OTA_HOST), build and flash the ESP32
  (make upload); homectld config 'Zusätzliche sensor Topics' + homectld2mqtt/tpms; 'learn' on until all 6 caps are
  in 'wheels', then off; activate / name the sensors; export the HTML widget 'Reifendruck Womo' at gate, import it
  there and set the IDs per wheel (vl, vl_t, ... h2r_t)
- wenn ESP nicht erreichbar "Parken" anzeigen
