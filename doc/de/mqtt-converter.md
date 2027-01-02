[← Zurück zur Übersicht](README.md) | [English](../mqtt-converter.md)

<a id="mqtt-converter"></a>
<a id="mqtt-converter-scripts"></a>
# MQTT Konverter-Skripte

Geräte, die ihre Daten per MQTT in einem eigenen Format senden (z. B. TASMOTA, siehe
[TASMOTA](../../tasmota/TASMOTA.md)), werden mit einem kleinen Konverter-Skript für ein Topic (oder über Platzhalter für
mehrere) eingebunden. Das Skript bekommt die Nachricht des Geräts und sendet sie im Format von homectld neu. Die Konverter
stehen in der Datenbank (Tabelle `mqttconverters`) und werden im WEBIF auf der Setup-Seite *MQTT Konverter* verwaltet.

<a id="how-it-works"></a>
## So funktioniert es

1. homectld empfängt nur die Topics, die es abonniert hat: seine eigenen und die aus
   *Setup -> Konfiguration -> MQTT -> Zusätzliche sensor Topics* (mit Komma getrennt, Muster mit `+` / `#` erlaubt,
   z. B. `tele/tasmota/SENSOR, stat/bbqlight/+`). **Ein Konverter für ein nicht abonniertes Topic wird nie aufgerufen.**
2. Zu jeder Nachricht eines solchen Topics sucht homectld den ersten aktiven Konverter, dessen Topic passt. Das Topic eines
   Konverters darf die MQTT-Platzhalter `+` (genau eine Ebene) und `#` (der Rest, nur als letzte Ebene) enthalten,
   z. B. `stat/bbqlight/POWER`, `tele/+/SENSOR` oder `stat/bbqlight/#`. Passen mehrere, gewinnt der mit der höheren
   *Priorität*, bei gleicher Priorität das genauere Topic: ohne Platzhalter vor mit, mehr feste Ebenen zuerst, `+` vor `#`.
   Die Liste auf der Setup-Seite zeigt die Konverter in dieser Reihenfolge.
3. Gibt es einen, wird sein Skript aufgerufen (als root) - direkt, nicht über eine Shell. Topic und Nachricht werden
   unverändert übergeben und können keine Befehle einschleusen. Es gilt seine `#!`-Zeile (ohne eine läuft es mit
   `/bin/sh`). Argumente:
   - `$1` die MQTT-URL, an die zu senden ist (`mqtt://<broker>/homectld2mqtt/scripts`)
   - `$2` das Topic
   - `$3` die Nachricht (wie empfangen, z. B. `ON` oder ein JSON)
   - `$4` der wievielte Aufruf dieses Konverters für dieses Topic es seit dem Start von homectld ist (1 beim ersten Aufruf,
     z. B. um die Nachricht mit `"action": "init"` einmalig zu senden - auf den ersten folgt ein normaler Aufruf mit 2)
   - das Skript darf höchstens 10 Sekunden laufen, ein Fehler (Exit-Code ungleich 0) wird mit seiner Ausgabe geloggt
4. Das Skript sendet pro Sensor eine Nachricht an `$1`, z. B. mit `mosquitto_pub -L $1 -m '<json>'`, homectld übernimmt sie
   wie die Nachrichten seiner eigenen MQTT-Sensoren, siehe [Eigene Sensoren](own-sensors.md).

Ohne Konverter muss die Nachricht schon im Format von homectld sein, sonst steht im Log `Can't parse json` bzw.
`Missing 'type'`.

<a id="kinds-of-converters"></a>
### Arten von Konvertern

| Art | Bedeutung |
|------|---------|
| Script | wandelt die Nachrichten des Topics / der Topics um |
| Alias | verwendet das Skript eines anderen Konverters, z. B. `stat/bbqlight/POWER1` mit dem Skript von `stat/bbqlight/POWER` (oft ist ein Platzhalter der einfachere Weg), das Skript bekommt das Topic als `$2` |
| Skip | die Nachrichten des Topics werden verworfen, z. B. Antworten eines Geräts auf einem Topic, das über ein Muster abonniert ist (`stat/bbqlight/RESULT` durch `stat/bbqlight/+`) |

Ein Konverter lässt sich inaktiv setzen, dann wird er übersprungen (und der nächste passende genommen).

<a id="import-of-the-former-mqtt-d"></a>
### Import des früheren mqtt.d

Vor der Tabelle waren die Konverter Dateien in `/etc/homectld/mqtt.d` (`<Topic mit _ statt />.sh`, symbolische Links als
Alias, leere Dateien als Skip). Ist dieses Verzeichnis beim Start von homectld vorhanden, werden seine Dateien in die Tabelle
importiert und es wird in `mqtt.d.imported` umbenannt (der Import findet also nur einmal statt). Auf demselben Weg lassen
sich neue Skripte importieren, z. B. die Beispiele aus den Quellen: nach `/etc/homectld/mqtt.d` kopieren und homectld neu
starten. Ein Topic, das schon einen Konverter hat, wird nicht importiert.

Der Dateiname ist mehrdeutig (`tele_my_dev_SENSOR.sh` kann `tele/my_dev/SENSOR` sein). Zunächst gilt jedes `_` als `/`, die
erste Nachricht, deren Topic diesen Dateinamen ergibt, korrigiert es. Bis dahin markiert die Seite den Konverter mit einem ?,
das Speichern im Editor bestätigt das Topic, wie es ist.

<a id="message-to-homectld"></a>
### Nachricht an homectld

Das Skript sendet die Nachrichten aus [Eigene Sensoren](own-sensors.md#data-message), z. B.

```json
{ "type": "TASMOTA", "address": 1, "kind": "value", "title": "Actual Load", "unit": "W", "valid": true, "value": 473 }
```

Die Felder, die Regeln für Typ und Adresse (1-8 Buchstaben / Ziffern, kein Typ von homectld) und die Init-Nachricht mit dem
Befehls-Topic sind dort beschrieben. Besonderheiten bei den Konvertern: Die Init-Nachricht einmal beim ersten Aufruf senden
(`$4` = 1). An ein Befehls-Topic von TASMOTA (`cmnd/...`) sendet homectld einfach `ON` / `OFF` / `TOGGLE`.

Hilfreich sind `jq` (Werte aus dem JSON des Geräts holen) und `jo` (das JSON bauen), siehe die Beispiele in `etc/mqtt.d/` der
Quellen (`make install` installiert sie nicht, in den Editor der Seite kopieren oder importieren, siehe oben):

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

<a id="setup-page-mqtt-konverter"></a>
## Setup-Seite 'MQTT Konverter'

*Setup -> MQTT Konverter*, nur für Administratoren (das prüft auch der Daemon) - die Skripte laufen als **root**, wer die
Admin-Anmeldung des WEBIF hat, kann jeden Befehl auf dem Server ausführen.

- **Konverter** (links): alle Konverter mit Topic und Art in der Reihenfolge, in der sie geprüft werden, ⚠ wenn das Topic
  nicht abonniert ist, inaktive blass
- **Empfangene Topics ohne Konverter** (darunter): die seit dem Start von homectld über die abonnierten Topics empfangenen,
  die keinen Konverter haben, ✓ = homectld versteht die Nachricht selbst (JSON mit `type`), ? = braucht vermutlich einen
  Konverter. Ein Klick legt einen dafür an
- **Editor**: Topic (bei Bedarf mit `+` / `#`), darunter, über welches Abonnement es empfangen wird, oder eine Warnung, wenn
  es nicht abonniert ist, und bei einem Platzhalter, welche empfangenen Topics er bekommt bzw. welche an andere Konverter
  gehen. Titel (optional), Art (Script, Alias, Skip), Priorität und aktiv. Das Skript mit Syntax-Hervorhebung (Strg-S
  speichert), ein neues beginnt mit einer Vorlage. Das Testtopic (das Topic selbst oder ein passendes empfangenes) und
  seine letzte Nachricht
- **Knöpfe**: *Speichern*, *Duplizieren* (dasselbe für ein anderes Topic), *Alias anlegen* (ein anderes Topic mit diesem
  Skript), *Löschen* (ein Skript mit Aliasen lässt sich nicht löschen oder in Alias / Skip ändern, zuerst die Aliase)
- nach dem Speichern eines Skripts ist sein nächster Aufruf wieder der erste (`$4` = 1), es sendet also seine Init-Nachricht
  erneut

### Test

*Testen* führt das Skript **aus dem Editor** (auch nicht gespeicherte Änderungen) mit der *Testnachricht* aus und zeigt, was
es an homectld senden würde, ohne es zu senden. Die Testnachricht ist die zuletzt auf dem Topic empfangene (solange sie nicht
bearbeitet wurde, *Letzte Nachricht* nimmt sie wieder), gibt es keine, lässt sich dort eine beliebige Nachricht des Geräts
eingeben. Bei einem Topic mit Platzhaltern läuft der Test mit dem *Testtopic* als `$2`:

- das Skript läuft in `/var/cache/homectld/mqtttest`, im `PATH` steht ein Ersatz für `mosquitto_pub` an erster Stelle, der die
  Nachricht (`-m`) notiert, statt sie zu senden
- angezeigt werden die Nachrichten (formatiertes JSON), rot markiert, wenn es kein gültiges JSON ist oder `type`, `address`
  oder der Wert (`value` / `state` / `text`) fehlt, und die Ausgabe des Skripts (stdout / stderr, Exit-Code)
- er läuft als normaler Aufruf (`$4` = 2), die Init-Nachricht des ersten Aufrufs ist nicht zu sehen
- das Skript darf höchstens 5 Sekunden laufen
- **Hinweis:** Ein Skript, das `mosquitto_pub` mit vollem Pfad aufruft (`/usr/bin/mosquitto_pub`), sendet auch im Test
  wirklich, ebenso wirken andere Befehle (z. B. `curl` an das Gerät) - sie laufen, wie sie dastehen

[← Zurück zur Übersicht](README.md)
<!-- en: ec10c7f44000ba6f9f8f0f55f555e476b85f4263 -->
