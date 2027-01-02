[← Zurück zur Übersicht](README.md) | [English](../widget-defaults.md)

<a id="widget-defaults"></a>
# Widget-Vorgaben

Bringt ein Sensor keine eigenen Widget-Einstellungen mit, nimmt homectld die Vorgaben für ein neues Widget (Widget-Typ,
Skala, Peak, Farben, Symbole) aus zwei JSON-Dateien in `/etc/homectld`. Sie legen auch Titel und Symbol der Sensorgruppen
(Wertetypen) fest, die das WEBIF anzeigt (Liste, IO Setup, Alarme).

| Datei | Inhalt |
|------|---------|
| `widgetDefaults.json` | wird mit homectld geliefert und **bei jeder Installation ersetzt** - nicht bearbeiten |
| `widgetDefaults-usr.json` | die eigenen Regeln, wird nur (leer) installiert, wenn sie fehlt, und **nie überschrieben** |

Die Regeln der User-Datei haben Vorrang vor den gelieferten. Gelesen werden die Dateien beim Start von homectld, nach einer
Änderung also neu starten (`systemctl restart homectld`). Fehler (ungültiges JSON, unbekannter Widget-Typ) stehen im Log.

Das sind nur die Vorgaben: Im WEBIF am Widget gemachte Einstellungen und der `PARAMETER` eines Sensors (z. B. von
Skript-Sensoren) haben Vorrang.

## Format

```json
{
  "default": { "widgettype": "Meter", "scalemin": 0, "scalemax": 45, "scalestep": 10, "showpeak": false,
               "color": "rgb(255, 255, 255)", "colorOn": "rgb(235, 197, 5)" },
  "unitWidgetTypes": { "°C": "MeterLevel", "txt": "Text", "*": "Meter" },
  "properties": [
    { "type": "DZS", "unit": "°C", "widgettype": "MeterLevel", "scalemax": 45, "scalestep": 10, "showpeak": true },
    { "type": "HMB", "unit": "*",  "widgettype": "SymbolValue", "color": "rgb(0 99 161)" }
  ],
  "symbols": [
    { "title": ["Pump"], "on": "img/icon/pump-on.gif", "off": "img/icon/pump-off.png" },
    { "type": ["TPMS"], "unit": ["bar"], "symbol": "mdi:mdi-car-tire-alert" }
  ],
  "valueTypes": [
    { "type": "^VA$", "title": "Messwerte",     "symbol": "mdi:mdi-chart-line" },
    { "type": "^DZS", "title": "DECONZ Sensoren", "symbol": "mdi:mdi-zigbee" }
  ]
}
```

### default

Gilt für einen Sensor, zu dem kein Eintrag in `properties` passt. `color` / `colorOn` sind auch die Farben aller Einträge in
`properties` ohne eigene.

### properties

Der erste passende Eintrag gewinnt:

| Element | Bedeutung |
|---------|---------|
| `type` | Sensortyp (genau, z. B. `DZS`, `SC`, `W1`) |
| `unit` | Einheit des Sensors, `*` = beliebig |
| `address` | optional, nur diese Adresse des Typs, fehlend = beliebig |
| `widgettype` | `Symbol`, `Chart`, `Text`, `Value`, `Gauge`, `Meter`, `MeterLevel`, `PlainText`, `Choice`, `SymbolValue`, `Spacer`, `Time`, `SymbolText`, `BarChart`, `SpecialSymbol`, `Level`, `Balance`, `Timer`, `HTML` - fehlend: nach der Einheit (`unitWidgetTypes`) |
| `scalemin` / `scalemax` / `scalestep` | Skala der Instrumente / Charts, fehlend = 0 |
| `showpeak` | den Spitzenwert anzeigen, fehlend = false |
| `color` / `colorOn` | fehlend = die aus `default` |

Die Reihenfolge zählt also: die Einträge eines Typs mit einer bestimmten Einheit vor seinem Eintrag mit `*`.

### unitWidgetTypes

Der Widget-Typ nach der Einheit, für Einträge ohne `widgettype`; `*` für alle anderen Einheiten.

### symbols

Das Symbol / Bild für aus (`symbol`, `imgoff`) und an (`symbolOn`, `imgon`). Die erste passende Regel gewinnt:

- `type`, `unit`: Liste von Sensortypen / Einheiten (genau), `title`: Liste von Teilen des Titels (Groß- / Kleinschreibung
  egal, z. B. passt `"Pump"` auch zu `Poolpumpe`)
- alle angegebenen Kriterien müssen passen, bei einer Liste genügt ein Eintrag, eine Regel ohne Kriterien passt immer
- `on` / `off`: ein Bild (`img/icon/...` aus htdocs) oder ein MDI-Symbol (`mdi:mdi-...`), `symbol` für beide

### valueTypes

Titel und Symbol der Sensorgruppen: Die Sensoren sind nach ihrem Typ gruppiert (z. B. `DZS`, `W1`, `VA`), der erste Eintrag,
dessen `type` (ein regulärer Ausdruck) zum Sensortyp passt, gewinnt. Mehrere Typen können denselben Titel haben, sie werden
dann als eine Gruppe angezeigt (z. B. `^DO` und `^MCPO` als 'Digitale Ausgänge'). Ein Typ, zu dem kein Eintrag passt, erscheint
mit dem Typ als Titel und ohne Symbol.

<a id="user-file"></a>
## User-Datei

`widgetDefaults-usr.json` hat dasselbe Format, alle Elemente sind optional:

- `properties`, `symbols` und `valueTypes` werden **vor** den gelieferten geprüft, ein Eintrag für denselben Typ / dieselbe
  Einheit ersetzt den gelieferten
- die Elemente von `default` und `unitWidgetTypes` ersetzen die gelieferten (die anderen bleiben)

Beispiel: Raumtemperaturen von deCONZ als Value, ein eigenes Symbol für die Heizung, eine andere Vorgabefarbe, ein eigener
Titel für die Gruppe der deCONZ-Sensoren:

```json
{
  "default": { "colorOn": "rgb(80, 200, 120)" },
  "properties": [
    { "type": "DZS", "unit": "°C", "widgettype": "Value", "showpeak": true }
  ],
  "symbols": [
    { "title": ["Heizung", "Heating"], "symbol": "mdi:mdi-radiator" }
  ],
  "valueTypes": [
    { "type": "^DZS", "title": "Zigbee Sensoren", "symbol": "mdi:mdi-zigbee" }
  ]
}
```

Eine Regel in `symbols` ohne Kriterien passt in der User-Datei zu allen Sensoren, dann wird keine der gelieferten Symbolregeln
mehr verwendet.

[← Zurück zur Übersicht](README.md)
<!-- en: f33398d0f6832e4f0c1548b9f52eaa73550d7aba -->
