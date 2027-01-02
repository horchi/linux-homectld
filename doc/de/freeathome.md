[← Zurück zur Übersicht](README.md) | [English](../freeathome.md)

<a id="freeathome"></a>
# free@home (Busch-Jaeger / ABB)

homectld verwendet die *free@home Local API* des System Access Point 2.0 (SysAP, Firmware 2.6 oder neuer): die
Konfiguration aller Geräte per REST, ihre Änderungen sofort über den Websocket des SysAP (kein Polling), die Befehle per
REST. Der SysAP bleibt die Zentrale, seine Schalter, Zeitprogramme, Szenen und Aktionen arbeiten wie bisher, homectld ist
ein weiterer Client (wie bei deCONZ). Kabelgebundene und Funkgeräte sind dabei gleich.

Angelernt und benannt werden die Geräte in der free@home App, homectld übernimmt sie.

<a id="sensor-types"></a>
## Sensortypen

| Typ | Inhalt |
|------|---------|
| `FHL` | Lichter: Schaltaktoren (auch Steckdosen), Dimmaktoren, Farbtemperatur (Helligkeit / Weiß) |
| `FHB` | Rollläden: Aktoren für Rollladen, Jalousie und Dachfenster (Position 0 = zu, 100 = offen wie bei HomeMatic) |
| `FHS` | Sensoren: Wandschalter (Tastenereignisse), Bewegungsmelder, Wetterstation (Helligkeit, Regen, Temperatur, Wind) |

Die Sensoren erscheinen unter *Setup -> IO Setup* in den Abschnitten *free@home Lampen*, *free@home Rollläden* und
*free@home Sensoren* und werden dort wie alle anderen aktiviert. Die Lichter, Rollläden und Sensoren sind Aktoren /
Quellen der Lichtregeln wie die von deCONZ und HomeMatic: Zeitsteuerung, Lichtregeln, Beschattung, Szenen, HASP Panel
(siehe [Licht- und Rollladensteuerung](lights.md)).

<a id="setup"></a>
## Einrichtung

1. Make-Schalter `FREEATHOME = 1` in `Make.user` (oder `make config`), `make install`: Nur dann gibt es die Einstellungen
   *free@home* und homectld verbindet sich mit dem SysAP
2. In der free@home App die Local API einschalten (*free@home Einstellungen -> Local API*), die App zeigt den Benutzer
   (ein erzeugter Name) und sein Passwort
3. WEBIF *Setup -> Konfiguration -> free@home*: *SysAP Adresse* (Host oder IP des SysAP, optional mit Port, https - mit
   `http://` davor ohne TLS), *Benutzer* und *Passwort* der Local API, dann homectld neu starten
   (`systemctl restart homectld`). Das Zertifikat des SysAP (selbst signiert) wird nicht geprüft.

Das Log zeigt die Verbindung: `FREEATHOME: Websocket at 'wss://192.168.1.50:443/fhapi/v1/api/ws'`, nach dem Verbinden
`FREEATHOME: SysAP '...' (<uuid>), 42 channels`. Gelesen wird die Konfiguration bei jedem Verbinden des Websockets und
wenn der SysAP neue / entfernte Geräte meldet. Die Adresse eines Kanals (Seriennummer des Geräts / Kanal) steht in der
Tabelle `fahchannels`.

<a id="lights"></a>
## Lichter

- Schalten, Helligkeit (Dimmaktoren, 1 - 100 %), die Farbtemperatur der Aktoren mit Farbtemperatur (der SysAP kennt
  0 - 100 %, homectld rechnet das in 2200 - 6500 K um)
- die Lichtregeln dimmen mit dem relativen Dimmen des Aktors (Taste halten / loslassen)
- keine Übergangszeit pro Befehl (in free@home ein Parameter des Aktors), die Befehle werden nicht geprüft / wiederholt
  (anders als bei deCONZ, der SysAP meldet zuverlässig)
- keine Farben (RGB-Aktoren: nur Helligkeit)

<a id="blinds"></a>
## Rollläden

Position, Stopp während der Fahrt (ein Klick auf einen fahrenden Rollladen hält ihn an), die Fahrtrichtung kommt vom SysAP.
free@home zählt die Position andersherum (0 = offen), homectld rechnet sie um.

<a id="sensors"></a>
## Sensoren

- Wandschalter (Schalt- / Dimmsensor, Einheit `btn`): die Tastenereignisse wie bei deCONZ für die Lichtregeln -
  kurz *an* `1002`, kurz *aus* `2002`, lang *hoch* `1001` / loslassen `1003`, lang *runter* `2001` / loslassen `2003`.
  Ein Wandschalter, der in free@home mit einem Aktor verknüpft ist, schaltet ihn in jedem Fall (das macht der SysAP), eine
  Regel kommt hinzu.
- Bewegungsmelder: Bewegung (Einheit `mov`), für die Lichtregeln
- Wetterstation: Helligkeit `lx`, Regenalarm, Außentemperatur `°C`, Windgeschwindigkeit `m/s`

Nach dem (Wieder-)Verbinden sendet der SysAP alle Datenpunkte noch einmal (etwa 60 s lang), sie aktualisieren die Sensoren,
gelten aber nicht als Ereignisse für die Lichtregeln.

[← Zurück zur Übersicht](README.md)
<!-- en: 8fc57651a0449f99b6444349104f8b00edccbc5e -->
