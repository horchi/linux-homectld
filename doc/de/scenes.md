[← Zurück zur Übersicht](README.md) | [English](../scenes.md)

<a id="scenes"></a>
# Szenen

Eine Szene ist eine Liste von Schritten, die homectld nacheinander ausführt - zum Beispiel eine Multimedia-Automation:
Receiver und Fernseher einschalten, warten, bis der Fernseher bereit ist, App und Eingang wählen, die Lautstärke setzen, das
Licht dimmen. Szenen sind Sensoren vom Typ **SCN** und erscheinen auf dem Dashboard wie jeder andere Aktor.

<a id="create-and-edit-a-scene"></a>
## Eine Szene anlegen und bearbeiten

1. *Setup -> IO Setup*, Seite **Szenen**: `+` legt eine neue Szene an (`SCN:0x02`, ...), wie die anderen Sensoren aktivieren.
2. Das Zahnrad öffnet den Dialog der Szene. Jeder Schritt hat eine Aktion und darunter optional eine Bedingung und einen Text.
   `+` unter dem letzten Schritt fügt einen hinzu, die Pfeile verschieben einen Schritt, der Papierkorb löscht ihn.
3. **Speichern** speichert die Schritte. **Speichern und Testen** speichert und startet die Szene (der Dialog bleibt offen).
   Da der Start ein Umschalten ist, bricht es eine schon laufende Szene ab.
   Während die Szene läuft (und danach), zeigt der Dialog über den Schritten ihren Zustand: Der laufende Schritt ist blau
   umrandet, ein fehlgeschlagener (Fehler, Timeout, unbekannter Sensor, nicht erlaubter Befehl) rot mit der Meldung darunter,
   ein fehlgeschlagener, nach dem es weiterging (*weitermachen*), orange.
4. Gestartet wird die Szene auf dem Dashboard mit einem **Symbol**-Widget für den Sensor `SCN:0x..`.

**JSON** zeigt die Schritte als Text (siehe unten) - für Schritte, die sich in der Liste nicht bearbeiten lassen, z. B. die
Farbe eines Lichts.

<a id="running-a-scene"></a>
## Ablauf einer Szene

- Ein Klick auf das Symbol startet die Szene, ein **Klick auf eine laufende Szene bricht sie ab**.
- Während sie läuft, ist das Widget ausgegraut (wie bei einem Skript) und der Text des Sensors zeigt den Fortschritt
  (`Schritt 3/7: warte auf Samsung TV`). Am Ende lautet der Text `fertig`, `abgebrochen`, `Timeout bei Schritt n: ...` oder
  er nennt den Fehler. Der Zustand des Sensors ist 1, solange die Szene läuft.
- Szenen laufen parallel, aber jede nur einmal (eine laufende Szene startet nicht ein zweites Mal).
- Die Schritte führt der Daemon aus, ohne dabei zu blockieren. Ein Neustart von homectld bricht die laufenden Szenen ab, sie
  werden nicht fortgesetzt.

<a id="steps"></a>
## Schritte

| Aktion | Parameter | Bedeutung |
|--------|------------|---------|
| **Setzen** (`set`) | Sensor, Wert | setzt den Sensor - siehe unten |
| **Warten** (`wait`) | Sekunden | Pause |
| **Warten bis** (`waitfor`) | Bedingung, Timeout, *bei Timeout weitermachen* | wartet, bis die Bedingung erfüllt ist; nach dem Timeout (Vorgabe 30 s) wird die Szene abgebrochen oder geht weiter, wenn *weitermachen* gesetzt ist |
| **Beenden** (`stop`) | - | beendet die Szene (sinnvoll mit einer Bedingung: *nur wenn ...*) |
| **Springe zu** (`goto`) | Nummer des Schritts | macht mit diesem Schritt weiter, nur vorwärts (ein späterer Schritt); mit *nur wenn ...* eine Verzweigung. Beim Verschieben von Schritten wird die Nummer nicht angepasst |
| **Szene** (`scene`) | Szene, *starten* / *abbrechen* | startet eine andere Szene oder bricht sie ab |
| **Befehl** (`shell`) | Befehlszeile | startet ein Programm aus der Whitelist im Hintergrund (z. B. `/usr/sbin/etherwake -i eno1 12:34:56:78:9a:bc`), die Szene geht sofort weiter; die Ausgabe steht im Journal (Timeout 15 s) - siehe *Befehle* unten |

**Wert von `set`:**

| Wert | Wirkung |
|-------|--------|
| *umschalten* | schaltet um |
| *an* / *aus* | schaltet den Zustand ein / aus |
| Zahl | Stufe: Helligkeit, Position, Lautstärke, ... |
| Text (Liste der Auswahlwerte, wenn der Sensor welche hat) | Auswahl: Eingang des Receivers, App des Fernsehers, ... |

**Bedingung** (*nur wenn* eines Schritts und die Bedingung von *Warten bis*): Sensor, Operator (`==  !=  <  >  <=  >=`) und
Wert (*an* / *aus*, Zahl oder Text). Ein Schritt, dessen Bedingung nicht erfüllt ist, wird übersprungen.
*an* heißt: Der Zustand eines Status-Sensors ist gesetzt, sonst der Wert ungleich 0. Ein Text wird mit dem Text des Sensors
verglichen (Groß- / Kleinschreibung egal).

Beispiel - Filmabend (die Sensoren werden im Dialog ausgewählt):

1. Setzen: Denon Power, *an* - nur wenn Denon Power *aus*
2. Setzen: Samsung TV Power, *an* - nur wenn Samsung TV Power *aus*
3. Warten bis: Samsung TV Power == *an*, max. 60 s
4. Setzen: Samsung TV App, `Netflix`
5. Warten: 2 s
6. Setzen: Denon Quelle, `TV`
7. Setzen: Licht, 10

Beispiel - ein Symbol für an und aus (*Springe zu* als Verzweigung): Ist etwas an, wird alles ausgeschaltet, sonst ein:

1. Springe zu: 7 - nur wenn Denon Power *an*
2. Springe zu: 7 - nur wenn Samsung TV Power *an*
3. Setzen: Denon Power, *an*
4. Setzen: Samsung TV Power, *an*
5. Warten bis: Samsung TV Power == *an*, max. 30 s
6. Beenden
7. Setzen: Denon Power, *aus*
8. Setzen: Samsung TV Power, *aus*

<a id="stored-format"></a>
## Gespeichertes Format

Die Schritte stehen als JSON in den Einstellungen des Sensors (*JSON* im Dialog zeigt dasselbe):

```json
{ "steps": [
    { "do": "set",     "key": "DENON:0x01", "value": true, "if": { "key": "DENON:0x01", "op": "==", "value": false } },
    { "do": "set",     "key": "SAMTV:0x04", "value": "Netflix" },
    { "do": "wait",    "sec": 2.5 },
    { "do": "waitfor", "key": "SAMTV:0x01", "op": "==", "value": true, "timeout": 60, "continue": false },
    { "do": "set",     "key": "DZL:0x03", "action": "color", "hue": 40, "saturation": 80, "bri": 60 },
    { "do": "scene",   "id": 2, "mode": "start", "title": "Licht aus" },
    { "do": "stop" }
] }
```

| Feld | Bedeutung |
|-------|---------|
| `do` | `set`, `wait`, `waitfor`, `stop`, `goto`, `scene`, `shell` |
| `key` | Sensor als `<type>:<address>` (`SAMTV:0x04`) |
| `value` | `set`: fehlend oder `"toggle"` schaltet um, `true` / `false` (oder `"on"` / `"off"`) der Zustand, Zahl eine Stufe, Text eine Auswahl; Bedingung: bool, Zahl oder Text |
| `action` | `set`: `"color"` (`hue` 0-360, `saturation`, `bri` in %) oder `"ct"` (`ct` in Mired, `bri`) für Farblichter |
| `continue` | `set`: Ein fehlschlagender Schritt (z. B. unbekannter Sensor) bricht die Szene nicht ab; `waitfor`: nach dem Timeout weitermachen |
| `sec` | `wait`: Sekunden |
| `step` | `goto`: Nummer des Schritts, mit dem es weitergeht (1 = erster), nur ein späterer |
| `op`, `value`, `timeout` | `waitfor`: Bedingung und Timeout in Sekunden (Vorgabe 30) |
| `cmd` | `shell`: Befehlszeile, das Programm mit absolutem Pfad und die Argumente |
| `id`, `mode` | `scene`: Adresse des `SCN`-Sensors, `"start"` (Vorgabe) oder `"stop"` |
| `if` | `{ "key", "op", "value" }` - der Schritt wird nur ausgeführt, wenn die Bedingung erfüllt ist; optional `"field"`: `value`, `state` oder `text` (Vorgabe: text bei einem Text, bei Status-Sensoren state, sonst value) |
| `title` | Text für den Statustext der Szene (Vorgabe: `setze <sensor>`, `warte auf <sensor>`) |

Sensoren mit einem MQTT Befehls-Topic (z. B. `DENON`, `SAMTV`, `BBQ`) bekommen den Befehl wie bei einem Klick auf ihr Widget,
alle anderen werden wie durch das Widget geschaltet (`DO`, `GPIO`, `SC`, `DZL`, `DZLG`, `HMB`). Ein Text als Wert geht nur bei
Sensoren mit Befehls-Topic.

<a id="commands-shell"></a>
## Befehle (`shell`)

Ausführen lassen sich nur Programme, die der Administrator erlaubt hat. Die Liste ist eine Datei, die das WEB Interface nicht
ändern kann, `/etc/homectld/scene-commands-whitelist.conf` (JSON, die Programme mit absolutem Pfad):

```json
[ "/usr/sbin/etherwake", "/usr/bin/ping" ]
```

- Der Befehl läuft **nicht über eine Shell**: Die Zeile wird in Argumente zerlegt (`'...'` und `"..."` fassen Wörter
  zusammen), Pipes, `;`, `&&`, `$(...)`, `*` und Umleitungen haben keine Wirkung, sie werden als normaler Text übergeben.
- Das Programm muss mit absolutem Pfad geschrieben sein und genau so in der Liste stehen. Ohne die Datei (oder wenn sie kein
  gültiges JSON enthält) werden alle `shell`-Schritte abgewiesen, die Szene bricht mit dem Grund im Text ab (außer
  `continue` ist gesetzt).
- Die Datei wird bei jedem `shell`-Schritt gelesen, eine Änderung wirkt sofort.
- Die Argumente sind frei. Deshalb **keine** Programme eintragen, die über ihre Argumente andere Programme starten oder Dateien
  schreiben, z. B. Shells, Interpreter (`python`, `perl`, `awk`), `env`, `xargs`, `find`, `tee`, `dd`, `curl` oder `ssh`.
- Der Befehl blockiert die Szene nicht, und sein Exit-Code bricht sie nicht ab (einer ungleich 0 wird geloggt). Ob er gewirkt
  hat, zeigt ein anschließendes *Warten bis* auf einen Sensor (z. B. Power des Fernsehers nach einem Wake-on-LAN).
- Befehle laufen unter dem Benutzer von homectld.

<a id="notes"></a>
## Hinweise

- *Setzen* sendet nur den Befehl und wartet nicht auf das Gerät. Hängt der nächste Schritt davon ab, statt einer festen Pause
  *Warten bis* verwenden (das Gerät muss seinen Zustand melden, wie es die Sensoren von `denon` und `samsungtv` tun).
- Ein ungültiger Sensor (z. B. meldet ein ausgeschalteter Fernseher nur Power) erfüllt eine Bedingung nie.
- Neue Szenen bekommen das Recht *Steuern* (nötig für den Klick auf das Widget). Eine mit einer älteren Version angelegte Szene
  hat in der Tabelle `valuefacts` das Recht 0: `update valuefacts set rights = 2 where type = 'SCN';` und homectld neu
  starten.
- Die Meldungen der Szenen stehen im Journal: `journalctl -u homectld | grep Scene`.

[← Zurück zur Übersicht](README.md)
<!-- en: 74662730eb9e72debacd6a6f4b3279de1080d841 -->
