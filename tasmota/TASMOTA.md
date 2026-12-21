

# I/O Bordas with TASMOTA

## Build
https://www.ratzownal.de/wie-komiliere-ich-die-tasmota-firmware/

## Flush
https://www.az-delivery.de/en/products/usb-adapter-fur-esp8266-01?ls=de
https://www.ratzownal.de/wie-flashe-ich-tasmota-auf-den-esp-01/

## Configure

### Relais Board I/O
https://www.ei-ot.de/2025/01/27/tasmota-2-kanal-relais-modul-konfigurieren/?srsltid=AfmBOoqFtrLwJ7M3Er7KP3ILVZdLt3hvLbsOSvAqX2jKc-PwJvdoOxvp

### Relais Board serial
https://tasmota.github.io/docs/devices/LC-Technology-WiFi-Relay/#lc-technology-wifi-relay-single-relay

### DollaTek 5V ESP8266 ESP-01 2-Kanal-WiFi-Relaismodul
Modul: https://amzn.eu/d/e7EBxtd
Für dieses Modul funktioniert das (mit baudrate 115200)
https://templates.blakadder.com/LC-Relay-ESP01-2R-5V.html

## MQTT Topic Name

`%prefix%/%topic%/`

where topic is configured and prefix is a key part of the topic structure, typically consists of three prefixes:
```
cmnd for commands
stat for status updates
tele for telemetry sensor data
```

## Usage via MQTT

Assuming topic ist configured to bbqlight.

### Switch via MQTT

mosquitto_pub -t bbq_cmnd/bbqlight/POWER0 -m TOGGLE
mosquitto_pub -t bbq_cmnd/bbqlight/POWER0 -m ON
mosquitto_pub -t bbq_cmnd/bbqlight/POWER0 -m OFF

### State via MQTT

We have to read this two topics

stat/bbqlight/POWER -> for state change
tele/bbqlight/STATE -> for cyclic state updates

# homectld Interface

For communication with the homectld the MQTT interface of TASMOTA is used. The TASMOTA messages has to be converted to format expectet by the homectld.
Therefore the MQTT converters can be used, they are managed in the WEBIF: *Setup -> MQTT Konverter* (admin only, the
scripts run as root). A converter is a script for a topic written by TASMOTA, the topic may contain the placeholders
`+` (one level) and `#` (the rest), e.g. `stat/bbqlight/POWER` or `tele/+/SENSOR` for all devices.

As an example for a simple TASMOTA switch (light,relais, ...) you find a example in the source tree:
```
etc/mqtt.d/stat_bbqlight_POWER.sh
etc/mqtt.d/tele_bbqlight_STATE.sh
```

As a example for a sensor with more values:
```
etc/mqtt.d/tele_tasmota_SENSOR.sh
```
The file name is the topic with `_` for `/`. Copy them to the editor of the page, or copy the files to
`/etc/homectld/mqtt.d/` - homectld imports them at its next start (and renames the dir to `mqtt.d.imported`).

A device with several relays (channels) sends `stat/<device>/POWER1`, `stat/<device>/POWER2`, ... instead of
`stat/<device>/POWER`. Then the converter `stat/<device>/POWER` gets no message itself (its ? on the page stays
until it is stored once), add an alias per channel with its script (*Alias anlegen*), the script takes the channel
(address) from the topic. Not `stat/<device>/+` - it would also pass the other answers (e.g. `STATUS`) to the script.

Details of the converters (parameters, message format, placeholders, test): [doc/mqtt-converter.md](../doc/mqtt-converter.md).
The page lists the converters (script, alias = the script of another converter, skip = the messages of the topic
are dropped) and the topics received via the subscribed topics without a converter (with their last message, a
click creates a converter). The editor shows whether the topic is subscribed - a converter is only called for a
topic listed in *Konfiguration -> MQTT -> Zusätzliche sensor Topics* (directly or by a pattern like `stat/bbqlight/+`).
After storing a script its next call is the first one again (call count 1, e.g. for the init message).
