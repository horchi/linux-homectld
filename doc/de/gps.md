[← Zurück zur Übersicht](README.md) | [English](../gps.md)

<a id="gps-tours"></a>
<a id="gps-tours-recording-of-tours-and-trips"></a>
# GPS-Touren (Aufzeichnung von Touren und Reisen)

Mit einem GPS-Empfänger (siehe `gps.u-blox`, Sensortyp `GPS`) zeigt die Seite *Map* des WEBIF die aktuelle Position.
Zusätzlich lassen sich Fahrten als Touren aufzeichnen und später ansehen. Es eignet sich jeder Empfänger, der NMEA 0183 an
einer seriellen Schnittstelle liefert (USB-Mäuse, Module am UART), siehe die Hinweise zu den Empfängern in
`gps.u-blox/README.md`. Die Einstellungen für den Empfänger in der GPS-Konfiguration gelten nur für u-blox. Während eine Tour
aufgezeichnet wird, sind der Tab *Map* des Hauptmenüs und der Knopf *Touren* der Werkzeugleiste eingefärbt (rot, in der
Pause orange), der Kopf der Tour zeigt die Fahrzeit (Dauer ohne Pausen und Fähren). Eine Pause / ein Nachtstopp, während
einer automatischen Pause eingetragen, übernimmt deren Beginn, Ende und Dauer.

<a id="recording"></a>
## Aufzeichnung

- *Map -> ● Tour starten*: einen Namen und optional den Kilometerstand eingeben und die Aufzeichnung starten (braucht das
  Recht zum Steuern), *■ Tour beenden* hält sie an und fragt nach dem Kilometerstand am Ende.
  Es kann immer nur eine Tour aktiv sein.
- während einer Tour bietet die Werkzeugleiste Knöpfe für Ereignisse: Tankstopp (Liter, Gesamtpreis, Kilometerstand),
  Maut, Pause, Nachtstopp, Camping (Gebühr des Campingplatzes), Fähre (jeweils mit optionalen Kosten) und einen Hinweis.
  Jedes Ereignis wird mit Uhrzeit und aktueller GPS-Position gespeichert (Tabelle `gpstourevents`). Die Kilometerstände am
  Start und Ende sind Spalten von `gpstours`, sie lassen sich später zusammen mit dem Namen korrigieren (Stift in der
  Liste der Touren)
- Kosten und Verbrauch werden aus den Ereignissen berechnet: Gesamtkosten (Tanken + Maut + Fähre + Nachtstopp + Camping +
  Sonstiges), Verbrauch pro Tankstopp = Liter / km seit dem vorherigen vollen Tank und der Durchschnitt über alle
  Tankstopps mit bekannter Strecke. Die Kette beginnt beim letzten vollen Tankstopp vor der Tour (einer beliebigen Tour
  oder außerhalb einer Tour eingetragen, siehe unten), die erste Füllung einer Tour wird also nicht allein den km dieser
  Tour zugerechnet. Ohne früheren Tankstopp gilt der Kilometerstand vom Start der Tour (markiert als *ab Tour-Start*,
  setzt einen vollen Tank beim Start voraus). Die Strecke kommt aus den Kilometerständen (*Tacho*) und parallel aus der
  GPS-Strecke der Tour zum Zeitpunkt des Tankstopps (*GPS*, mit dem Ereignis gespeichert, naturgemäß an die Tour
  gebunden), angezeigt werden beide Werte. Ein als *nicht voll* markierter Tankstopp (Teilfüllung) bekommt keinen eigenen
  Wert, seine Liter zählen zum nächsten vollen. Zu sehen sind die Werte in der Liste der Touren, in der Info-Box der
  angezeigten Tour und während der Aufzeichnung im Bedienfeld
- während einer Tour wird ein Punkt gespeichert, sobald sich die Position seit dem letzten gespeicherten Punkt um mindestens
  *gpsTourMinDistance* Meter geändert hat (Setup -> Konfiguration -> GPS, Vorgabe 25 m).
  Im Stand fallen also keine Daten an.
- ohne Bewegung für *gpsTourPauseAfter* Minuten (Vorgabe 5) *pausiert* die Tour, bei der nächsten Bewegung geht sie
  automatisch weiter. Die Pausenzeit wird summiert und in der Liste der Touren angezeigt.
  Ein GPS-Empfänger driftet im Stand um 100-200 m, 'Bewegung' heißt für die Pause deshalb, den Radius
  *gpsTourPauseRadius* (Vorgabe 200 m) um die Position der letzten Bewegung zu verlassen. In der Pause werden keine Punkte
  gespeichert. Jede Pause bleibt als Ereignis *Stillstand* mit Beginn, Ende und Dauer in der Ereignisliste der Tour
  (änderbar ist nur ihr Hinweis).
- Fähre: Der Knopf *Fähre* (nur während einer Tour) startet die Überfahrt mit der aktuellen Position und optional Preis /
  Hinweis, derselbe Knopf beendet sie (mit Rückfrage, *Tour beenden* beendet sie ebenfalls). Der Kopf der Tour zeigt *auf
  der Fähre*. Auf der Fähre läuft die Aufzeichnung weiter, solange der Empfänger eine Position hat (ein Punkt nur beim
  Verlassen des Pausenradius), eine automatische Pause gibt es nicht. Ohne GPS (im Laderaum, homectld ausgeschaltet)
  werden keine Punkte gespeichert. Endet sie ohne Position, gilt der nächste Punkt als Endposition, die Strecke bis dahin
  gehört zur Fähre. Eine beim Neustart des Daemons noch offene Fähre wird fortgesetzt. Beginn, Ende, Endposition und die
  Strecke der Überfahrt werden mit dem Ereignis gespeichert (`gpstourevents`: `ENDLAT`, `ENDLON`, `ENDDISTANCE`). Die Zeit
  auf der Fähre zählt nicht als *Fahrzeit*, ihre Strecke nicht für den Verbrauch nach GPS, ihr Preis zählt zu den
  Gesamtkosten
- die aktive Tour übersteht einen Neustart des Daemons: Sie wird automatisch fortgesetzt, mit Strecke und Anzahl der Punkte.
- die Aufzeichnung hängt am Sensor `GPS:0x0a` (*Coordinate*), er muss aktiv sein. Während einer Tour setzt der Daemon dessen
  Option *Aufzeichnen* unter *Setup -> IO Setup*, mit dem Ende der Tour wird sie zurückgenommen.
- u-blox-Empfänger können die Drift selbst unterdrücken: *Empfänger: Static Hold* (Setup -> Konfiguration -> GPS, km/h,
  0 = aus) friert die Position unterhalb dieser Geschwindigkeit ein, *Dynamikmodell Automotive* wählt das Modell für
  Fahrzeuge, *Galileo aktivieren* stellt einen u-blox 8 auf GPS + Galileo + GLONASS um (der u-blox 7 kann kein Galileo).
  Der Daemon sendet die Einstellungen an `gpsmqtt.py` (dem die serielle Schnittstelle gehört), und zwar bei seinem Start, bei
  einer Änderung und wenn sich das Skript anmeldet. Das Skript schreibt sie bei jedem Öffnen der Schnittstelle in den
  Empfänger (siehe `gps.u-blox/README.md`).

<a id="dish-alignment"></a>
## Ausrichten der Sat-Antenne

Die Ansicht *Sat* (Satelliten-Knopf der Werkzeugleiste) hilft beim Ausrichten der Sat-Antenne: Aus der aktuellen Position
berechnet sie Azimut (geografisch Nord), Elevation und LNB-Neigung zum Satelliten aus *TV-Satellit: Orbitposition*
(Setup -> Konfiguration -> GPS, Vorgabe 19.2 = Astra 19.2 E, West negativ) und zeichnet die Richtung auf die Karte
(gestrichelter blauer Pfeil von 75 m mit dem Azimut), so dass man sich in dieser Richtung einen Punkt im Gelände suchen
kann. Die Fahrzeugachse ist der Kurs der letzten Bewegung (Sensor `GPS:0x0b` *Heading* von `gpsmqtt.py`, bleibt im Stand
erhalten, muss aktiv sein), gezeichnet in Blau mit dem Umriss des Wohnmobils (7 x 2.3 m, die GPS-Position als Mittelpunkt;
solange der Kurs unbekannt ist, grau und nach Norden zeigend). Die Box zeigt den Winkel zum Satelliten
bezogen auf die Fahrzeugachse ('44° links') mit dem Fahrzeug von oben, der Schalter *rückwärts eingeparkt* addiert 180°,
wenn rückwärts auf den Platz gefahren wurde. Für einen Kurbelmast (*TV-Satellit: Kurbel*, Grad pro Umdrehung, Vorgabe 12
für die Kathrein HDM 140, Flachantenne bei 0 waagerecht) zeigt die Box die Umdrehungen für die Elevation,
(90° − Elevation) / Grad pro Umdrehung. Mit dem Skript-Sensor `dvb-signal.sh` zeigt die Box auch den Signalmonitor (Lock,
Pegel, C/N etwa einmal pro Sekunde) mit Start / Stopp. Der Sensor wird als *TV-Satellit: Signal-Sensor* eingestellt (z. B.
`SC:0x30`), ohne ihn gibt es die Ansicht nicht.

<a id="storage"></a>
## Speicherung

- die Tabelle `gpstours` enthält nur die Tour selbst: Name, Start, Ende, Strecke [m], Anzahl der Punkte und Pausenzeit [s]
- die Punkte sind die Messwerte von `GPS:0x0a` (Text `lat/lng`) zwischen Start und Ende der Tour. Mit jedem Punkt werden
  die Geschwindigkeit (`GPS:0x03`) und die Höhe (`GPS:0x05`) mit demselben Zeitstempel gespeichert (wenn die Sensoren
  aktiv sind), z. B. für Geschwindigkeits- oder Höhenprofile. Außerhalb einer Tour speichert die Aufzeichnung nichts
- die Messwerte der Touren haben `AGGREGATE = 'T'`, das Zusammenfassen alter Werte lässt sie unangetastet, die Touren bleiben
  also vollständig. Normale Messwerte (`'S'`, Sensoren mit der Option *Aufzeichnen*) werden wie bisher zusammengefasst
- das Löschen einer Tour im WEBIF löscht auch ihre Messwerte (Koordinate, Geschwindigkeit, Höhe) aus `samples` und ihre
  Ereignisse aus `gpstourevents`

<a id="display"></a>
## Anzeige

- *Map -> Live*: Die Karte folgt der aktuellen Position (Knopf *Live-Tracking* auf der Karte)
- beim Beenden schlägt der Daemon die Ankunft an der letzten Position als Ende der Tour vor (den Zeitpunkt, ab dem die
  Position höchstens *Tour: Toleranz Ankunft* Meter von der letzten entfernt war und dort blieb, Vorgabe 200 m) - für ein
  vergessenes Beenden oder langes Warten an der Rezeption. *jetzt* steht ebenfalls zur Wahl
- *Map -> Touren*: Links stehen die aufgezeichneten Touren mit Namen, die gewählte zeigt rechts ihre Details (Start, Ende,
  Dauer, Pause, Strecke, Kilometerstand, Kosten, Verbrauch) und die Liste ihrer Ereignisse (Uhrzeit, Art, Liter, Preis,
  Kilometerstand, Verbrauch, Hinweis), die sich dort ändern oder löschen lassen (Recht zum Steuern). *Karte* zeichnet die
  Tour auf die Karte (grüner Marker = Start, roter Marker = Ende) mit den Ereignissen als Symbole, deren Popup die Details
  und dieselben Aktionen bietet. Die Strecke auf einer Fähre hat eine eigene Farbe (Petrol), ohne Punkte auf der Fähre
  verbindet eine gestrichelte Linie Beginn und Ende (Tooltip mit Uhrzeit, Dauer und km). Die Details zeigen die Fähren
  (Anzahl, Dauer, Strecke, Kosten) und *Strecke (GPS)* die gefahrene Strecke mit der Fähre getrennt (*+ x km Fähre*, auf
  der Fähre laufend). Der Stift ändert Name, Kilometerstände und einen freien Kommentar zur ganzen Tour (steht über den
  Details), der Papierkorb löscht die Tour (Recht zum Steuern). Auch die aktive Tour lässt sich anzeigen, aber nicht
  löschen. Das Eintragen eines Ereignisses wechselt nie die Ansicht.
- *Zentrieren* (Knopf auf der Karte) holt die ganze Strecke ins Bild

<a id="local-time"></a>
## Ortszeit

Mit *Daemon -> Zeitzone aus GPS* (siehe [Zeitzone](lights.md#time-zone)) speichert jede Tour und jedes Ereignis zusätzlich
die Zeitzone des Ortes (Start / Ende der Tour, Abfahrt / Ankunft der Fähre). Das WEBIF zeigt sie in dieser Ortszeit, mit
*(Ortszeit)* gekennzeichnet, wenn sie von der Zeit des Browsers abweicht. Die gespeicherten Zeiten selbst, die Punkte des
Tracks und die Reisen ändern sich nicht. Ohne gespeicherte Zeitzone (früher aufgezeichnete Touren, Option aus) gilt die
Zeitzone des Browsers.

<a id="gps-fuel"></a>
<a id="fuel-stops-and-consumption"></a>
## Tankstopps und Verbrauch

- *Map -> Tankstopps* (Symbol Zapfsäule) zeigt alle Tankstopps: die während der Touren eingetragenen (mit Link zur Tour) und
  die hier außerhalb einer Tour eingetragenen (*Tankstopp eintragen*, Recht zum Steuern) mit Datum / Uhrzeit,
  Kilometerstand, Litern, Gesamtpreis, *voll getankt* und einem Hinweis. Die Position ist die aktuelle GPS-Position, wenn
  vorhanden
- der Verbrauch wird über die Touren hinweg von vollem Tank zu vollem Tank nach den Kilometerständen berechnet: Liter / km
  seit dem vorherigen vollen Tankstopp, Teilfüllungen zählen zum nächsten vollen. Der Kopf zeigt den Durchschnitt über alle
  gewerteten Füllungen, die gesamten Liter und Kosten und den mittleren Preis pro Liter.
  Ein Tankstopp ohne Kilometerstand und der erste bekommen keinen Wert
- die Tankstopps sind die Ereignisse vom Typ `fuel` in `gpstourevents`, die außerhalb einer Tour haben `TOURID = 0`.
  Ändern / Löschen geht in dieser Liste ebenso wie in der Tour

<a id="gps-trips"></a>
<a id="trips-journeys-over-days-weeks"></a>
## Reisen (über Tage / Wochen)

- *Map -> Reisen* (Symbol Koffer): Eine Reise fasst mehrere Touren und die Tankstopps / Kosten dazwischen über ihren
  Zeitraum zusammen. Zur Reise gehören die Touren, die zwischen ihrem Beginn und Ende **starten**, und die in diesem
  Zeitraum außerhalb einer Tour eingetragenen Ereignisse. Ohne aktive Reise werden Touren und einzelne Tankstopps wie bisher
  aufgezeichnet
- *● Reise starten* (Recht zum Steuern) fragt nach Name, Beginn (Vorgabe jetzt, darf in der Vergangenheit liegen - die
  Touren seitdem gehören dann zur Reise) und Kilometerstand. Eine beim Start laufende Tour gehört immer zur Reise (der
  Beginn rückt auf ihren Start). *■ Reise beenden* fragt nach dem Ende (Vorgabe jetzt) und dem Kilometerstand, eine laufende
  Tour wird nicht beendet. Es ist immer nur eine Reise aktiv, Reisen überlappen sich nicht. Der Stift ändert Name, Beginn,
  Ende, Kilometerstände und einen Kommentar, der Papierkorb löscht die Reise - ihre Touren und Tankstopps bleiben, die
  übrigen einzelnen Kosten der Reise werden mit gelöscht. Eine Reise lässt sich auch nachträglich anlegen (mit einem Beginn
  in der Vergangenheit starten, dann mit dem Ende in der Vergangenheit beenden)
- während einer Reise ohne laufende Tour bietet die Werkzeugleiste *Tankstopp*, *Maut*, *Nachtstopp*, *Camping* und
  *Hinweis* als Ereignisse außerhalb einer Tour (aktuelle Position, Uhrzeit änderbar). Bei einer beendeten Reise trägt man
  sie mit den Knöpfen im Kopf von *Tankstopps und Ausgaben* nach. Außerhalb einer Reise lassen sich ohne Tour nur
  Tankstopps eintragen
- die Details zeigen Beginn, Ende, Dauer (Tage), Anzahl der Touren, GPS-Strecke (Fähren getrennt), Fahrzeit, Nachtstopps,
  die Kilometerstände (der Reise, sonst ihrer ersten / letzten Tour), die Liter mit dem mittleren Preis und den Verbrauch
  von vollem Tank zu vollem Tank nach den Kilometerständen (die Kette beginnt beim letzten vollen Tank vor der Reise, ohne
  einen solchen beim Kilometerstand vom Start der Reise). *Kosten* zeigt die Kosten nach Art (Tanken, Maut, Fähre,
  Nachtstopps, Camping, Sonstiges) mit ihrem Anteil, pro Tag und pro 100 km, *Touren* die Touren der Reise (Klick: die
  Tour, Kartenknopf: auf der Karte) und *Tankstopps und Ausgaben* alle Tankstopps und Ereignisse mit Preis, aus den Touren
  und außerhalb davon
- die Details einer Tour verweisen auf ihre Reise (*Reise*). Die Kosten für Nachtstopp und Camping stehen auch bei den
  Touren getrennt (*Übernachtung*, *Camping*)
- Tabelle `gpstrips`: Name, Start, Ende (`NULL`, solange aktiv), Kilometerstand am Start / Ende, Kommentar. Zugeordnet
  werden Touren und Ereignisse nur über die Zeit, bei ihnen selbst wird nichts gespeichert

[← Zurück zur Übersicht](README.md)
<!-- en: d9603b0eaf34b9b4efca62df2dbc56931325bc52 -->
