[← Zurück zur Übersicht](README.md) | [English](../hasp.md)

<a id="hasp-panel"></a>
# HASP Panel (openHASP Display)

homectld kann ein [openHASP](https://www.openhasp.com) Touch-Panel (z. B. das Elecrow CrowPanel 5.0) als kleines Display an
der Wand oder im Fahrzeug ansteuern. Die Seiten des Panels werden im WEBIF unter *Setup -> HASP Panel* eingerichtet, in den
Tabellen `hasppages` / `hasppagewidgets` gespeichert und per MQTT an das Panel gesendet.

<a id="prerequisites"></a>
## Voraussetzungen

- Make-Schalter `HASP = 1` in `Make.user`: Nur dann gibt es die Setup-Seite *HASP Panel* und ihre Einstellungen, die
  Topics des Panels werden abonniert und `make install` installiert die Skripte für das Panel
  (`openHASP/data-files/idle_*.cmd` und die leere `mqtt_on.cmd` -> `/etc/homectld/hasp/`, vorhandene bleiben erhalten)
- openHASP-Firmware auf dem Panel, MQTT auf denselben Broker wie homectld eingestellt
  (das Gruppen-Topic des Panels ist mit der Vorgabe `hasp/plates`)
- Einstellung *HASP Panel -> haspMqttTopic* (`hasp/plates` oder `hasp/<hostname>`), leer = abgeschaltet
- die Skripte `idle_*.cmd` und die Schrift für die MDI-Symbole (`/mdi.ttf`) müssen auf dem Panel liegen: Knopf
  *Dateien hochladen* auf der Setup-Seite (lädt sie über den Web-Editor des Panels bei ausgeschaltetem Display hoch - das
  Schreiben des Flash lässt das RGB-Display flackern - und startet das Panel danach neu). Die Schrift ist ein Auszug der
  WEBIF-Schrift mit nur den Symbolen der Seiten (`python3 -m fontTools.subset`, Paket `python3-fonttools`, mit `HASP = 1`
  durch `make install-dependencies` installiert). Mit der vollständigen Schrift (1.3 MB, 7447 Symbole) geht dem Panel der
  Speicher aus (`MQTT RCV: Out of memory`, Objekte fehlen). Nach dem Ändern von Symbolen erneut hochladen
- empfohlen: die Firmware aus `openHASP/` (siehe die README dort): LVGL-Objekte im PSRAM statt in einem festen Block von
  64 KB internem RAM (etwa 11 KB pro Seite), Speicherwerte und Warnungen / Fehler des Panels per MQTT

<a id="pages-and-widgets"></a>
## Seiten und Widgets

- eine Seite hat bis zu 4 Zeilen, jede Zeile 1 bis 3 Widgets (Karten). Geblättert wird am Panel durch Wischen nach links /
  rechts
- pro Platz wird ein Sensor gewählt (Filter und Sortierung nach Typ / Name), *Setup* öffnet den Widget-Dialog
- bei der Auswahl eines Sensors werden seine Einstellungen **einmalig** von seinem Dashboard-Widget übernommen (wenn er auf
  einem Dashboard liegt, sonst die Vorgaben des Sensors), danach sind die HASP-Einstellungen unabhängig vom Dashboard
- Widget-Typen: **Symbol** (MDI-Symbol, die Farbe zeigt den Zustand, dient als Schalter; mit der Option
  *Spin bei Aktivität* dreht sich ein Ring um das Symbol, solange der Sensor an ist, auch bei SymbolValue), **SymbolValue**,
  **Value**, **Text**, **Meter** (Rundinstrument), **MeterLinear** (senkrechter Balken mit Skala, bei °C ein Thermometer),
  **Time** (Uhrzeit und Datum, vom Panel dargestellt), **Level** (MDI-Symbol, nach Prozent in der Balkenfarbe gefüllt,
  z. B. `mdi-water`, `mdi-propane-tank`, `mdi-car-battery`; Bereich aus der Skala des Widgets)
  (die Füllung bezieht sich auf die gezeichnete Höhe des Symbols; die Option *Füllung als Fläche* füllt stattdessen ein
  Rechteck hinter dem Symbol, für Rahmensymbole ohne gefüllte Variante, z. B. `mdi-crop-landscape` als Tank)
  und **Choice** (die Auswahlwerte des Sensors als Knöpfe, bis 4 Werte 2 pro Zeile, sonst 3; der aktuelle Wert ist der
  hervorgehobene Knopf in der 'An'-Farbe, eine Berührung sendet den Wert an das Befehls-Topic des Sensors wie das
  Choice-Widget des Dashboards; ohne Befehls-Topic springt die Auswahl zurück)
  und **Balance** (waagerechter Balken mit der Null in der Mitte für Werte mit beiden Vorzeichen wie Batteriestrom oder
  Netzleistung: negative Werte füllen nach links in der ersten Farbe (Vorgabe rot), positive nach rechts in der zweiten
  (Vorgabe grün); *Skala Max* ist der Vollausschlag, der Bereich ist symmetrisch, wenn keine negative *Skala Min* angegeben
  ist; *Richtung tauschen* spiegelt den Balken für Sensoren, die das Entladen positiv melden;
  Level und Balance gibt es auch als Dashboard-Widgets)
  und **Timer** (Pseudosensor *Timer* in der Sensorliste: Countdown von 1 bis 60 Minuten mit mm:ss, Fortschrittsbalken und
  Schritt-Knöpfen (*Schritte*, mit Komma getrennte Minuten oder Sekunden mit der Endung `s`, z. B. `-30s,30s,5,30`,
  Vorgabe -1,1,5, bis zu 6) sowie Start-Stopp; er läuft in der Firmware des Panels und auch ohne WLAN weiter, ist die Zeit
  um, piept der Summer der Platine eine Minute lang, jede Berührung der Karte beendet das; eine Berührung der Zeit startet /
  stoppt, ein langer Druck setzt auf die eingestellten Minuten zurück; braucht die eigene Firmware >= 0.7.0.1-homectld.2
  (anfangs als 0.7.0.2 gebaut), siehe openHASP/README.md)
  und **Weather** (Pseudosensor *Wetter* in der Sensorliste, vorhanden, wenn der Vorhersage-Sensor `WEA:0x01` von
  OpenWeatherMap aktiv ist: Symbol, Temperatur und Beschreibung des aktuellen Wetters, darunter Max / Min von heute und die
  Regenwahrscheinlichkeit (ab 10 %); breite Karten (eine oder zwei pro Zeile) zeigen die nächsten Tage als Spalten mit
  Symbol und Max / Min. Der Titel ist der Ort der Vorhersage, wenn keiner gesetzt ist. Alle Wettersymbole gehören zum
  Auszug der Schrift, eine neue Karte braucht einmal *Dateien hochladen*)
- *Speichern & senden* speichert die Seiten und sendet sie an das Panel (auch ohne Änderung, z. B. nach einem Neustart des
  Panels). Automatisch gesendet werden sie immer, wenn das Panel online kommt (openHASP vergisst per MQTT empfangene Objekte
  beim Neustart). Weitere Knöpfe: *Panel wecken* (Display an, der Leerlauf beginnt von vorn), *Panel neu starten* und
  *Screenshot* (die Screenshot-Seite des Webservers im Panel, die IP kommt aus dem Statusbericht des Panels)
- der Punkt oben im Bedienfeld zeigt, ob das Panel lebt: grün online, rot offline (sein LWT-Topic `hasp/<node>/LWT`), grau
  noch nicht bekannt. Ist es online, steht der Zustand des Displays dabei (an, gedimmt, aus)
- *zu Seite 1* (Sekunden, Einstellung *haspHomeAfter*): Nach dieser Zeit ohne Benutzung springt das Panel zurück auf
  Seite 1. Als Benutzung zählen die Berührung eines Objekts (Knopf, Auswahl, Timer, ...), ein Seitenwechsel und das
  Aufwecken - eine Berührung des Hintergrunds meldet das Panel nicht. 0 = aus
- Sensor **`HASP:0x01`** (*Panel Display*, IO Setup, Abschnitt *HASP Panel*, dort aktivieren): das Display des Panels als
  Aktor für das Dashboard (Symbol-Widget), die Szenen, die Lichtregeln (z. B. weckt ein Bewegungsmelder das Panel) und ein
  Symbol auf dem Panel selbst. Zustand an = Display an (Leerlauf `off`), aus bei gedimmt oder dunkel, ungültig, solange das
  Panel offline ist. Einschalten weckt das Panel (`idle off`, der Leerlauf beginnt von vorn), Ausschalten macht das
  Display aus (`idle long`), ein Klick schaltet um. Nach dem Ausschalten weckt eine Berührung das Panel: Die Firmware bleibt
  dann im Zustand 'long', homectld sendet `idle off`, sobald das Panel die Hintergrundbeleuchtung als an meldet
- die Leerlaufzeiten des Panels (*Leerlauf*, Sekunden) stehen auf derselben Seite: Nach der kurzen dimmt das Panel, nach der
  langen geht das Display aus (was genau passiert, bestimmen die Skripte `idle_short.cmd` / `idle_long.cmd` /
  `idle_off.cmd` auf dem Panel). Gespeichert werden sie als Einstellungen *haspIdleShort* / *haspIdleLong* und mit den
  Seiten gesendet (`config/gui`, `idle1` / `idle2`). 0 schaltet eine Stufe ab, sind beide 0, bleibt die eigene Einstellung
  des Panels unangetastet
- Werte werden bei jeder Änderung eines Sensors gesendet. openHASP hat kein Objekt für Charts, es gibt sie dort also nicht
- *Speicher Panel* im Bedienfeld: freier interner RAM, größter freier Block, Fragmentierung und freier PSRAM aus dem
  Statusbericht des Panels (angefordert beim Öffnen der Seite und mit dem Aktualisieren-Knopf; PSRAM und größter Block nur
  mit der Firmware aus `openHASP/`). Unter etwa 40 KB wird der interne RAM rot angezeigt
- *Meldungen des Panels* über den Seiten: die letzten 50 Warnungen / Fehler, die das Panel auf `<topic>/state/log` sendet
  (Firmware aus `openHASP/`, kein USB nötig), auch im Journal (`HASP: Panel warning: ...`). Meldungen innerhalb von 15 s nach
  *Speichern & senden* (z. B. unbekannte Attribute, verlorene MQTT-Nachrichten) erscheinen als Fehlerdialog in dem Browser,
  der die Seiten gesendet hat

[← Zurück zur Übersicht](README.md)
<!-- en: d2f9f31689386f9fb38ba0ed2c09a43eea874c9a -->
