[← Zurück zur Übersicht](README.md) | [English](../own-sensors.md)

<a id="own-sensors"></a>
<a id="own-sensors-mqtt-interface"></a>
# Eigene Sensoren (MQTT-Schnittstelle)

Jedes Gerät oder Programm kann homectld per MQTT Sensoren liefern: ein ESP-Sketch, ein Dienst in Python, ein per cron
gestartetes Shell-Skript oder ein Gerät mit eigenem Format über ein [Konverter-Skript](mqtt-converter.md). Die mit homectld
gelieferten Dienste (z. B. `tpms`, `gpsmqtt.py`, `denon.py`, `thetford.py`) verwenden dieselbe Schnittstelle.

## Topics

homectld liest die Nachrichten

- der Topics aus *Setup -> Konfiguration -> MQTT -> Zusätzliche sensor Topics* (`mqttSensorTopics`, mit Komma getrennt,
  `+` / `#` erlaubt, z. B. `homectld2mqtt/mysensor, tele/+/SENSOR`)
- von `homectld2mqtt/scripts/#`, immer abonniert - das Topic der Konverter-Skripte, für jeden eigenen Sensor ohne Änderung
  der Konfiguration verwendbar

(`homectld2mqtt` steht für `<instance>2mqtt`, den Instanznamen des Daemons.)

Eine Nachricht dieser Topics gilt als Sensordaten, wenn es für ihr Topic kein Konverter-Skript gibt, siehe
[MQTT Konverter](mqtt-converter.md#how-it-works). Topics, die homectld selbst verarbeitet, sind für eigene Sensoren **nicht**
verwendbar, ihre Nachrichten gehen woanders hin:

- die mit `2mqtt/ping`, `2mqtt/w1`, `2mqtt/arduino/out`, `2mqtt/homematic/`, `2mqtt/light/`, `2mqtt/command`,
  `2mqtt/nodered`, `growatt/solar` oder `rtl_433` im Namen
- die mit `/log` am Ende - Log-Meldungen von ESP-Sketches, geschrieben nach `/var/log/esp.log`
  (`{ "type": "mysensor", "action": "log", "level": 1, "message": "..." }`)
- die Topics des S 3200 Dienstes (`p4mqttd`), des HomeMatic-Dienstes und der openHASP-Panels

<a id="naming"></a>
## Benennung

<a id="type"></a>
### Typ

Der Typ fasst die Sensoren einer Geräteart zusammen (z. B. `TPMS`, `DENON`) und ist Teil des Schlüssels jedes Sensors.

- **1 bis 8 Buchstaben oder Ziffern** (`A-Z`, `a-z`, `0-9`), keine Leer- oder anderen Zeichen - andere Typen weist homectld
  ab, im Log steht `Error: Invalid sensor type '...' (1-8 letters/digits), value fact '...' not added`
- üblich sind Großbuchstaben (`REFOSS`, `BBQ`, `PLUG2`)
- ein Typ pro Geräteart, für alle ihre Sensoren derselbe. Die Sensoren erscheinen unter *Setup -> IO Setup* in einem
  Abschnitt dieses Typs
- einen eigenen Typ wählen: **weder gleich** einem Typ von homectld **noch mit einem beginnend**, mehrere Typen werden an
  ihrem Anfang erkannt (z. B. gälte ein Typ `SCALE` als Skript-Sensor `SC`, `ADSL` als analoger Eingang `ADS`):

| Belegt (auch als Anfang) | Bedeutung |
|---------------------------|---------|
| `VA`, `SD`, `DO`, `DI`, `AO`, `AI`, `PA`, `UD`, `Sp` | Werte der S 3200 / interne Sensoren |
| `W1`, `DS…` (hex), `ADS`, `MCP`, `MCPO`, `MCPI`, `GPIO`, `DHT` | One Wire, i2c-Bus, GPIO |
| `SC`, `SCN`, `CV` | Skripte, Szenen, berechnete Werte |
| `DZ…` (`DZL`, `DZLG`, `DZS`), `FH…` (`FHL`, `FHB`, `FHS`), `HM…` | deCONZ, free@home, HomeMatic |
| `P4…` | S 3200 über `p4mqttd` |
| `WEA`, `SUN`, `PRES`, `HASP`, `GPS`, `RTL433`, `GROWATT` | Wetter, Sonne, Anwesenheit, HASP Panel, GPS, 433 MHz, Growatt |
| `VIC`, `VOTRO`, `BMS`, `MOPEKA`, `TPMS`, `TASMOTA`, `BBQ`, `SAMTV`, `DENON`, `ALPICOOL`, `KENWOOD`, `N4000` (Thetford) | Geräte mit Diensten oder Konvertern von homectld |

Titel und Symbol des Abschnitts im IO Setup und in den Sensorlisten kommen aus den `valueTypes` der Widget-Vorgaben, ein
eigener Typ bekommt sie durch einen Eintrag in `widgetDefaults-usr.json`, siehe
[Widget-Vorgaben](widget-defaults.md#valuetypes).

<a id="address"></a>
### Adresse

- eine Ganzzahl (`>= 0`), eindeutig innerhalb des Typs, z. B. der Kanal oder eine laufende Nummer pro Wert des Geräts
- sie muss **gleich bleiben**: Messwerte, Alarme, Zustände und Widgets hängen an Typ und Adresse, ein Sensor mit neuer
  Adresse ist ein neuer Sensor
- der Schlüssel des Sensors ist `<type>:0x<address hex>`, z. B. `REFOSS:0x01` - so steht er im IO Setup, und so verwenden ihn
  Lua-Skripte, Szenen und das HASP Panel

<a id="title-and-unit"></a>
### Titel und Einheit

- `title` ist in jeder Datennachricht nötig, `unit` optional
- beide werden **nur beim Anlegen des Sensors** übernommen (erste Nachricht), spätere Änderungen des Geräts bleiben
  unbeachtet. Titel (*Name*) und Einheit lassen sich im IO Setup ändern

<a id="data-message"></a>
## Datennachricht

Eine Nachricht pro Sensor (und pro neuem Wert), JSON:

```json
{ "type": "REFOSS", "address": 1, "kind": "value", "title": "Power", "unit": "W", "value": 473 }
{ "type": "REFOSS", "address": 2, "kind": "status", "title": "Relay", "state": true }
{ "type": "REFOSS", "address": 3, "kind": "text", "title": "Firmware", "text": "3.2.1" }
```

| Feld | Inhalt |
|-------|---------|
| `type` | der Typ, siehe [Benennung](#type) - Pflicht |
| `address` | die Adresse, siehe [Benennung](#address) - Pflicht |
| `title` | Titel des Sensors - Pflicht (nicht bei `SC`) |
| `kind` | `value` (Vorgabe): Zahl in `value`<br>`status`: an / aus in `state` (`true` / `false`), optional ein `text`<br>`text`: Text in `text` |
| `value`, `state`, `text` | der Wert, je nach `kind` |
| `unit` | Einheit, z. B. `°C`, `W`, `%` |
| `valid` | `false`: Das Gerät hat gerade keinen gültigen Wert (z. B. kein Empfang), der Sensor wird blass dargestellt und nichts gespeichert; Vorgabe `true` |
| `maxage` | Sekunden: Ohne neue Nachricht in dieser Zeit wird der Sensor ungültig |
| `age` | Sekunden: So alt ist der Wert (z. B. nach einem Neustart erneut gesendet), sonst gilt der Zeitpunkt des Empfangs |
| `battery` | Ladung der Batterie des Geräts [%] |
| `rights` | nötige Rechte zum Schalten / Auswählen im WEBIF: `1` Ansehen, `2` Steuern, `4` volle Steuerung, `8` Einstellungen, `16` Admin; mit `choices` auf `2` gesetzt |
| `choices` | mit Komma getrennte Liste wählbarer Werte (z. B. `"TV,Radio,BD"`), im WEBIF ausgewählt und an das [Befehls-Topic](#commands) gesendet |
| `image` | URL eines Bilds, das das Widget zeigt (z. B. ein Cover) |
| `color` | Farbe des Werts (z. B. `rgb(225, 5, 3)`) |
| `parameter` | JSON-Objekt mit Vorgaben für die Widget-Optionen des Sensors (z. B. `symbol`, `symbolOn`, `color`, `colorOn`) |
| `unused` | `true` / `false`: Das Gerät weiß, dass der Sensor nicht angeschlossen / eingerichtet ist, er wird als unbenutzt markiert |
| `action` | `update` (Vorgabe) - die anderen Aktionen siehe unten |

<a id="new-sensors"></a>
## Neue Sensoren

Ein Sensor entsteht durch seine erste Datennachricht - **inaktiv**. Er muss unter *Setup -> IO Setup* aktiviert werden, bis
dahin werden seine Nachrichten ignoriert. Danach lässt er sich auf Dashboards legen und in Lua-Skripten, Regeln, Szenen und
Alarmen verwenden.

Ein nicht mehr benötigter Sensor wird im IO Setup gelöscht. Sendet das Gerät ihn weiter, wird er wieder angelegt (inaktiv).

<a id="init-message"></a>
## Init-Nachricht

Einmal beim Start des Geräts (oder Dienstes), **ohne** Wert, nur nötig für die folgenden Funktionen:

```json
{ "type": "REFOSS", "action": "init", "topic": "refoss/cmd", "restore": false }
```

| Feld | Inhalt |
|-------|---------|
| `action` | `init` |
| `type` | der Typ |
| `address` | optional: Das `topic` gilt nur für diesen Sensor, ohne Adresse für alle Sensoren des Typs |
| `topic` | Befehls-Topic - dorthin sendet homectld die Befehle aus WEBIF, Szenen und HASP Panels, siehe [Befehle](#commands); es wird gespeichert und ist damit auch nach einem Neustart von homectld bekannt |
| `restore` | `false`: Nach einem Neustart von homectld wird der letzte Zustand der `status`-Sensoren nicht erneut gesendet (Vorgabe `true`, unerwünscht z. B. bei einem Fernseher) |
| `config`, `deviceid`, `parameters` | Einstellungen des Geräts, siehe [Einstellungen](#settings-of-the-device) |

<a id="commands"></a>
## Befehle

Mit einem Befehls-Topic lässt sich ein `status`-Sensor schalten und bei einem Sensor mit `choices` auswählen, im WEBIF, durch
Szenen und HASP Panels. homectld sendet an das Befehls-Topic:

```json
{ "type": "REFOSS", "address": 2, "value": 1 }
{ "type": "DENON", "address": 1, "value": "Radio" }
```

- schalten: `value` `1` (an) / `0` (aus), beim Umschalten das Gegenteil des aktuellen Zustands
- dimmen / setzen durch eine Szene: `value` die Zahl
- Auswahl aus `choices`: `value` der gewählte Text
- bei TASMOTA-Geräten (Typ `TASMOTA` oder ein Topic `cmnd/...`) einfach `ON` / `OFF` / `TOGGLE`

Das Gerät schaltet und sendet den neuen Zustand als Datennachricht. Das WEBIF zeigt den Zustand aus dieser Nachricht, nicht
den aus dem Befehl.

<a id="settings-of-the-device"></a>
## Einstellungen des Geräts

Ein Gerät kann seine Einstellungen von homectld bekommen (zu bearbeiten unter *Setup -> Konfiguration -> Sensors*):

1. es sendet mit seiner Init-Nachricht (mit `topic`, ohne `address`) `"config": true`, eine `deviceid` und seine
   `parameters` mit Vorgabewerten, z. B.
   `{ "type": "REFOSS", "action": "init", "topic": "refoss/cmd", "config": true, "deviceid": "plug1", "parameters": { "interval": 20 } }`
2. homectld legt die Einstellung `REFOSS:plug1` mit diesen Parametern an - vom Benutzer gesetzte Werte bleiben erhalten,
   fehlende Parameter (z. B. einer neuen Firmware) werden ergänzt
3. homectld sendet die Einstellungen an das Befehls-Topic:
   `{ "type": "REFOSS", "action": "init", "config": { "interval": 20 } }`, erneut nach jeder Änderung der Einstellung und nach
   einem Neustart von homectld (bei manchen Diensten fragt homectld mit `{ "type": "...", "action": "requestinit" }` nach)

<a id="trigger-a-script"></a>
## Ein Skript auslösen

`{ "action": "trigger", "script": "<name>" }` startet den Skript-Sensor (`SC`) dieses Namens, z. B. mit einem Taster an einem
ESP.

<a id="example"></a>
## Beispiel

Ein Sensor aus einem Shell-Skript, z. B. per cron:

```bash
#! /bin/bash

temp=$(cat /sys/class/thermal/thermal_zone0/temp)

mosquitto_pub -h localhost -t homectld2mqtt/scripts \
   -m "{ \"type\": \"CPU\", \"address\": 1, \"title\": \"CPU Temperature\", \"unit\": \"°C\", \"value\": $((temp / 1000)), \"maxage\": 600 }"
```

Prüfen lässt sich die Nachricht mit `mosquitto_sub -v -t 'homectld2mqtt/#'`, der Info-Dialog des Sensors im IO Setup zeigt die
letzte dafür empfangene Nachricht.

[← Zurück zur Übersicht](README.md)
<!-- en: 3328dcdcb83924590f7793ffb71d61679b5715d7 -->
