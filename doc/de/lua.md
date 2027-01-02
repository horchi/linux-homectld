[← Zurück zur Übersicht](README.md) | [English](../lua.md)

<a id="lua-interface"></a>
# Lua-Schnittstelle

In homectld ist Lua 5.3 eingebaut, damit lassen sich Werte berechnen und digitale Ausgänge steuern, direkt im Daemon und ohne
externen Prozess.

<a id="where-scripts-are-used"></a>
## Wo Skripte verwendet werden

| Sensortyp | Zweck |
|-------------|---------|
| **CV** (Calculated Value) | aus einem oder mehreren anderen Sensoren eine Zahl, einen Zustand (boolean) oder einen Text berechnen |
| **DO** (Digital Output, Modus Auto) | automatisch entscheiden, ob ein Ausgang an oder aus sein soll |

Eingegeben werden die Skripte im WEB Interface in den Einstellungen des Sensors (Setup → IO Setup → Sensor bearbeiten).

<a id="when-a-script-is-called"></a>
## Wann ein Skript aufgerufen wird

Ein Skript wird ausgeführt, wenn **mindestens ein mit `watch()` angemeldeter Sensor seinen Wert geändert hat** (seit dem
letzten Lauf des Skripts) oder wenn das mit `every(seconds)` gewünschte Intervall abgelaufen ist.

Der allererste Lauf (beim Start und nach dem Speichern des Skripts) findet immer statt, um die Aufrufe von `watch()` und
`every()` einzusammeln. Danach startet der Daemon das Skript nur noch, wenn einer davon fällig ist. Ein Skript ohne
`watch()` und ohne `every()` läuft alle 60 Sekunden. Ein Skript mit `watch()` läuft nur bei Änderungen der angemeldeten
Sensoren. Hängt es auch vom Verstreichen der Zeit ab (Haltezeiten, Timeouts, Laufzeitzähler), braucht es zusätzlich ein
`every()`.

Das Ergebnis eines **CV**-Skripts bleibt gültig, solange alle angemeldeten Sensoren gültig sind, auch wenn das Skript nicht
läuft, weil sich nichts geändert hat. Ein Skript, das `nil` geliefert hat, läuft nach 60 Sekunden erneut.

<a id="available-globals"></a>
## Verfügbare globale Namen

<a id="sensors-the-sensor-map"></a>
### `sensors` — die Tabelle der Sensoren

Alle bekannten Sensoren stehen als verschachtelte Tabelle bereit:

```lua
sensors["TYPE"][address]
```

`TYPE` ist der Typ des Sensors als Text (z. B. `"AI"`, `"DI"`, `"DO"`, `"CV"`, `"OW"`, `"WEA"`, …).
`address` ist die numerische Adresse des Sensors — sie lässt sich **dezimal** oder **hexadezimal** schreiben:

```lua
sensors["AI"][1]       -- decimal address 1
sensors["DO"][0x02]    -- hex address 2  (both forms are equivalent)
```

<a id="fields-of-a-sensor-entry"></a>
#### Felder eines Sensors

| Feld | Typ | Beschreibung |
|-------|------|-------------|
| `value` | number | Messwert als Zahl |
| `state` | boolean | Zustand (bei Sensoren der Art status und digitalen Ausgängen) |
| `text` | string | Textwert |
| `kind` | string | `"value"`, `"status"`, `"text"` oder `"trigger"` |
| `last` | integer | Unix-Zeitstempel der letzten empfangenen Aktualisierung |
| `changedAt` | integer | Unix-Zeitstempel der letzten tatsächlichen Änderung des Werts |
| `name` | string | interner Name |
| `title` | string | angezeigter Titel |
| `unit` | string | Einheit (z. B. `"°C"`, `"V"`, `"%"`) |
| `valid` | boolean | `true`, wenn der Sensor mindestens einen gültigen Wert geliefert hat |

Alle Felder sind **nur lesbar** — das Skript kann die Daten der Sensoren nicht direkt ändern.

<a id="watch-type-address-run-on-change"></a>
### `watch(type, address)` — Lauf bei Änderung

Meldet einen Sensor an, von dem das Skript abhängt. Das Skript läuft erneut, sobald sich dieser Sensor seit dem letzten Lauf
geändert hat (innerhalb von 0,5 s, GPIO-Eingänge sofort beim Lesen).

```lua
watch("GPIO", 0x0c)
```

<a id="every-seconds-run-periodically"></a>
### `every(seconds)` — regelmäßiger Lauf

Wünscht einen Lauf im angegebenen Intervall, zusätzlich zu den Läufen durch `watch()`. Nützlich für Skripte, die Zeiten
aufsummieren oder etwas regelmäßig abfragen. Die Auflösung ist eine Sekunde, der tatsächliche Aufruf folgt innerhalb von
0,5 s nach Ablauf des Intervalls.

```lua
every(10)         -- run at least every 10 seconds
```

### `tell(level, message)` — Logging

Schreibt eine Meldung ins Log von homectld. `level` ist eine der vordefinierten Konstanten:

| Konstante | wann sichtbar |
|----------|-------------|
| `eloAlways` | immer |
| `eloInfo` | mit dem Log-Level Info |
| `eloLua` | mit dem Log-Level Lua |
| `eloDebug` | mit dem Log-Level Debug |

Die Formatierung macht Lua selbst mit `string.format`:

```lua
tell(eloLua, "temperature is " .. sensors["AI"][1].value)
tell(eloAlways, string.format("value out of range: %.2f", sensors["AI"][1].value))
```

### `signal` — boolean

`true`, wenn das Skript durch ein ausdrückliches Signal / Ereignis ausgelöst wurde, `false` bei der normalen zyklischen
Auswertung.

<a id="return-value"></a>
## Rückgabewert

Das Skript muss mit `return` einen Wert liefern. Dessen Typ bestimmt, was in den CV-Sensor geschrieben wird:

| Typ in Lua | Wirkung auf den Sensor |
|-----------------|----------------------|
| `number` (integer) | das Feld `value` wird als Ganzzahl gesetzt |
| `number` (float) | das Feld `value` wird als Kommazahl gesetzt |
| `boolean` | das Feld `state` wird gesetzt |
| `string` | das Feld `text` wird gesetzt |
| kein return / `nil` | es wird nichts geschrieben (Warnung im Log) |

<a id="examples"></a>
## Beispiele

<a id="average-of-two-analog-inputs"></a>
### Mittelwert zweier analoger Eingänge

```lua
watch("AI", 1)
watch("AI", 2)

local a = sensors["AI"][1]
local b = sensors["AI"][2]

if not a.valid or not b.valid then
    return 0.0
end

return (a.value + b.value) / 2.0
```

<a id="digital-output-turn-on-when-temperature-is-above-threshold"></a>
### Digitaler Ausgang: einschalten, wenn die Temperatur über der Schwelle liegt

```lua
watch("AI", 0x01)

local temp = sensors["AI"][0x01]

if not temp.valid then
    return false
end

return temp.value > 25.0   -- true = ON, false = OFF
```

<a id="combine-state-and-value-into-a-status-text"></a>
### Zustand und Wert zu einem Statustext verbinden

```lua
watch("DO", 1)
watch("AI", 3)

local pump = sensors["DO"][1]
local flow = sensors["AI"][3]

if pump.state then
    return string.format("running, flow %.1f l/min", flow.value)
else
    return "stopped"
end
```

<a id="react-to-a-signal-event"></a>
### Auf ein Signal reagieren

```lua
watch("AI", 1)

if signal then
    return sensors["AI"][1].value * 2.0
end

return sensors["AI"][1].value
```

<a id="tips"></a>
## Tipps

- `watch()` immer für jeden Sensor aufrufen, den das Skript liest — nur angemeldete Sensoren lösen eine neue Auswertung aus.
- Vor dem Zugriff auf `sensor.value` oder `sensor.state` mit `sensor.valid` prüfen, ob der Wert gültig ist, das vermeidet
  veraltete Daten beim Start.
- Die Adresse lässt sich in `watch()` und in `sensors[...]` dezimal (`1`) und hexadezimal (`0x01`) angeben.
- Die Standardbibliotheken von Lua (`math`, `string`, `table`, `os`, …) stehen zur Verfügung.

[← Zurück zur Übersicht](README.md)
<!-- en: a49d834a74980ba963d975f5ccddb7c93ec86acd -->
