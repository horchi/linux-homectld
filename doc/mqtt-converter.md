[← Back to the overview](../README.md) | [Deutsch](de/mqtt-converter.md)

<a id="mqtt-converter"></a>
# MQTT Converter Scripts

Devices which publish their data by MQTT in their own format (e.g. TASMOTA, see [TASMOTA](../tasmota/TASMOTA.md)) are
integrated by a small converter script for a topic (or several by placeholders). The script gets the message of
the device and publishes it again in the format of homectld. The converters are stored in the database (table
`mqttconverters`) and managed in the WEBIF on the setup page *MQTT Konverter*.

## How it works

1. homectld receives only the topics it has subscribed: its own ones and the ones of
   *Setup -> Konfiguration -> MQTT -> Zusätzliche sensor Topics* (comma separated, patterns with `+` / `#` allowed,
   e.g. `tele/tasmota/SENSOR, stat/bbqlight/+`). **A converter of a topic not subscribed is never called.**
2. For each message of such a topic homectld looks for the first active converter whose topic matches. The topic
   of a converter may contain the MQTT placeholders `+` (exactly one level) and `#` (the rest, only as last level),
   e.g. `stat/bbqlight/POWER`, `tele/+/SENSOR` or `stat/bbqlight/#`. If several match, the one with the higher
   *priority* wins, with the same priority the more specific topic: without placeholder before with, more fixed
   levels, `+` before `#`. The list on the setup page shows the converters in this order.
3. If there is one its script is called (as root) - directly, not by a shell, the topic and message are passed as
   they are and can't inject commands. Its `#!` line counts (without one it runs with `/bin/sh`). Arguments:
   - `$1` the MQTT url to publish to (`mqtt://<broker>/homectld2mqtt/scripts`)
   - `$2` the topic
   - `$3` the message (as received, e.g. `ON` or a JSON)
   - `$4` the call count of this converter for this topic since the start of homectld (1 at the first call, e.g.
     to send the message with `"action": "init"` once - the first call is followed by a regular one with 2)
   - the script may run at most 10 seconds, a failure (exit code not 0) is logged with its output
4. The script publishes one message per sensor to `$1`, e.g. by `mosquitto_pub -L $1 -m '<json>'`, homectld
   takes it like the messages of its own MQTT sensors, see [Own Sensors](own-sensors.md).

Without a converter the message has to be in the format of homectld already, else the log shows
`Can't parse json` resp. `Missing 'type'`.

### Kinds of converters

| Kind | Meaning |
|------|---------|
| Script | converts the messages of the topic(s) |
| Alias | uses the script of another converter, e.g. `stat/bbqlight/POWER1` with the script of `stat/bbqlight/POWER` (often a placeholder is the simpler way), the script gets the topic as `$2` |
| Skip | the messages of the topic are dropped, e.g. answers of a device on a topic subscribed by a pattern (`stat/bbqlight/RESULT` via `stat/bbqlight/+`) |

A converter can be set inactive, it is skipped then (the next matching one is taken).

### Import of the former mqtt.d

Before the table the converters were files in `/etc/homectld/mqtt.d` (`<topic with _ for />.sh`, symbolic links as
alias, empty files as skip). If this dir exists at the start of homectld, its files are imported to the table and
the dir is renamed to `mqtt.d.imported` (so it is imported only once). The same way new scripts can be imported,
e.g. the examples of the source tree: copy them to `/etc/homectld/mqtt.d` and restart homectld; a topic which
already has a converter isn't imported.

The file name is ambiguous (`tele_my_dev_SENSOR.sh` may be `tele/my_dev/SENSOR`), the topic is taken with each `_`
as `/` first and corrected by the first message whose topic gives this file name. Until then the page marks the
converter with a ?; storing it in the editor confirms the topic as it is.

### Message to homectld

The script publishes the messages of [Own Sensors](own-sensors.md#data-message), e.g.

```json
{ "type": "TASMOTA", "address": 1, "kind": "value", "title": "Actual Load", "unit": "W", "valid": true, "value": 473 }
```

The fields, the rules for type and address (1-8 letters / digits, no type of homectld) and the init message with
the command topic are described there. Specific to the converters: send the init message once with the first
call (`$4` = 1); for a TASMOTA command topic (`cmnd/...`) homectld sends the plain `ON` / `OFF` / `TOGGLE`.

`jq` (taking values out of the JSON of the device) and `jo` (building the JSON) help, see the examples in
`etc/mqtt.d/` of the source tree (not installed by `make install`, copy them to the editor of the page or import
them, see above):

```bash
#! /bin/bash

MQTTURL="${1}"
INTOPIC="${2}"
MSG="${3}"
CALL_COUNT=${4}

sensor()
{
   value=$(echo "${MSG}" | jq -r "${2}")
   RESULT=$(jo type="TASMOTA" address=${1} kind="value" title="${3}" unit="${4}" valid=true value=${value})
   mosquitto_pub --quiet -L ${MQTTURL} -m "${RESULT}"
}

sensor 1 '.data.Total_in' 'Total Consumption' 'kWh'
sensor 3 '.data.Power_curr' 'Actual Load' 'W'
```

## Setup page 'MQTT Konverter'

*Setup -> MQTT Konverter*, only for admins (also checked by the daemon) - the scripts run as **root**, whoever has
the admin login of the WEBIF can run any command on the server.

- **Converters** (left): all converters with their topic and kind in the order of matching, ⚠ if the topic isn't
  subscribed, inactive ones dimmed
- **Received topics without converter** (below): the topics received since the start of homectld via the
  subscribed topics which have no converter, ✓ = homectld understands the message itself (JSON with `type`),
  ? = probably needs a converter; a click creates a converter for it
- **Editor**: topic (with `+` / `#` if wanted), below by which subscription it is received or a warning if it
  isn't subscribed, and for a placeholder which received topics it gets resp. which go to other converters;
  title (optional), kind (script, alias, skip), priority and active; the script with syntax highlighting (Ctrl-S
  stores), a new one starts with a template; the test topic (the topic itself or a received one matching it) and
  its last message
- **Buttons**: *Speichern*, *Duplizieren* (the same for another topic), *Alias anlegen* (another topic with this
  script), *Löschen* (a script with aliases can't be deleted or turned into an alias / skip, the aliases first)
- after storing a script its next call is the first one again (`$4` = 1), so it sends its init message again

### Test

*Testen* runs the script **of the editor** (also unsaved changes) with the *Testnachricht* and shows what it would
send to homectld, without sending it. The test message is the last message received on the topic (as long as it
isn't edited, *Letzte Nachricht* takes it again), without one any message of the device can be entered there.
For a topic with placeholders the test runs with the *Testtopic* as `$2`:

- the script runs in `/var/cache/homectld/mqtttest` with a stand-in for `mosquitto_pub` first in the `PATH`,
  it notes the message (`-m`) instead of publishing it
- shown are the messages (formatted JSON), marked red if it's no valid JSON or `type`, `address` or the value
  (`value` / `state` / `text`) is missing, and the output of the script (stdout / stderr, exit code)
- it runs as a regular call (`$4` = 2), the init message of the first call isn't shown
- the script may run at most 5 seconds
- **Note:** a script calling `mosquitto_pub` with its full path (`/usr/bin/mosquitto_pub`) publishes for real during
  the test, same for other commands with an effect (e.g. `curl` to the device) - they run as written

[← Back to the overview](../README.md)
