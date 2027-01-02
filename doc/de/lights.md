[← Zurück zur Übersicht](README.md) | [English](../lights.md)

<a id="light-and-blind-control"></a>
# Licht- und Rollladensteuerung

Lichter und Gruppen von deCONZ (`DZL`, `DZLG`), Lichter und Rollläden von free@home (`FHL`, `FHB`), HomeMatic-Rollläden
(`HMB`) und die Ausgänge (`DO`, `GPIO`) lassen sich nach Zeit und durch Schalter / Bewegungsmelder (deCONZ `DZS`, free@home
`FHS`) schalten, eingerichtet im WEBIF, ohne Node-RED und ohne Lua.
Die Einrichtung von deCONZ / free@home selbst ist unter [deCONZ](deconz.md) und [free@home](freeathome.md) beschrieben.

<a id="sun-times"></a>
## Sonnenzeiten

Der Sensor `SUN:0x01` *Sonne* zeigt Morgendämmerung, Sonnenaufgang, Sonnenuntergang und Abenddämmerung des Tages. Berechnet
werden sie für die Position aus der Konfiguration (Breitengrad / Längengrad), mit *Daemon -> Standort aus GPS* für die
Position des GPS-Empfängers (praktisch im Wohnmobil). Das Dashboard schaltet danach zwischen Tag und Nacht um.

<a id="time-zone"></a>
## Zeitzone

Mit *Daemon -> Zeitzone aus GPS* (Vorgabe aus) verwenden die Zeitsteuerung, die Regeln und die Sonnenzeiten die Zeitzone der
GPS-Position statt der des Systems: 22:00 ist 22:00 Ortszeit dort, wo das Wohnmobil steht.

- die Zone wird ohne Internet in einer Datei mit den Grenzen der Zeitzonen Europas gesucht (mit Azoren, Kanaren, Island und
  Türkei, auf etwa 100 m genau). Länder mit gleicher Zeit sind zusammengefasst, z. B. gilt `Europe/Paris` auch in Spanien
- die Datei `/var/cache/homectld/timezones.dat` (~0.4 MB) baut homectld einmalig (`homectld-update-timezones.py`, lädt etwa
  25 MB), wenn die Option an ist, eine GPS-Position bekannt ist und die Datei fehlt. Ohne Internet folgt alle 30 Minuten
  ein neuer Versuch
- außerhalb Europas und ohne GPS bleibt die letzte bekannte Zone, auch nach einem Neustart
- *Daemon -> Zeitzonen aktualisieren* baut eine neue Datei, nur nötig, wenn ein Land seine Zeitzone geändert hat
- die Grenzen stammen vom [timezone-boundary-builder](https://github.com/evansiroky/timezone-boundary-builder), Daten
  © OpenStreetMap-Mitwirkende, Lizenz [ODbL](https://opendatacommons.org/licenses/odbl/)
- stellt die neue Zone die Uhr vor, werden die übersprungenen festen Zeiten nachgeholt. Stellt sie sie zurück, kann eine Zeit
  zweimal vorkommen
- Aufzeichnungen, Charts und das Log bleiben in der Zeit des Systems, das WEBIF zeigt Zeiten in der Zone des Browsers
- die GPS-Touren und ihre Ereignisse behalten die Zeitzone des Ortes, siehe [GPS](gps.md#local-time)
- braucht einen Build mit GCC 14 oder neuer (z. B. Debian trixie), sonst hat die Option keine Wirkung (Meldung im Log),
  außerdem das Paket `tzdata`

<a id="time-control"></a>
## Zeitsteuerung

*Sensor Setup*, Einstellungen eines Lichts, einer Gruppe oder eines Rollladens -> Dialog *Zeitsteuerung*:

- ein oder mehrere Zeitbereiche, Beginn und Ende sind entweder eine feste Uhrzeit (`06:30`) oder ein Sonnenereignis
  (Morgendämmerung, Sonnenaufgang, Sonnenuntergang, Abenddämmerung) mit einem Versatz in Minuten, z. B. *Sonnenuntergang
  -30*. Die daraus berechnete Uhrzeit von heute steht daneben
- optional nur an bestimmten Tagen des Jahres gültig (*Gültig* Tag / Monat von - bis), z. B. um einen Rollladen im Sommer
  später zu schließen
- Lichter: am Beginn an, am Ende aus, optional mit einer Helligkeit
- Rollläden: am Beginn *Zu*, am Ende *Auf*, jeder Bereich mit eigenen Positionen für beides [%] (z. B. 22:00 auf 30 % und
  23:30 ganz zu). Früher gespeicherte Bereiche nehmen die bisherige Position des Rollladens, bis sie neu gespeichert werden
- geschaltet wird nur an den Grenzen eines Bereichs, von Hand Geschaltetes bleibt bis zur nächsten Grenze
- eine Grenze, die verpasst wurde, weil homectld nicht lief (Neustart, Strom im Wohnmobil aus), wird beim Start nachgeholt,
  bis zu 2 Stunden zurück und pro Licht / Rollladen nur die letzte (um 22:00 zu und um 06:30 auf -> nur auf). Dazu wartet
  homectld, bis deCONZ und MQTT bereit sind (höchstens 2 Minuten). Bis zu welcher Zeit die Grenzen erledigt sind, steht in
  `/var/cache/homectld/actortimes.json` und wird einmal pro Minute gespeichert
- *Zeitsteuerung aktiv* schaltet die ganze Zeitsteuerung des Aktors ab, ohne dass die Bereiche verloren gehen
- jeder Bereich hat ein eigenes Kästchen (links in der Zeile): Ohne Haken ist er abgeschaltet, bleibt aber erhalten und wird
  blass dargestellt

Die Ausgänge (`DO`, `GPIO`) haben ihre Zeitbereiche im Tab *Zeiten* ihrer Einstellungen, mit denselben Sonnenereignissen und
dem Kästchen pro Bereich.

<a id="rules-of-switches-and-motion-sensors"></a>
## Regeln für Schalter und Bewegungsmelder

*Sensor Setup*, Einstellungen eines Schalters oder Bewegungsmelders von deCONZ (`DZS`) -> Dialog *Regeln*, eine oder mehrere
Regeln:

- Auslöser: ein Tastencode des Schalters oder *Bewegung* des Bewegungsmelders
- Aktion: *Umschalten*, *An*, *Aus* oder *Folgen* (an bei Bewegung, aus, wenn der Sensor keine Bewegung mehr meldet)
- Aktion *Dimmen (Taste halten)*: Das Halten der Taste (z. B. `1001`) dimmt die Ziele, die Taste von *Stopp bei Taste*
  (Loslassen, z. B. `1003`) hält es an. *Übergang* ist die Zeit über den ganzen Bereich (Vorgabe 4 s). Ausgeschaltete Ziele
  gehen mit der kleinsten Helligkeit an und werden heller, sonst wird ab 50 % dunkler und darunter heller gedimmt. Erneutes
  Halten innerhalb von 5 s nach dem Loslassen dimmt in die andere Richtung. Wird am Ende (kleinste Helligkeit / 100 %)
  weiter gehalten, geht es nach einer kurzen Pause (1 s) zurück, hin und her bis zum Loslassen (höchstens 60 s)
- Ziele: ein oder mehrere Lichter, Gruppen, Ausgänge, Szenen oder das Display des HASP Panels (`HASP:0x01`, z. B. weckt ein
  Bewegungsmelder das Panel, aus / *Aus nach* schaltet sein Display aus)
- optional Helligkeit [%] und Übergang [s] (Zeit zum Überblenden)
- optional ein Ausschalttimer *Aus nach* [s], jedes Ereignis startet ihn neu, er schaltet nur aus, was die Regel
  eingeschaltet hat
- optional ein Zeitbereich (feste Zeiten oder Sonnenzeiten), z. B. schaltet Bewegung das Licht nur nachts ein
- optional *Nur an den Tagen* (Tag und Monat, auch über den Jahreswechsel, z. B. 15. Nov – 6. Jan): Außerhalb schaltet die
  Regel nichts ein, das Ausschalten geht weiter - zwei Regeln mit sich ergänzenden Tagen schalten z. B. an Weihnachten
  andere Lichter
- *Aktiv*: Ohne Haken ist die Regel abgeschaltet, bleibt aber erhalten (ein laufender Ausschalttimer läuft noch ab)

<a id="shading-of-the-blinds"></a>
## Beschattung mit den Rollläden

Dialog *Zeitsteuerung* eines Rollladens, Tab *Beschattung* (die Zeitbereiche stehen im Tab *Zeiten*): Solange die Sonne auf
das Fenster scheint, fährt der Rollladen in die Beschattungsposition und später zurück.

- Position bei Beschattung [%]
- Sonnenbereich: Azimut von - bis [°] (Richtung, in die das Fenster zeigt, ± etwa 50°) und kleinste Elevation [°], der
  aktuelle Sonnenstand wird angezeigt (*Sonne jetzt*)
- optional ein Helligkeitssensor (Lux) und ein Außentemperatursensor, jeweils mit einer Schwelle
- Verzögerung für Beschattung / Ende [min] (gegen durchziehende Wolken)
- der Rollladen fährt nur nach unten (ein tiefer stehender bleibt) und nur dann zurück, wenn er noch in der
  Beschattungsposition steht. Von Hand gefahren gibt es für diesen Rollladen bis zum nächsten Tag keine Beschattung. Die
  Zeitsteuerung hat Vorrang

Ohne Helligkeitssensor werden nur Sonnenstand und Temperatur geprüft.

## Dashboard

- der Info-Dialog eines Widgets (Klick auf den Titel) zeigt im Tab *Regeln* die Zeitsteuerung, die Regeln eines Sensors, die
  Regeln, die ein Licht schalten, einen laufenden Ausschalttimer und den Zustand der Beschattung
- langer Druck auf ein dimmbares Licht öffnet einen Schieberegler für die Helligkeit, bei einem Farblicht das Farbrad

[← Zurück zur Übersicht](README.md)
<!-- en: 773519b60dafe43beba04545e286a4f5ae9003a5 -->
