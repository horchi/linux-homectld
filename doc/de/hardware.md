[← Zurück zur Übersicht](README.md) | [English](../hardware.md)

<a id="hardware-and-interfaces"></a>
# Hardware und Schnittstellen

<a id="one-wire-sensors"></a>
## One Wire Sensoren

<a id="enable-one-wire-sensors-at-your-raspberry-pi"></a>
### One Wire Sensoren am Raspberry Pi einschalten
Damit der Raspberry Pi die Sensoren kennt, muss das Modul `w1-gpio` geladen werden, dazu wird es in `/etc/modules`
eingetragen (ausführlich hier: http://www.netzmafia.de/skripten/hardware/RasPi/Projekt-Onewire/index.html)

```
echo "w1-gpio" >> /etc/modules
echo "w1_therm" >> /etc/modules
echo "dtoverlay=w1-gpio,gpioin=4,pullup=on" >> /boot/config.txt
```

<a id="enable-one-wire-sensors-at-your-odroid-n2"></a>
### One Wire Sensoren am Odroid N2+ einschalten
```
echo "w1-gpio" >> /etc/modules-load.d/1wire.conf
echo "w1_therm" >> /etc/modules-load.d/1wire.conf
```
Diese zwei Zeilen im Abschnitt [generic] der /boot/config.ini ergänzen
```
overlays="w1-gpio"
overlay_param="gpiopin=476"
```

Neu starten, damit die Einstellungen wirken!

homectld prüft automatisch, ob One Wire Sensoren angeschlossen sind, jeder erkannte Sensor lässt sich im WEB Interface
einrichten.

## I2C-Bus

<a id="rasperyy-pi"></a>
### Raspberry Pi

Wie man i2c am Raspberry Pi einschaltet, ist im Internet gut beschrieben.

### Odroid

Auf dem Odroid verwende ich Armbian (noble), im Verzeichnis contrib liegt ein Skript, das den i2c-Bus prüft.
Es unterstützt den N2+ und den M1!
Prüfen:
```
./contrib/check-i2c-header.sh
...
...
=== Ergebnis: I2C auf Pins 3/5 verfügbar ===
    Scan: i2cdetect -y 2
```
-> alles in Ordnung. Wenn nicht, kann dieser Aufruf den Device Tree korrigieren:
```
./contrib/armbian-enable-header-i2c.sh
Board: Hardkernel ODROID-N2Plus

→ N2+ erkannt: DTB-Patch

DTB: /boot/dtb/amlogic/meson-g12b-odroid-n2-plus.dtb (→ /boot/dtb-6.18.8-current-meson64/amlogic/meson-g12b-odroid-n2-plus.dtb)
i2c2_sda_x phandle: 0x82  (130)
i2c2_sck_x phandle: 0x83  (131)
Aktuell status:    status=okay
Aktuell pinctrl-0:                              pinctrl-0 = <0x82 0x83>;
Bereits korrekt — kein Patch nötig.
```

Der mit homectld gelieferte Dienst i2cmqtt (`I2CMQTT = 1` in `Make.user`) braucht die Nummer des i2c-Busses, die das
Prüfskript nennt, bei der Ausgabe oben die 2. Das Gerät ist dann /dev/i2c-2.

Den Bus absuchen:
```
root@odroidn2 (gpiod-dev u=) ~/source/homectld> i2cmqtt -d /dev/i2c-2 -S
start scan of i2c device '/dev/i2c-2' ..
0x38
.. done
```
Diesen Sensor auslesen (bei mir ein DHT20):
```
root@odroidn2 (gpiod-dev u=) ~/source/homectld> i2cmqtt -d /dev/i2c-2 --dht 0x38 -s
-----------------------
DHT38
Temperature 23.95 °C
Humidity 51 %
-----------------------
```
Ein INA219 (Messung von Strom und Leistung, voreingestellte i2c-Adresse 0x40) wird so gelesen:
```
root@odroidn2 (gpiod-dev u=) ~/source/homectld> i2cmqtt -d /dev/i2c-2 --ina 0x40 -s
-----------------------
INA40 (shunt 0.1000 Ohm)
Bus voltage   12.416 V
Shunt voltage 21.340 mV
Current       0.213 A
Power         2.650 W
-----------------------
```
Für den Shunt-Widerstand gelten 0.1 Ohm als Vorgabe, damit sind die meisten Platinen bestückt.
Hat die eigene einen anderen, wird er an die Adresse angehängt, z. B. ```--ina 0x40:0.01``` für einen Shunt mit 10 mOhm.
Spannung, Strom und Leistung werden als drei Werte mit den Adressen 0, 1 und 2 gemeldet.

Der Aufruf
```i2cmqtt --help```
zeigt die Optionen und die unterstützten Sensortypen. i2cmqtt lässt sich als Dienst starten und liefert die Daten dann per
MQTT an homectld.

<a id="additional-hardware"></a>
## Weitere Hardware

### BMS
Um ein Battery-Management-System anzubinden, wie es z. B. LionTron verwendet, gibt es den mit `homectld` gelieferten Dienst
`bmsmqtt`. Mit `BMSMQTT = 1` in `Make.user` (oder `make config`) einschalten, `make install`, in `/etc/default/bmsmqtt`
konfigurieren, aktivieren und starten:
```
systemctl enable bmsmqtt.service
systemctl start bmsmqtt.service
```

<a id="one-wire-service-w1mqtt"></a>
### One Wire Dienst (w1mqtt)
Die One Wire Sensoren bedient der mit `homectld` gelieferte Dienst `w1mqtt`. Er wird mit `W1MQTT = 1` in `Make.user` (oder
`make config`) gebaut und installiert, das Debian-Paket aktiviert ihn. Wird er nicht gebraucht, kann man ihn abschalten.
`w1mqtt` abschalten
```
systemctl disable w1mqtt.service
```
Konfiguriert wird der Dienst `w1mqtt` in `/etc/default/w1mqtt`

<a id="433-mhz-radio-sensors-rtl-433"></a>
### 433 MHz Funksensoren (RTL-433)

Nötig ist ein RTL-Funkadapter für USB wie https://amzn.eu/d/bKBwTOO. Als Sensor eignet sich jeder kompatible, das sind
fast alle 433-MHz-Funksensoren. Die Schnittstelle zu `homectld` bildet `rtl-433`, das in den meisten Linux-Distributionen
enthalten ist. Es kann die Daten direkt an MQTT senden, von dort liest und verarbeitet sie `homectld`.
Das Paket `rtl-433` installieren:
```
apt -y install rtl-433
```
Für den Start des Dienstes rtl-433 liegt `homectld` eine Unit-Datei für systemd bei, installieren, aktivieren und starten:
```
cd linux-homectld
cp contrib/rtl433.service /etc/systemd/system/
systemctl enable rtl433.service
systemctl start rtl433.service
```
Die Verbindung zum MQTT-Broker (Host, Port, ...) wird in `/etc/systemd/system/rtl433.service` angepasst, danach den Dienst
neu starten.

<a id="caravan-industries-ci-bus-interface"></a>
### CI-Bus-Schnittstelle (Caravan Industries)

Der CI-Bus-Adapter https://www.fischl.de/usblini/ ist eine schlanke Lösung.
Beschrieben ist das in [thetford/README.md](../../thetford/README.md)

<a id="raspberry-pi-s-gpio-information"></a>
### Informationen zu den GPIOs des Raspberry Pi
https://www.raspberrypi.org/documentation/usage/gpio/
https://projects.drogon.net/raspberry-pi/wiringpi/pins/
http://wiringpi.com/reference/setup/

Übersicht der IO-Pins
```
apt -y install python3-gpiozero
pinout
```

<a id="hardware-which-i-use-for-my-pool-controller"></a>
## Hardware, die ich für meine Poolsteuerung verwende

- Relaisplatine mit mindestens 8 Relais zum Schalten von 230 V, der maximale Strom muss zu den Komponenten passen (Lampen, Pumpen, ...),
    zum Beispiel: https://www.amazon.de/gp/product/B014L10Q52/ref=ppx_yo_dt_b_asin_title_o00_s00?ie=UTF8&psc=1

- mindestens 3 One Wire Sensoren,
    zum Beispiel: https://www.amazon.de/gp/product/B00CHEZ250/ref=ppx_yo_dt_b_search_asin_title?ie=UTF8&psc=1

- Steckdosen für Lampen und Pumpen,
    zum Beispiel: https://www.amazon.de/gp/product/B07CM9DLHY/ref=ppx_yo_dt_b_search_asin_image?ie=UTF8&psc=1

- Magnetventil 230 V (für die Dusche),
  zum Beispiel: https://www.amazon.de/gp/product/B072JBBHJS/ref=ppx_yo_dt_b_asin_title_o03_s00?ie=UTF8&psc=1

- Taster (für die Dusche),
  zum Beispiel: https://www.amazon.de/gp/product/B002LE8EJC/ref=ppx_yo_dt_b_search_asin_image?ie=UTF8&psc=1

- PH-Sonde,
  zum Beispiel: https://www.amazon.de/gp/product/B081QK9TX2/ref=ppx_yo_dt_b_asin_title_o06_s00?ie=UTF8&psc=1

- Arduino Pro Mini 328 (für die PH-Sonde und die Dosierung von PH-Minus),
  zum Beispiel: https://www.amazon.de/gp/product/B015MGHLNA/ref=ppx_yo_dt_b_asin_title_o05_s00?ie=UTF8&psc=1
  USB-Schnittstelle zum Programmieren: https://www.amazon.de/gp/product/B07KVT6HNL/ref=ppx_yo_dt_b_asin_title_o04_s00?ie=UTF8&psc=1

- Schlauchpumpe zum Einspritzen von PH-Minus,
  zum Beispiel: https://www.amazon.de/gp/product/B07YWY29XL/ref=ppx_yo_dt_b_asin_title_o07_s00?ie=UTF8&psc=1
  besser, aber teurer ist vielleicht: https://www.amazon.de/dp/B06ZZDLTJ7/?coliid=I37J0L29HIAMDR&colid=344R3XZTD8676&psc=1&ref_=lv_ov_lig_dp_it

- ... wird noch ergänzt!

[← Zurück zur Übersicht](README.md)
<!-- en: 46a7dd758a7ba0af620ae66d5aa644170ae488da -->
