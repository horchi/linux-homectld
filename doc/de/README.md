[English](../../README.md)

# Linux - Home Control Daemon (homectld)

Autor: *Jörg Wendel (linux at jwendel dot de)*
Projektseite: https://github.com/horchi/linux-homectld

homectld ist ein Daemon zur Haussteuerung unter Linux (Raspberry Pi, Odroid oder jeder andere Linux-Rechner). Er sammelt
die Werte vieler Arten von Sensoren und Geräten (GPIO, One Wire, i2c, MQTT, deCONZ / Zigbee, HomeMatic, Bluetooth-Geräte
über ESP32, ...), speichert sie in einer MariaDB- / MySQL-Datenbank und schaltet Lichter, Rollläden und Ausgänge nach
Uhrzeit, Sonnenzeiten, Regeln und Lua-Skripten. Das eingebaute WEB Interface bietet Dashboards, Charts, die Einrichtung
aller Sensoren und vieles mehr.

Er wird als Steuerung im Wohnmobil (Batterie, Tanks, Gas, Kühlschrank, GPS-Touren, Reifendruck, LTE-Router) ebenso
eingesetzt wie als Haus- und Poolsteuerung.

<a id="license"></a>
## Lizenz
Der Code steht unter den Bedingungen der GNU GENERAL PUBLIC LICENSE. Einzelheiten in der Datei LICENSE.

<a id="donation"></a>
## Spende
Wenn dir das Projekt gefällt und du es unterstützen möchtest

[![paypal](https://www.paypalobjects.com/de_DE/DE/i/btn/btn_donate_SM.gif)](https://www.paypal.com/cgi-bin/webscr?cmd=_s-xclick&hosted_button_id=KUF9ZAQ5UTHUN)

<a id="features"></a>
# Funktionen

<a id="supported-sensors-interfaces"></a>
## Unterstützte Sensoren / Schnittstellen

- GPIO von Raspberry Pi oder Odroid (getestet mit dem Odroid N2+)
- deCONZ https://www.dresden-elektronik.de/funk/software/deconz.html (Lichter, Gruppen, Schalter, Bewegungsmelder und andere Zigbee-Sensoren) - siehe [deCONZ](deconz.md)
- Busch-Jaeger free@home über die Local API des SysAP 2.0 (Lichter, Rollläden, Wandschalter, Bewegungsmelder, Wetterstation) - siehe [free@home](freeathome.md)
- OpenWeatherMap https://openweathermap.org/
- Node-RED - Schnittstelle von und zu Node-RED
- Growatt PV-Wechselrichter über https://github.com/OpenInverterGateway/OpenInverterGateway
- Rtl433 Funksensoren - siehe [Hardware](hardware.md#433-mhz-radio-sensors-rtl-433)
- One Wire Sensoren - siehe [Hardware](hardware.md#one-wire-sensors)
- einige Bausteine am i2c-Bus wie ADS1115, MCP23017, DHT20 und der Multiplexer TCA9548A - siehe [Hardware](hardware.md#i2c-bus)
- Arduino(s) mit analogen und digitalen Eingängen über MQTT
- Thetford Kühlschrank über den CI-Bus - siehe [thetford/README.md](../../thetford/README.md)
- Heizungssteuerung Fröling S 3200 (Werte, Service-Menü, Fehler, Pellets, Anlagenbild) über den Service `p4mqttd` - siehe [Fröling S 3200](p4.md)
- BMS-Schnittstelle (Battery Management System) für Geräte wie https://www.lithiumbatterypcb.com/product/4s-lifepo4-battery-bluetooth-bms-with-100a-constant-discharge-current-for-12v-lfp-battery-pack/,
  wie es z. B. in der LIONTRON LiFePO4 steckt
- RS485-Bus und 'Simple Serial Display'-Schnittstelle von Votronic
- VE.Direct-HEX-Protokoll (Phoenix Inverter) der Geräte von Victron
- Oberfläche für den LMS (Logitech Media Server)
- Fernbedienung für den VDR (Linux Video Disc Recorder)
- eigene Sensoren beliebiger Geräte oder Programme über MQTT (JSON-Nachricht, Befehle, Einstellungen) - siehe [Eigene Sensoren](own-sensors.md)
- Konverter-Skripte für fremde MQTT-Nachrichten - damit lassen sich fast alle Sensoren einbinden, die ihre Daten per MQTT liefern,
  im WEBIF zu bearbeiten und zu testen (*Setup -> MQTT Konverter*) - siehe [MQTT Konverter](mqtt-converter.md)
- Windy App / Windy App Karte mit den Winddaten von https://windy.app/de/widgets - siehe [Windy App](windy.md)
- WLAN-Verwaltung über den nmcli-Client, eingebaut in das WEB Interface
- Steuerung der Systemdienste über systemd, eingebaut in das WEB Interface
- Anzeigen und Filtern der Log-Dateien von rsyslog, eingebaut in das WEB Interface
- Geräte des DHCP-Servers dnsmasq (feste und dynamische Adressen, zuletzt gesehen) - siehe [Stand Alone Server](standalone-server.md)
- HomeMatic Rollladenaktoren direkt über einen CUL USB-Stick
  oder mit Node-RED als Brücke zur CCU (Alternative zum CUL-Stick) - siehe [HomeMatic](homematic.md)
- Licht- und Rollladensteuerung nach festen Zeiten oder Sonnenzeiten,
  Regeln für Schalter und Bewegungsmelder, Beschattung mit den Rollläden - siehe [Licht- und Rollladensteuerung](lights.md)
- Reifendruck (TPMS) von Bluetooth-Ventilkappen über einen ESP32 und MQTT - siehe [TPMS](tpms.md)
- GPS-Position, Aufzeichnung von Touren mit Tankstopps, Kosten und Verbrauch, Reisen über mehrere Touren, Ausrichten der Sat-Antenne - siehe [GPS-Touren](gps.md)
- openHASP Touch-Panels als Display an der Wand oder im Fahrzeug - siehe [HASP Panel](hasp.md)
- Aktivitäten von Garmin Connect - siehe [Garmin Aktivitäten](garmin.md)
- Lua-Skripte für berechnete Werte und Ausgänge - siehe [Lua-Schnittstelle](lua.md)
- Szenen: Listen von Schritten mit Pausen, Bedingungen und dem Warten auf Sensoren, z. B. eine Multimedia-Automation - siehe [Szenen](scenes.md)
- Dashboards mit vielen Widget-Typen, eigene HTML-Widgets, Charts, Alarme - siehe [WEB Interface](webif.md)

<a id="quick-start"></a>
# Schnellstart

1. Voraussetzungen, Datenbank und die Pakete zum Bauen installieren, homectld bauen und installieren -
   siehe [Installation](installation.md)
2. `systemctl enable --now homectld`
3. Das WEB Interface `http://<your-ip>:61109` öffnen (Benutzer `homectl`, Passwort `homectl`) und die Sensoren unter
   *Setup -> IO Setup* aktivieren - siehe [WEB Interface](webif.md)

<a id="documentation"></a>
# Dokumentation

| Thema | Inhalt |
|-------|--------|
| [Installation](installation.md) | Voraussetzungen, Datenbank, Bauen und Installieren, erster Start, Backup, Hinweise zu MySQL |
| [WEB Interface](webif.md) | Anmeldung, URL-Parameter, App auf dem iOS Home-Bildschirm, Kurzbefehle des Smartphones, erste Schritte, Skript-Sensoren |
| [Konfiguration](configuration.md) | die Einstellungen unter *Setup -> Konfiguration*: Daemon, WEB Interface, MQTT, Schnittstelle zur Hausautomation, Mail, S 3200, Pelletbefüllung, VDR, Media Server |
| [Widget-Vorgaben](widget-defaults.md) | vorgegebener Widget-Typ, Skala, Farben und Symbole neuer Widgets, Titel / Symbole der Sensorgruppen, eigene Regeln in der User-Datei |
| [Hardware und Schnittstellen](hardware.md) | One Wire, i2c-Bus, BMS, RTL-433, CI-Bus, GPIO, Hardware der Poolsteuerung |
| [deCONZ (Zigbee)](deconz.md) | Einrichtung, API Key, Lichter / Gruppen / Sensoren, Batterie, ungültige Sensoren |
| [free@home](freeathome.md) | Busch-Jaeger free@home über die Local API des SysAP: Einrichtung, Lichter, Rollläden, Wandschalter, Sensoren |
| [Licht- und Rollladensteuerung](lights.md) | deCONZ Lichter / Gruppen / Schalter / Bewegungsmelder, Ausgänge, Rollläden: Sonnenzeiten, Zeitsteuerung, Regeln, Beschattung |
| [Fröling S 3200](p4.md) | Heizungssteuerung über den Service p4mqttd: Sensoren, Seite mit Service-Menü / Fehlern / Pellets / Schema, Mails, Übernahme der Daten des p4d |
| [HomeMatic](homematic.md) | Rollladenaktoren über CUL-Stick (hmmqtt) oder Node-RED / CCU |
| [Reifendruck (TPMS)](tpms.md) | Bluetooth-Ventilkappen über ESP32 |
| [GPS-Touren](gps.md) | Live-Position, Aufzeichnung von Touren, Reisen, Fähren, Ausrichten der Sat-Antenne, Tankstopps und Verbrauch |
| [HASP Panel](hasp.md) | openHASP Touch-Panel als Display |
| [Garmin Aktivitäten](garmin.md) | Aktivitäten eines Garmin Connect Kontos |
| [Eigene Sensoren](own-sensors.md) | MQTT-Schnittstelle für eigene Sensoren: Topics, Benennung von Typ und Adresse, Daten- / Init-Nachricht, Befehle, Einstellungen |
| [MQTT Konverter](mqtt-converter.md) | Konverter-Skripte für MQTT-Nachrichten fremder Geräte (z. B. TASMOTA), Setup-Seite, Test |
| [Lua-Schnittstelle](lua.md) | Skripte für berechnete Werte und Ausgänge |
| [Szenen](scenes.md) | Schritte (setzen, warten, warten bis, Bedingung), gestartet über ein Symbol-Widget, z. B. Multimedia-Automation |
| [Windy App](windy.md) | Wind- / Wetter-Widgets von windy.app |
| [Stand Alone Server](standalone-server.md) | Aufbau im Wohnmobil: Netzwerk, DNS/DHCP, IP-Masquerading, LTE-Modem |
| [Bluetooth Audio](../../README-BT.md) | Einrichtung von Bluetooth-Audio (BR/EDR-Geräte), englisch |
| [VDR auf dem Odroid](../../README-VDR.md) | VDR mit HW-Dekodierung auf dem Odroid M1 (Armbian), gepatchtes FFmpeg, softhddevice-drm-gles |
| [TASMOTA](../../tasmota/TASMOTA.md) | I/O-Platinen mit TASMOTA |

Weitere READMEs der Komponenten: [homematic](../../homematic/README.md), [tpms](../../tpms/README.md),
[openHASP](../../openHASP/README.md), [gps.u-blox](../../gps.u-blox/README.md), [garmin](../../garmin/README.md),
[thetford](../../thetford/README.md)

<a id="some-screenshots"></a>
# Einige Screenshots

<a id="as-camper-control"></a>
## Als Steuerung im Wohnmobil

<a href="../img/w-dash1.jpg"><img src="../img/w-dash1.jpg" width="400" alt="Dashboard"></a>
<a href="../img/w-dash2.jpg"><img src="../img/w-dash2.jpg" width="400" alt="Dashboard"></a>
<a href="../img/w-dash3.jpg"><img src="../img/w-dash3.jpg" width="400" alt="Dashboard"></a>
<a href="../img/w-chart1.jpg"><img src="../img/w-chart1.jpg" width="400" alt="Chart"></a>

<a id="as-pool-control"></a>
## Als Poolsteuerung

<a href="../img/poold.jpg"><img src="../img/poold.jpg" width="400" alt="Poolsteuerung"></a>

*Ein Klick auf einen Screenshot zeigt ihn in voller Größe.*

<a id="disclaimer"></a>
# Haftungsausschluss

BENUTZUNG AUF EIGENE GEFAHR. Keine Gewährleistung.
Diese Software ist ein privater Beitrag, gehört zu keinem Produkt und kann auch unbeabsichtigtes Verhalten verursachen. Benutzung auf eigene Gefahr!
Rechtlich maßgeblich ist der englische Text: THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
Die Software ist für den persönlichen Gebrauch entstanden und wird hier kostenlos unter der GPLv2 veröffentlicht.
Der Service `p4mqttd` für die Heizungssteuerung Fröling S 3200 kann Parameter der Steuerung schreiben: Falsche Einstellungen können Fehlfunktionen, Schäden oder Feuer verursachen, und er steht in keiner Verbindung zu Fröling - vor der Benutzung ohne den Nur-Lese-Modus den Haftungsausschluss in [p4mqttd/README.md](../../p4mqttd/README.md) lesen!
Der Aufbau der nötigen Hardware, besonders der Umgang mit Netzspannung (230 V, 110 V, ...), geschieht auf eigene Verantwortung. Die örtlichen Richtlinien und Vorschriften sind zu beachten, besonders im Zusammenhang mit Wasser und Pool!
Alle Erläuterungen zur Hardware sind nur Hinweise, wie es technisch machbar ist, Sicherheit und gesetzliche Bestimmungen werden hier nicht behandelt!
<!-- en: 3e7bccbbb81d18a764d7ca383bb1fa35c8f8228f -->
