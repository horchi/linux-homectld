[← Back to the overview](../README.md) | [Deutsch](de/own-sensors.md)

<a id="own-sensors"></a>
# Own Sensors (MQTT Interface)

Any device or program can deliver sensors to homectld by MQTT: an ESP sketch, a Python service, a shell script
started by cron, or a device with its own format via a [converter script](mqtt-converter.md). The services
delivered with homectld (e.g. `tpms`, `gpsmqtt.py`, `denon.py`, `thetford.py`) use the same interface.

## Topics

homectld reads the messages of

- the topics of *Setup -> Konfiguration -> MQTT -> Zusätzliche sensor Topics* (`mqttSensorTopics`, comma
  separated, `+` / `#` allowed, e.g. `homectld2mqtt/mysensor, tele/+/SENSOR`)
- `homectld2mqtt/scripts/#`, always subscribed - the topic of the converter scripts, usable by any own
  sensor without changing the configuration

(`homectld2mqtt` stands for `<instance>2mqtt`, the instance name of the daemon.)

A message of these topics is taken as sensor data if there is no converter script for its topic, see
[MQTT Converter](mqtt-converter.md#how-it-works). Topics which homectld handles itself are **not** usable for own
sensors, their messages go elsewhere:

- containing `2mqtt/ping`, `2mqtt/w1`, `2mqtt/arduino/out`, `2mqtt/homematic/`, `2mqtt/light/`,
  `2mqtt/command`, `2mqtt/nodered`, `growatt/solar` or `rtl_433`
- ending with `/log` - log messages of ESP sketches, written to `/var/log/esp.log`
  (`{ "type": "mysensor", "action": "log", "level": 1, "message": "..." }`)
- the topics of the S 3200 service (`p4mqttd`), of the HomeMatic service and of the openHASP panels

## Naming

### Type

The type groups the sensors of a device kind (e.g. `TPMS`, `DENON`) and is part of the key of each sensor.

- **1 to 8 letters or digits** (`A-Z`, `a-z`, `0-9`), no blanks or other characters - homectld refuses other
  types, the log shows `Error: Invalid sensor type '...' (1-8 letters/digits), value fact '...' not added`
- capitals by convention (`REFOSS`, `BBQ`, `PLUG2`)
- one type per device kind, the same type for all sensors of it; the sensors appear in *Setup -> IO Setup* in a
  section of the type
- choose a type of your own: **neither equal to nor starting with** a type of homectld, several types are
  recognized by their beginning (e.g. a type `SCALE` would be taken as a script sensor `SC`, `ADSL` as an analog
  input `ADS`):

| Taken (also as beginning) | Meaning |
|---------------------------|---------|
| `VA`, `SD`, `DO`, `DI`, `AO`, `AI`, `PA`, `UD`, `Sp` | values of the S 3200 / internal sensors |
| `W1`, `DS…` (hex), `ADS`, `MCP`, `MCPO`, `MCPI`, `GPIO`, `DHT` | One Wire, i2c bus, GPIO |
| `SC`, `SCN`, `CV` | scripts, scenes, calculated values |
| `DZ…` (`DZL`, `DZLG`, `DZS`), `FH…` (`FHL`, `FHB`, `FHS`), `HM…` | deCONZ, free@home, HomeMatic |
| `P4…` | S 3200 via `p4mqttd` |
| `WEA`, `SUN`, `PRES`, `HASP`, `GPS`, `RTL433`, `GROWATT` | weather, sun, presence, HASP panel, GPS, 433 MHz, Growatt |
| `VIC`, `VOTRO`, `BMS`, `MOPEKA`, `TPMS`, `TASMOTA`, `BBQ`, `SAMTV`, `DENON`, `ALPICOOL`, `KENWOOD`, `N4000` (Thetford) | devices with services or converters of homectld |

The title and symbol of the section in the IO setup and in the sensor lists come from the `valueTypes` of the
widget defaults, an own type gets them by an entry in `widgetDefaults-usr.json`, see
[Widget Defaults](widget-defaults.md#valuetypes).

### Address

- an integer (`>= 0`), unique within the type, e.g. the channel or a running number per value of the device
- it must **stay the same**: the samples, alerts, states and widgets are bound to type and address, a sensor
  with a new address is a new sensor
- the key of the sensor is `<type>:0x<address hex>`, e.g. `REFOSS:0x01` - shown in the IO setup and used by
  Lua scripts, scenes and the HASP panel

### Title and unit

- `title` is required in each data message, `unit` optional
- both are taken **only when the sensor is created** (the first message), later changes of the device are
  ignored; the title (*Name*) and the unit can be changed in the IO setup

## Data message

One message per sensor (and per new value), JSON:

```json
{ "type": "REFOSS", "address": 1, "kind": "value", "title": "Power", "unit": "W", "value": 473 }
{ "type": "REFOSS", "address": 2, "kind": "status", "title": "Relay", "state": true }
{ "type": "REFOSS", "address": 3, "kind": "text", "title": "Firmware", "text": "3.2.1" }
```

| Field | Content |
|-------|---------|
| `type` | the type, see [Naming](#type) - required |
| `address` | the address, see [Naming](#address) - required |
| `title` | title of the sensor - required (not for `SC`) |
| `kind` | `value` (default): number in `value`<br>`status`: on / off in `state` (`true` / `false`), optional a `text`<br>`text`: text in `text` |
| `value`, `state`, `text` | the value, depending on `kind` |
| `unit` | unit, e.g. `°C`, `W`, `%` |
| `valid` | `false`: the device has no valid value at the moment (e.g. no reception), the sensor is shown faded and nothing is stored; default `true` |
| `maxage` | seconds: without a new message for this time the sensor gets invalid |
| `age` | seconds: the value is that old (e.g. resent after a restart), its time is the one of the reception |
| `battery` | battery charge [%] of the device |
| `rights` | rights needed to switch / select from the WEBIF: `1` view, `2` control, `4` full control, `8` settings, `16` admin; set to `2` if `choices` is given |
| `choices` | comma separated list of selectable values (e.g. `"TV,Radio,BD"`), selected in the WEBIF and sent to the [command topic](#commands) |
| `image` | URL of an image shown by the widget (e.g. a cover) |
| `color` | color of the value (e.g. `rgb(225, 5, 3)`) |
| `parameter` | JSON object with default widget options of the sensor (e.g. `symbol`, `symbolOn`, `color`, `colorOn`) |
| `unused` | `true` / `false`: the device knows the sensor is not connected / configured, it's marked as unused |
| `action` | `update` (default) - for the other actions see below |

## New sensors

A sensor is created by its first data message - **deactivated**. It has to be activated in *Setup -> IO Setup*,
before that its messages are ignored. Then it can be put on dashboards, used in Lua scripts, rules, scenes and
alerts.

A sensor no longer needed is deleted in the IO setup, if the device keeps sending it, it's created again
(deactivated).

## Init message

Once at the start of the device (or of the service), **without** a value, only needed for the features below:

```json
{ "type": "REFOSS", "action": "init", "topic": "refoss/cmd", "restore": false }
```

| Field | Content |
|-------|---------|
| `action` | `init` |
| `type` | the type |
| `address` | optional: the `topic` is only for this sensor, without it for all sensors of the type |
| `topic` | command topic - homectld sends the commands of the WEBIF, scenes and HASP panels to it, see [Commands](#commands); it's stored, so it's known after a restart of homectld too |
| `restore` | `false`: after a restart of homectld the last state of the `status` sensors isn't sent again (default `true`, e.g. not wanted for a TV) |
| `config`, `deviceid`, `parameters` | settings of the device, see [Settings](#settings-of-the-device) |

## Commands

With a command topic a `status` sensor can be switched and a `choices` sensor selected from the WEBIF, by scenes
and HASP panels. homectld sends to the command topic:

```json
{ "type": "REFOSS", "address": 2, "value": 1 }
{ "type": "DENON", "address": 1, "value": "Radio" }
```

- switch: `value` `1` (on) / `0` (off), a toggle sends the opposite of the current state
- dim / set by a scene: `value` the number
- selection of `choices`: `value` the selected text
- for TASMOTA devices (type `TASMOTA` or a topic `cmnd/...`) the plain payload `ON` / `OFF` / `TOGGLE`

The device switches and sends the new state as data message, the WEBIF shows the state of this message, not the
one of the command.

## Settings of the device

A device can get its settings from homectld (edited in *Setup -> Konfiguration -> Sensors*):

1. it sends with its init message (with `topic`, without `address`) `"config": true`, a `deviceid` and its
   `parameters` with default values, e.g.
   `{ "type": "REFOSS", "action": "init", "topic": "refoss/cmd", "config": true, "deviceid": "plug1", "parameters": { "interval": 20 } }`
2. homectld creates the setting `REFOSS:plug1` with these parameters - the values set by the user are kept,
   parameters missing in it (e.g. of a new firmware) are added
3. homectld sends the settings to the command topic:
   `{ "type": "REFOSS", "action": "init", "config": { "interval": 20 } }`, again after each change of the setting
   and after a restart of homectld (for some services homectld asks with `{ "type": "...", "action": "requestinit" }`)

## Trigger a script

`{ "action": "trigger", "script": "<name>" }` starts the script sensor (`SC`) of this name, e.g. from a button of
an ESP.

## Example

A sensor of a shell script, e.g. by cron:

```bash
#! /bin/bash

temp=$(cat /sys/class/thermal/thermal_zone0/temp)

mosquitto_pub -h localhost -t homectld2mqtt/scripts \
   -m "{ \"type\": \"CPU\", \"address\": 1, \"title\": \"CPU Temperature\", \"unit\": \"°C\", \"value\": $((temp / 1000)), \"maxage\": 600 }"
```

The message can be checked by `mosquitto_sub -v -t 'homectld2mqtt/#'`, the info dialog of the sensor in the IO
setup shows the last message received for it.

[← Back to the overview](../README.md)
