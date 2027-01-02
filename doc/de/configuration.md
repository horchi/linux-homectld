[← Zurück zur Übersicht](README.md) | [English](../configuration.md)

<a id="configuration"></a>
# Konfiguration

Die Einstellungen unter *Setup -> Konfiguration*, ein Abschnitt pro Kategorie (die Knöpfe links). Jede Karte zeigt den
Titel, den Namen der Einstellung (z. B. `interval`) und eine kurze Beschreibung. Das `?` hinter dem Titel öffnet die
Erklärung der Einstellung in einem Dialog. Die Einstellungen stehen in der Tabelle `config` der Datenbank. Eine Änderung
wirkt mit dem Speichern (*Speichern*), außer wo ein Neustart von homectld genannt ist. Die Vorgaben sind die einer neuen
Installation.

Die Einstellungen einiger Kategorien sind bei ihrem Thema erklärt und hier nur aufgeführt:
[GPS](gps.md), [Garmin](garmin.md), [HASP Panel](hasp.md), [deCONZ](deconz.md), [free@home](freeathome.md).

## Daemon

- **Titel** (`instanceName`, Vorgabe `Home Control`): Name der Installation, erscheint als Titel des Browser-Tabs, im
  Online- / Offline-Status des WEB Interface und in den Mails der S 3200.
- **Application Icon** (`instanceIcon`, Vorgabe `home.png`): Favicon des WEB Interface (und Icon der App auf dem iOS
  Home-Bildschirm), eine der PNG-Dateien in `htdocs/img/`.
- **Breitengrad** / **Längengrad** (`latitude` / `longitude`, Dezimalgrad, Vorgabe 50.3 / 8.79): Standort der
  Installation für die Sonnenzeiten und das Wetter, siehe [Sonnenzeiten](lights.md#sun-times).
- **Standort aus GPS** (`gpsLocation`): den Standort vom GPS-Empfänger statt von Breiten- / Längengrad nehmen (praktisch im
  Wohnmobil). Ohne aktuelle Position gilt die letzte bekannte.
- **Zeitzone aus GPS** (`gpsTimezone`, Vorgabe aus): Zeitsteuerung, Regeln und Sonnenzeiten in der Zeitzone der
  GPS-Position statt in der des Systems, siehe [Zeitzone](lights.md#time-zone).
- **Zeitzonen aktualisieren** (Knopf): lädt die dafür verwendeten Grenzen der Zeitzonen neu.
- **Intervall der Aufzeichung** (`interval`, Sekunden, Vorgabe 60): das Intervall der Hauptschleife des Daemons. In diesem
  Abstand werden die Werte der Sensoren in der Datenbank gespeichert (Tabelle `samples`), der Grundlage der Charts.
- **Historie [Tage]** (`aggregateHistory`, Tage, Vorgabe 365): ältere Messwerte werden zusammengefasst, 0 schaltet das ab
  (alle Messwerte bleiben erhalten). Das Zusammenfassen läuft jede Nacht um 1:00 Uhr.
- **Aggregate Interval der historisierten Daten [m]** (`aggregateInterval`, Minuten, Vorgabe 15): Aus den Messwerten, die
  älter als *Historie* sind, entsteht ein Wert (der Mittelwert) pro Sensor und Intervall, die einzelnen Messwerte werden
  gelöscht. Die Messwerte der GPS-Touren werden nicht zusammengefasst.
- **Openweathermap API Key** (`openWeatherApiKey`): Schlüssel eines (kostenlosen) Kontos bei
  [openweathermap.org](https://openweathermap.org/api), schaltet die Wetter-Sensoren ein (`WEA`, Vorhersage für den
  Standort oben). Leer = kein Wetter.
- **Weather Refresh Interval [m]** (`weatherInterval`, Minuten, Vorgabe 15): wie oft das Wetter abgerufen wird. Der
  kostenlose Schlüssel erlaubt 60 Abrufe pro Minute und 1.000.000 pro Monat. OpenWeatherMap empfiehlt höchstens einen
  Abruf alle 10 Minuten pro Standort, öfter werden die Daten nicht aktualisiert.
- **Log Eloquence** (`eloquence`, Vorgabe `Info`): welche Meldungen ins Log (syslog) geschrieben werden, ein Schalter pro
  Thema: `Info`, `Detail`, `Debug` / `Debug2`, `WebSock`, `Mqtt`, `Db`, `Deconz`, `Weather`, `HomeMatic`, `Lua`, `Lmc`,
  `Script`, `Gps`, ... (die `Debug...` Schalter schreiben sehr viel). Fehler stehen immer im Log. Die Option `-l` beim
  Start von homectld hat Vorrang.
- **Ausgeblendete Kategorien** (`hiddenCategories`): nicht benötigte Kategorien der Setup-Seite *Konfiguration* (z. B.
  `GPS`, `Garmin`, `Heizung S 3200`) bekommen keinen Knopf, ihre Einstellungen bleiben erhalten. `Daemon` und
  `User Defined` lassen sich nicht ausblenden.

## GPS

Aufzeichnung der Touren (`gpsTour...`), u-blox-Empfänger (`gpsUblox...`) und Ausrichten der Schüssel (`gpsSat...`), siehe
[GPS-Touren](gps.md#recording) und [Schüssel ausrichten](gps.md#dish-alignment).

## Garmin

*Distanz aus dem Track ab Abweichung* (`garminTrackDeviation`), siehe [Garmin-Aktivitäten](garmin.md).

## WEB Interface

- **Port des Web Interfaces** (`webPort`, Vorgabe 61109): TCP-Port des WEB Interface. Eine Änderung braucht einen Neustart
  von homectld (`systemctl restart homectld`), danach den neuen Port in der URL verwenden.
- **Use SSL for WebInterface** (`webSSL`): HTTPS statt HTTP (und `wss://` für den Websocket). Das Zertifikat wird aus
  `/etc/homectld/cert.pem` gelesen, sein Schlüssel aus `/etc/homectld/cert.key`. Braucht einen Neustart von homectld.
- **Farbschema** (`style`, Vorgabe `dark`): das Farbschema, eine der Dateien `htdocs/stylesheet-<name>.css`
  (`dark`, `light`, `blue`, `yellow`).
- **Sprache der Hilfe** (`helpLanguage`, Vorgabe `Automatisch`): Sprache dieser Hilfe im WEB Interface, `Deutsch`,
  `English` oder `Automatisch` (nach der Sprache des Systems, `LANG`). Nicht übersetzte Seiten erscheinen auf Englisch.
- **Background image** (`background`): Bild hinter den Seiten des WEB Interface, aus `htdocs/img/backgrounds/`.
  Leer = keins.
- **Schematische Darstellung** (`schema`, Vorgabe `default.svg`): das Bild der Seite *Schema* im Hauptmenü
  (`htdocs/img/schema/schema-<name>.png` oder `.svg`). Die Werte werden mit *Setup Schema* im Burger-Menü darauf
  platziert. Leer = keine Seite *Schema*.
- **Hintergrundfarbe des Schemas** (`schemaBackground`): CSS-Farbe hinter dem Bild des Schemas (sichtbar bei transparenten
  Bildern wie den SVGs), z. B. `#202020`. Leer = die des Farbschemas. Lässt sich auch im Schema-Setup einstellen
  (*Hintergrund*).
- **Liste anzeigen** (`showList`): zeigt die Seite *List* im Hauptmenü (alle Werte des Dashboards als Liste).
- **Große Dashboard Symbole** (`bigDashSymbols`): siehe [URL-Parameter](webif.md#url-parameters).
- **Windy App Spot ID** / **Windy App ID** (`windyAppSpotID` / `windyAppID`): siehe [Windy App](windy.md).

## MQTT

- **MQTT Broker Url** (`mqttUrl`, Vorgabe `tcp://localhost:1883`): der MQTT-Broker (mosquitto), über den alle Dienste
  kommunizieren, z. B. `tcp://192.168.1.101:1883`. Ohne ihn funktionieren die meisten Schnittstellen nicht (One-Wire,
  Konverter, HomeMatic, S 3200, GPS, ...).
- **User** / **Password** (`mqttUser` / `mqttPassword`): Anmeldung am Broker, leer = anonym.
- **Zusätzliche sensor Topics** (`mqttSensorTopics`): siehe [Eigene Sensoren](own-sensors.md#topics) und
  [MQTT-Konverter](mqtt-converter.md#how-it-works).
- **MQTT Topic des Arduino Interface** (`arduinoTopic`, Vorgabe `homectld2mqtt/arduino`): Basis-Topic eines
  Arduino-I/O-Boards (Sketch in `arduino/`). Seine Werte werden von `<topic>/out` gelesen, das Intervall wird an
  `<topic>/in` gesendet. Leer = kein Arduino.
- **Intervall der Arduino Messungen** (`arduinoInterval`, Sekunden, Vorgabe 10): das an den Arduino gesendete Messintervall.

## Home Automation Interface

homectld kann die Werte der Sensoren für ein anderes Hausautomations-System per MQTT veröffentlichen (z. B. Home
Assistant, openHAB, ioBroker, Node-RED). Voraussetzung ist die *MQTT Broker Url*. Jeder Sensor (alle Typen) wird bei jeder
Änderung seines Werts veröffentlicht, eine Nachricht enthält nur den geänderten Sensor.

- **MQTT Data Topic Name** (`mqttHaDataTopic`): das Topic für die Werte, leer = aus. Die Platzhalter im Topic bestimmen die
  Art der Schnittstelle, siehe unten. Ein `/` am Ende wird ignoriert.
- **Config Topic** (`mqttHaHaveConfigTopic`): nur mit einem Topic pro Sensor (`<NAME>`), siehe unten.

Der Platzhalter `<NAME>` wird durch den Namen des Sensors ersetzt (Spalte *Name* in *Setup -> IO Setup*, nicht der eigene
Titel), Umlaute werden umgeschrieben (`ä` → `ae`, `ß` → `ss`, ...). `<GROUP>` wird durch den Namen der Gruppe ersetzt
(*Setup -> Groups*).

<a id="one-topic-per-sensor-name"></a>
### Ein Topic pro Sensor (`<NAME>`)

Beispiel: `homectld2mqtt/<TYPE>/<NAME>/state`. Jeder Sensor bekommt sein eigenes Topic, die Nachrichten sind *retained*.
Leerzeichen im Namen werden durch `_` ersetzt. `<TYPE>` wird bei Lichtern (einzelne Lichter, keine Lichtgruppen) durch
`light` ersetzt, bei allen anderen durch `sensor`. Der Anfang (hier `homectld2mqtt`) ist frei wählbar, z. B. geht auch
`p4d2mqtt/sensor/<NAME>/state` (ohne `<TYPE>` liegen alle Sensoren unter demselben Pfad).

Die Nachricht enthält nur den Wert, keine Einheit und keinen Titel:

| Art des Sensors | Nachricht |
|---|---|
| Wert | `{"value": 63.5}` |
| Text | `{"value": "Heizen"}` |
| Status (an/aus, z. B. Lichter, Relais) | `{"state": "ON", "brightness": 255}` (`"OFF"` wenn aus, `brightness` ist immer 255) |

Werden Einheit oder Titel gebraucht, das Config Topic oder eine der JSON-Varianten unten verwenden.

**Config Topic**: sendet zusätzlich die Discovery-Nachrichten für Home Assistant (MQTT Discovery), Home Assistant legt die
Entitäten dann selbst an:

- Topic `homeassistant/<sensor|light>/<instance>/<NAME>/config` (retained), wird einmal pro Sensor nach dem Start von
  homectld gesendet
- Sensoren: `state_topic`, `unit_of_measurement` (`°` wird als `°C` gesendet, bei Status- und Textwerten bleibt die Einheit
  leer), `value_template` `{{ value_json.value }}`, `name` und `unique_id`
- Lichter: `state_topic`, `command_topic` (`homectld2mqtt/light/<NAME>/set`, JSON-Schema), `name` und `unique_id`.
  homectld abonniert die Command-Topics, die Befehle werden aber **noch nicht ausgeführt** (das Schalten der Lichter aus
  Home Assistant funktioniert noch nicht).

<a id="one-topic-per-group-group"></a>
### Ein Topic pro Gruppe (`<GROUP>`)

Beispiel: `homectld2mqtt/<GROUP>`. Ein Topic für jede Gruppe. Die Nachricht (nicht retained) ist ein JSON-Objekt mit dem
geänderten Sensor, der Schlüssel ist der Name des Sensors (Leerzeichen bleiben erhalten):

```json
{
  "Vorlauf": {
    "type": "W1",
    "address": 3,
    "unit": "°",
    "title": "Vorlauf Heizung",
    "kind": "value",
    "value": 63.5
  }
}
```

Die Felder: `type` und `address` kennzeichnen den Sensor (Spalte *ID* in *Setup -> IO Setup*), `unit` (die Einheit wie
konfiguriert, z. B. `°`), `title` (eigener Titel oder Titel), `kind` (`value`, `status`, `text`, ...) und je nach Art:

| Art | Felder |
|---|---|
| value | `value` (Zahl) |
| text | `text` (Zeichenkette) |
| status | `state` (`true` / `false`) und `brightness` (der Wert, z. B. die Helligkeit eines Lichts) |

`image` kommt dazu, wenn für den Text des Sensors ein Bild konfiguriert ist.

<a id="one-topic-for-all-no-placeholder"></a>
### Ein Topic für alle (ohne Platzhalter)

Beispiel: `homectld2mqtt/all`. Alle Sensoren werden auf diesem einen Topic veröffentlicht (nicht retained), der geänderte
Sensor steckt in einem Objekt mit dem Namen seiner Gruppe:

```json
{
  "Heizung": {
    "Vorlauf": { "type": "W1", "address": 3, "unit": "°", "title": "Vorlauf Heizung", "kind": "value", "value": 63.5 }
  }
}
```

Die Felder des Sensors sind dieselben wie bei `<GROUP>`.

## HASP Panel

Das MQTT-Topic und die Ruhezeiten des openHASP-Panels, siehe [HASP Panel](hasp.md#prerequisites).

## Mail

Mails werden von einem Skript verschickt, mehrere Empfänger werden durch Komma getrennt.

- **Mail Benachrichtigung** (`mail`): schaltet alle Mails ein / aus: die Alarm-Mails (*Setup -> Alerts*, gehen an die
  Empfänger des Alarms) und die Mails der S 3200 ([Mails](p4.md#further-functions)). Die Test-Mails (*Setup -> Alerts*,
  *Setup -> Commands*) werden immer verschickt, um die Mail-Einrichtung zu prüfen.
- **Skript zum senden von Mails** (`mailScript`, Vorgabe `/usr/local/bin/mail.sh`): wird mit den Argumenten Betreff, Text,
  Content-Type und Empfänger aufgerufen. Das mitgelieferte `mail.sh` verwendet das Mail-Kommando des Pakets
  *GNU Mailutils*, das einen funktionierenden Mail-Versand braucht (z. B. `msmtp` mit `/etc/msmtprc`).
- **Status Mail Empfänger** (`stateMailTo`): Empfänger der Status-Mails der S 3200 und des Kommandos *Test Mail*
  (*Setup -> Commands*), damit lässt sich die Mail-Einrichtung testen.
- **Fehler Mail Empfänger** (`errorMailTo`): Empfänger der Störungs-Mails der S 3200.
- **URL der Visualisierung** (`webUrl`): URL des WEB Interface für die Mails, wird in den Texten der Alarm-Mails für
  `%weburl%` eingesetzt. Ist sie leer oder fehlt der Port, wird sie automatisch auf `http(s)://<erste IP>:<webPort>`
  gesetzt.

## DECONZ

*deCONZ HTTP URL* und *deCONZ API key*, siehe [deCONZ einrichten](deconz.md#setup) (Make-Schalter `DECONZ`).

## free@home

*SysAP Adresse*, *Benutzer* und *Passwort* der Local API, siehe [free@home einrichten](freeathome.md#setup)
(Make-Schalter `FREEATHOME`, eine Änderung braucht einen Neustart von homectld).

## HomeMatic

- **Anbindung** (`homeMaticBridge`): siehe [HomeMatic](homematic.md).
- **MQTT Topic des Dienstes hmmqtt** (`homeMaticTopic`, Vorgabe `homematic`): Basis-Topic des Dienstes `hmmqtt`, muss zu
  seiner Option `-T` passen (`/etc/default/hmmqtt`). Wird nur mit der *Anbindung* `hmmqtt` verwendet.

## Heizung S 3200

Verbindung, Seite, Mails und Zeitsynchronisation sind unter [Fröling S 3200](p4.md) erklärt, hier die übrigen
Einstellungen:

- **Status Mail bei den Zuständen** (`p4StateMailStates`, Vorgabe `0,1,3,19`): Nummern der Heizungszustände, bei deren
  Erreichen eine Status-Mail verschickt wird, durch Komma getrennt (0 Störung, 1 Brenner aus, 3 Heizen,
  19 Betriebsbereit). Leer = eine Mail bei jeder Änderung. Braucht *Status- und Fehler-Mails*.
- **Pellet Verbrauch / Stoker Stunde [kg]** (`p4ConsumptionPerHour`): Pellets pro Stunde des Stokers, damit wird der
  Verbrauch seit der letzten Lieferung geschätzt (Seite *Pellets*). 0 = aus den letzten beiden Lieferungen berechnet.
- **Hintergrundfarbe des Schemas** (`p4SchemaBackground`): CSS-Farbe hinter dem Anlagenbild des Tabs *Schema*, leer = die
  des Farbschemas, auch im Schema-Setup einstellbar (*Hintergrund*).
- **Typ der Heizung** (`p4HeatingType`, Vorgabe `P4`): Bild des Heizungstyps (`htdocs/img/p4/type/heating-<type>.png`),
  wird als Status der Heizung angezeigt, wenn es für den aktuellen Zustand kein eigenes animiertes Bild gibt.
- **MQTT Topic des Dienstes p4mqttd** (`p4Topic`, Vorgabe `p4`): Basis-Topic von `p4mqttd`, muss zu seiner Option `-T`
  passen.
- **Intervall der Messwerte [s]** (`p4PollInterval`, Vorgabe 60): in diesem Abstand liest `p4mqttd` die aktiven Sensoren
  der Heizung.
- **Intervall der Status Prüfung [s]** (`p4StateInterval`, Vorgabe 10): in diesem Abstand liest `p4mqttd` den Zustand der
  Heizung (Zustandswechsel, Störungen).
- **Zeitsynchronisation bei Abweichung über [s]** (`p4MaxTimeLeak`, Vorgabe 10): ab dieser Abweichung der Uhr der Heizung
  greift die Zeitsynchronisation (*Zeitsynchronisation*).
- Knöpfe (brauchen das Recht *settings*). Während des Lesens beantwortet `p4mqttd` keine anderen Anfragen:
  - **Menü neu lesen**: liest die Struktur des Service-Menüs und die Ein-/Ausgänge (Pumpen, Mischer, ...) neu aus der
    Steuerung, z. B. nach einem Firmware-Update (dauert einige Minuten).
  - **Sensoren neu lesen**: liest die Liste der Messwerte (Temperaturen, Füllstand, ...) neu.
  - **Zeitprogramme neu lesen**: übernimmt die Zeitprogramme der Steuerung (falls sie dort geändert wurden).

  Schlägt das Lesen fehl, behält `p4mqttd` die zuvor gelesenen Listen.

<a id="dynamic-pellet-filling"></a>
### Dynamische Pelletbefüllung

Setzt die Startzeiten der 1. und 2. Befüllung des Pelletbehälters in der Steuerung automatisch (ersetzt das Skript
`DynamischePelletaustragung.py`). Entschieden wird jede Minute anhand des Zustands der Heizung und des Füllstands des
Behälters. Status und die letzten Änderungen stehen auf der Seite *Pellets*. Braucht Schreibzugriff von `p4mqttd` (nicht im
Nur-Lesen-Modus).

- **Dynamische Pelletbefüllung** (`p4FillEnabled`): schaltet die Funktion ein.
- **Befüllung: Standardzeit 1. Befüllung** / **2. Befüllung** (`p4FillTime1` / `p4FillTime2`, `HH:MM`, Vorgabe
  `16:00` / `00:00`): die jeden Tag gesetzten Zeiten, `00:00` = diese Befüllung ist aus. Eine ungültige Zeit schaltet die
  Funktion ab (Log).
- **Befüllung: sofort unter Füllstand [%]** (`p4FillMinLevel`, Vorgabe 20): Ist die Heizung *Betriebsbereit* und der
  Füllstand unter diesem Wert, wird sofort befüllt (in 5 Minuten).
- **Befüllung: sofort nach Wartezeit [min]** (`p4FillHold`, Vorgabe 5): wie lange *Betriebsbereit* und der niedrige
  Füllstand vor der sofortigen Befüllung andauern müssen.
- **Befüllung: Leerfahrt nach [Tage]** (`p4FillDaysToZero`, Vorgabe 8): War der Behälter so viele Tage nicht leer, werden
  beide Zeiten auf `00:00` gesetzt, bis er leer ist (damit der Feinanteil am Boden verbrannt wird). 0 = nie.
- **Befüllung: verschieben bei Zuständen** (`p4FillDelayStates`, Vorgabe `Vorbereitung,Vorwärmen,Zünden,Heizen`): Steht in
  einem dieser Zustände innerhalb von 15 Minuten eine Befüllung an, wird sie um 30 Minuten verschoben (Texte der Zustände,
  durch Komma getrennt).
- **Befüllung: Adresse 1. Befüllung** / **2. Befüllung** (`p4FillAddress1` / `p4FillAddress2`, Vorgabe 60 / 516): die
  Adressen (dezimal) der Parameter *Start der 1. / 2. Pelletsbefüllung* im Service-Menü.
- **Befüllung: Sensor Füllstand** (`p4FillLevelAddress`, Vorgabe 113): Adresse (dezimal) des `P4VA` Sensors
  *Füllstand im Pelletsbehälter*, der Sensor muss aktiv sein.

## VDR

- **VDRs (Video Disk Recorder)** (`vdr`): ein Eintrag pro VDR in der Form `Name;Host:Port;MAC`, schaltet die Seite *VDR*
  (Fernbedienung) im Hauptmenü ein. `Host:Port` ist das osd2web-Plugin des VDR (Hostname oder IP), z. B.
  `Wohnzimmer;vdr:4444;12:34:56:78:9a:bc`. Mit der MAC wird der VDR per Wake-on-LAN eingeschaltet. Sie darf fehlen, dann
  wird sie beim Speichern ermittelt, während der VDR läuft. Mit `;OFF` am Ende darf die Fernbedienung den VDR auch
  ausschalten, sonst nur einschalten. Die Seite zeigt die Fernbedienung von osd2web (`fb.html`). Der Browser erreicht
  osd2web (Seiten, Websocket und Bilder) über homectld (das WEBIF darf HTTPS sein, osd2web ist reines HTTP), nur `homectld`
  braucht Zugriff auf `Host:Port`. Für die Fernbedienung ist eine Anmeldung mit dem Recht *Bedienen* nötig.

## Logitech Media Server

Die Seite *Music* im Hauptmenü, die Steuerung eines Players des Logitech / Lyrion Media Servers.

- **LMC Host** (`lmcHost`): Host des Media Servers, leer = keine Seite *Music*. Die Cover werden von Port 9000 dieses Hosts
  geladen.
- **LMC Port** (`lmcPort`, Vorgabe 9090): der CLI-Port des Media Servers.

Der Player wird auf der Seite *Music* gewählt, die Auswahl bleibt erhalten. Ohne Auswahl (oder wenn der Server den gewählten
Player nicht kennt) wird ein spielender, sonst ein verbundener Player des Servers verwendet.
<!-- en: 893566d39655165c9ae7a93dd96795be6a9e22e3 -->
