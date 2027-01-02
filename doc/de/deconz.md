[← Zurück zur Übersicht](README.md) | [English](../deconz.md)

<a id="deconz"></a>
# deCONZ (Zigbee)

homectld verwendet [deCONZ](https://www.dresden-elektronik.de/funk/software/deconz.html) von dresden elektronik als
Zigbee-Gateway, z. B. mit einem ConBee- oder RaspBee-Stick. Angelernt, umbenannt und entfernt werden die Geräte auf der
WEBIF-Seite *Setup -> Zigbee* (oder in *Phoscon*, der Web-App von deCONZ). homectld übernimmt sie über die REST API und
bekommt ihre Änderungen sofort über den Websocket von deCONZ (kein Polling).

<a id="sensor-types"></a>
## Sensortypen

| Typ | Inhalt |
|------|---------|
| `DZL` | Lichter (an / aus, dimmbar, Farbe, Farbtemperatur) und schaltbare Steckdosen |
| `DZLG` | Gruppen von Lichtern (die Gruppen aus Phoscon) |
| `DZS` | Sensoren: Schalter (Tastenereignisse), Bewegungsmelder, Temperatur, Feuchte, Luftdruck, Helligkeit |

Die Sensoren erscheinen unter *Setup -> IO Setup* in den Abschnitten *DECONZ Lampen*, *DECONZ Lampen Gruppe* und
*DECONZ Sensoren* und werden dort wie alle anderen aktiviert.

<a id="setup"></a>
## Einrichtung

0. Make-Schalter `DECONZ = 1` in `Make.user` (oder `make config`), `make install`: Nur dann gibt es die Einstellungen
   *DECONZ* und die Setup-Seite *Zigbee*, homectld verbindet sich mit deCONZ und die Typen `DZL`, `DZLG` und `DZS` sind
   Lichter / Quellen der Lichtregeln
1. deCONZ installieren und starten (Paket oder Docker-Container).
   Für den Stick den Pfad unter `/dev/serial/by-id/` nehmen, er ändert sich nicht durch andere USB-Geräte.
2. WEBIF *Setup -> Konfiguration -> DECONZ*: *deCONZ HTTP URL* auf Host und Port der REST API von deCONZ setzen,
   z. B. `192.168.1.101:8081` (ein `http://` davor wird ignoriert), *deCONZ API key* leer lassen
3. In Phoscon das Gateway für Apps entsperren (*Einstellungen -> Gateway -> Erweitert -> App verbinden*) und innerhalb der
   60 Sekunden auf der Seite *Setup -> Zigbee* den Knopf *API-Key holen* drücken (oder in dieser Zeit homectld neu
   starten: `systemctl restart homectld`). homectld registriert sich, speichert den Schlüssel als *deCONZ API key*, liest
   alle Geräte und verbindet sich mit dem Websocket. Ohne das Entsperren zeigt die Seite bzw. das Log den Fehler von deCONZ
   (`link button not pressed`). *Neu registrieren* holt auf demselben Weg einen neuen Schlüssel (z. B. wenn deCONZ ihn
   verloren hat).
4. Die Geräte auf der Seite *Setup -> Zigbee* (siehe unten) oder in Phoscon anlernen. Die Sensoren der in Phoscon
   angelernten Geräte unter *Setup -> IO Setup* aktivieren

Die Ereignisse (Tasten, Bewegung, Werte, anderswo geschaltete Lichter) kommen über den Websocket von deCONZ. Er läuft auf
dem Host der *deCONZ HTTP URL*, den Port meldet deCONZ selbst (`websocketport` in seiner Konfiguration, eingestellt in
deCONZ bzw. seinem Docker-Container), lässt er sich nicht abfragen, gilt 443. Das Log zeigt ihn beim Start:
`DECONZ: Websocket at '192.168.1.101:443'`.

Vergisst deCONZ den API Key nach einem Neustart (er steht nicht in seiner Datenbank), lässt er sich dort von Hand eintragen:
```
sqlite3 zll.db
  insert into auth (apikey,createdate,lastusedate,devicetype,useragent)
     values('<key>','2021-12-25T07:23:29','2021-12-25T07:23:29','homectld','homectld');
```

Docker: den Container ordentlich stoppen, bevor er entfernt / neu angelegt wird, deCONZ speichert seine Datenbank bei
SIGTERM:
```
docker stop -t 60 deconz
docker rm deconz
```
Ein `docker rm -f` allein beendet deCONZ sofort, alles seit dem letzten Speichern Geänderte ist verloren. Nach dem Start
meldet deCONZ dann wieder alte Werte der Sensoren (z. B. die Temperatur von vor Tagen mit ihrem alten `lastupdated`), bis
sich der jeweilige Sensor das nächste Mal meldet, und homectld übernimmt diese alten Werte beim Verbinden.

<a id="setup-page-zigbee"></a>
## Setup-Seite 'Zigbee'

*Setup -> Zigbee* (nur für Administratoren, vorhanden, wenn die *deCONZ HTTP URL* gesetzt ist):

- **Gateway**: URL, Zustand des Websockets, Name, Version von deCONZ und der Firmware des Sticks, Kanal und PAN ID des
  Zigbee-Netzes, der API Key (*API-Key holen* / *Neu registrieren*, siehe oben)
- **Anlernen**: *Suche starten* öffnet das Zigbee-Netz für neue Lichter und Sensoren (wie die Suche in Phoscon, die Dauer
  legt deCONZ fest, mit Countdown, *Suche beenden* schließt es sofort). Dann das Gerät in den Anlernmodus bringen.
  Ein neues Gerät erscheint sofort (Websocket-Ereignis `added` von deCONZ, während der Suche werden zusätzlich alle 5 s
  `lights/new` und `sensors/new` geprüft). Es steht als *neu* markiert oben in der Liste (ebenso ein Gerät, das homectld
  auf anderem Weg in den letzten 5 Minuten zum ersten Mal gesehen hat, z. B. in Phoscon angelernt oder 60 s nach einem
  Neustart von deCONZ übernommen), und seine Sensoren sind in homectld sofort aktiv (in Phoscon angelernte Geräte kommen
  auf demselben Weg an, aber wie bisher inaktiv)
- **Geräte**: alle Geräte von deCONZ, zusammengefasst nach ihrer MAC, mit Hersteller, Modell, Softwareversion,
  Erreichbarkeit, Batterie und 'zuletzt gesehen'. Pro Ressource des Geräts (z. B. Temperatur, Feuchte und Luftdruck eines
  Aqara-Sensors) die Art, der Name bei deCONZ (änderbar, Enter / Verlassen des Feldes speichert ihn bei deCONZ, höchstens
  32 Zeichen, homectld übernimmt den neuen Namen), der Sensor von homectld (`DZS:0x12`) mit *aktiv* und seinem eigenen
  Titel sowie der aktuelle Wert. Der Filter durchsucht Namen, Titel, Modelle und MACs
- **Entfernen** (*Entfernen*): löscht alle Ressourcen des Geräts bei deCONZ und deren Sensoren in homectld (valuefact; die
  aufgezeichneten Werte bleiben, Dashboards, Regeln und Lua-Skripte, die sie verwenden, sind von Hand anzupassen). Ein
  Licht kann zusätzlich das Netz verlassen und auf Werkseinstellungen zurückgesetzt werden (Option im Dialog).
  Ein in Phoscon gelöschtes Gerät behält seinen Sensor in homectld (bei Bedarf im Sensor Setup löschen)

<a id="devices"></a>
## Geräte

- bei jedem Start von homectld und jedem (Wieder-)Verbinden des Websockets werden alle Lichter, Gruppen und Sensoren von
  deCONZ gelesen. Neue Geräte werden angelegt (auch sofort durch das Ereignis `added` von deCONZ), der Name aus Phoscon wird
  jedes Mal übernommen (ein umbenanntes Gerät bekommt seinen neuen Namen, ein eigener Titel aus dem Sensor Setup bleibt)
- interne Ressourcen von deCONZ werden ausgelassen: *Daylight*, *CLIPDaylightOffset* (Tagesabschnitte von Phoscon) und
  *Configuration tool* (der Koordinator selbst)
- der Info-Dialog des Dashboards (Klick auf den Titel des Widgets) und der Knopf *Info* im Sensor Setup zeigen die MAC des
  Geräts, wie sie auch im Log von deCONZ steht (z. B. `00158D0001234567`), und im Tab *JSON* das letzte Ereignis von deCONZ
- Geräte mit Batterie zeigen deren Ladung (Info-Dialog, Spalte *Batterie* im Sensor Setup), auch aus den
  Batterie-Ereignissen von deCONZ und bei Schaltern schon beim Init

<a id="lights-and-groups"></a>
## Lichter und Gruppen

- schalten, dimmen (langer Druck auf das Widget: Schieberegler für die Helligkeit) und Farbe (langer Druck bei einem
  Farblicht: Farbrad). RGB+CCT-Lichter haben zusätzlich den Modus *Weiß* mit ihren eigenen weißen LEDs (Schieberegler warm
  <-> kalt in K und Helligkeit), Lichter, die einen unsinnigen Bereich der Farbtemperatur melden, bekommen 2200 - 6500 K
- eine Gruppe ist an, sobald eines ihrer Lichter an ist (`any_on` von deCONZ)
- Zeitsteuerung, Regeln der Schalter / Bewegungsmelder und die Ausschalttimer: siehe
  [Licht- und Rollladensteuerung](lights.md)
- während eines weichen Übergangs (langsames Ein- / Ausschalten) meldet deCONZ nur einzelne Zwischenwerte, der Endwert folgt
  einige Sekunden später - das Widget zeigt dann kurzzeitig eventuell eine falsche Helligkeit

<a id="sensors"></a>
## Sensoren

- **Schalter** (`ZHASwitch`): Der Wert ist das Tastenereignis von deCONZ (z. B. `1002` = Taste 1 kurz losgelassen), die
  Codes verwenden die Regeln des Schalters. Beim Init wird das letzte Ereignis nicht übernommen (es würde die Regeln erneut
  auslösen), nur die Batterie
- **Bewegungsmelder** (`ZHAPresence`): Die Anwesenheit ist der Zustand des Sensors (`value` bleibt 0), in HTML-Widgets z. B.
  `{{DZS:0x23.state ? ja : nein}}`, für die Regeln der Auslöser *Bewegung*
- **Temperatur, Feuchte, Luftdruck, Helligkeit**: Wert mit der Einheit °C, %, hPa, lx
- ein messender Sensor (Temperatur, Feuchte, Luftdruck) wird ohne Daten nach 3 Stunden ungültig (blass dargestellt), auch
  beim Init, wenn die Daten bei deCONZ (`lastupdated`) älter sind (z. B. Batterie leer). Die Aqara-Sensoren melden sich
  stündlich

[← Zurück zur Übersicht](README.md)
<!-- en: 81178e7af9858beb20fb555f9b4169bb70fec4c8 -->
