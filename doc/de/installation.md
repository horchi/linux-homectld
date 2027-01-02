[← Zurück zur Übersicht](README.md) | [English](../installation.md)

# Installation

<a id="prerequisites"></a>
## Voraussetzungen
Die beschriebene Installation und die Abhängigkeiten passen zu Ubuntu 24.04, homectld läuft auch mit anderen
Linux-Distributionen.

Das Sprachpaket 'de_DE.UTF-8' wird benötigt:
```
dpkg-reconfigure locales
dpkg-reconfigure keyboard-configuration
reboot
```

Die Zeitzone des Systems setzen, z. B. Berlin
```
timedatectl set-timezone Europe/Berlin
```

Den Hostnamen ändern
```
hostnamectl set-hostname new-name
```
<a id="building-and-installing-by-source"></a>
## Bauen und Installieren aus den Quellen

<a id="preliminary"></a>
### Vorbereitung
Das System aktualisieren
```
apt update
apt dist-upgrade
```

Alle folgenden Schritte als Benutzer root ausführen! Entweder root werden oder jedem Befehl sudo voranstellen.
Root wird man mit: `sudo -i`

<a id="installation-of-the-mysql-database"></a>
### Installation der MySQL-Datenbank
Die Datenbank muss nicht lokal auf dem Raspberry liegen, eine entfernte Datenbank wird ebenso unterstützt.

```
apt -y install mariadb-server
```
Wer mariadb-server 10.6 unter Ubuntu 20.04 möchte, folgt dieser Anleitung:
https://community.hetzner.com/tutorials/how-to-install-mariadb-10-6-on-ubuntu-20-04

Bei der Installation das root-Passwort (Admin) der Datenbank setzen!

<a id="local-database-setup"></a>
#### Einrichtung einer lokalen Datenbank
Liegt der Datenbankserver lokal (auf demselben Rechner wie der Daemon), nach dem Holen der Quellen (siehe unten):

```
make install-db
```
Das legt die Datenbank, den Benutzer (für lokalen und entfernten Zugriff) und die Rechte an. Name, Benutzer und Passwort
kommen von `NAME` in `Make.config` (Vorgabe `homectl`). Als root klappt die Anmeldung an der Datenbank über den Socket,
sonst wird nach dem root-Passwort der Datenbank gefragt. Die Tabellen legt `homectld` beim ersten Start an. Der Weg von
Hand:

```
> mysql -u root -Dmysql -p
  CREATE DATABASE homectl charset utf8;
  CREATE USER 'homectl'@'localhost' IDENTIFIED BY 'homectl';
  GRANT ALL PRIVILEGES ON homectl.* TO 'homectl'@'localhost' IDENTIFIED BY 'homectl';
  flush privileges;
```

<a id="remote-database-setup"></a>
#### Einrichtung einer entfernten Datenbank
Läuft die Datenbank auf einem anderen Rechner oder soll sie von außen erreichbar sein:
```
> mysql -u root -Dmysql -p
 CREATE DATABASE homectl charset utf8;
 CREATE USER 'homectl'@'%' IDENTIFIED BY 'homectl';
 GRANT ALL PRIVILEGES ON homectl.* TO 'homectl'@'%' IDENTIFIED BY 'homectl';
 flush privileges;
```

<a id="get-the-sources-and-configure-the-build"></a>
### Die Quellen holen und das Bauen konfigurieren

```
cd /usr/src/
git clone https://github.com/horchi/linux-homectld/
cd linux-homectld
apt -y install dialog
make config
```
`make config` legt `Make.user` im Dialog an bzw. bearbeitet sie, alle Einstellungen und ihre Vorgaben kommen aus
`Make.user.template` (die Datei lässt sich auch von Hand bearbeiten, `cp Make.user.template Make.user`):

- erster Dialog: die Schalter - die optionalen Dienste, die `make` / `make install` baut und installiert (Vorgabe: alle
  aus), zum Beispiel
  - `W1MQTT`, `BMSMQTT`, `VOTROMQTT`, `VICTRONMQTT`, `I2CMQTT`: die MQTT-Dienste für One Wire Sensoren,
    Batterie-Management-System, Votronic, Victron (VE.Direct) und I2C-Sensoren (siehe [Hardware](hardware.md))
  - `HOMEMATIC` ([homematic](homematic.md)), `P4` ([p4mqttd](p4.md)), `GPS` ([gps](gps.md)), `GARMIN` ([garmin](garmin.md)),
    `SAMSUNGTV`, `DENON`, `MOPEKA`, `THETFORD`, `VDR`
  - `DECONZ` ([deCONZ](deconz.md)), `FREEATHOME` ([free@home](freeathome.md)): die Schnittstellen des Daemons selbst
  - `WOMO`: die Einrichtung für Wohnmobil / Stand Alone Server ([Stand Alone Server](standalone-server.md))
- zweiter Dialog: die persönlichen Angaben, z. B. `MQTT_HOST`, `SUBNET`, `WIFI_SSID` / `WIFI_PWD` (ESP32-Sketches).
  Bei einem leeren Wert bleibt die Einstellung ungesetzt

Die vorherige `Make.user` bleibt als `Make.user.bak` erhalten. Einstellungen in `Make.user`, die nicht im Template stehen,
bleiben erhalten. Um die Auswahl zu ändern, `make config` jederzeit wieder aufrufen, danach `make install`.

<a id="install-the-build-dependencies"></a>
### Die Abhängigkeiten zum Bauen installieren

Der kurze Weg, wenn `Make.user` eingerichtet ist:
```
make install-dependencies
```
Installiert die unten genannten Pakete mit apt, nur die fehlenden, installierte Pakete werden nie aktualisiert.
libgpiod (Version 2 nötig) und libwebsockets (4.3.0 nötig) werden aus den Quellen gebaut, wenn die Versionen der
Distribution zu alt sind (z. B. liefern Ubuntu 24.04 / Armbian noble libgpiod 1.6), die Quellen landen in `SRC_DIR` aus
`Make.user` (Vorgabe `/usr/src`). Die optionalen Teile richten sich nach den Schaltern in `Make.user`:
WOMO ergänzt mariadb-server, mosquitto und die Netzwerk-Werkzeuge (dnsmasq, NetworkManager, chrony, LTE-Modem,
iptables, openvpn), MOPEKA die BLE-Module für Python, THETFORD paho-mqtt und usblini, GARMIN das venv für Python,
GPS die Python-Module des u-blox GPS-Dienstes (`gps.u-blox`, wird wie die anderen mit `make install` installiert).
Immer über make aufrufen, das Skript `contrib/install-dependencies.sh` bekommt die Schalter von dort.
`DRYRUN=1 make install-dependencies` zeigt die Befehle nur an. Der Weg von Hand:

```
apt -y install build-essential libssl-dev libcurl4-openssl-dev uuid-dev libcap-dev libsystemd-dev cmake pkg-config net-tools nodejs zlib1g-dev
apt -y install libjansson-dev libmariadb-dev liblua5.3-dev mosquitto-clients jq jo bc util-linux-extra libgpiod-dev gpiod git
```

Ebenso wird libwebsockets (mindestens Version 4.3.0) benötigt, entweder das Paket der Distribution
```
apt -y install libwebsockets-dev
```
oder selbst gebaut (wenn die Version der Distribution zu alt ist), nicht beides installieren. Für permessage-deflate
(komprimierter Websocket-Verkehr) mit `-DLWS_WITHOUT_EXTENSIONS=OFF` bauen, siehe
[libwebsockets holen und installieren](#get-and-install-libwebsockets).

<a id="bluetooth-devices-optional"></a>
### Bluetooth-Geräte (optional)

```
apt -y install libbluetooth-dev
```

<a id="local-mosquitto-broker-if-you-do-not-use-a-global-one-in-your-network"></a>
### Lokaler mosquitto-Broker (wenn es im Netz KEINEN zentralen gibt)
```
apt -y install mosquitto
```
<a id="make-the-broker-accessible-via-network"></a>
#### Den Broker im Netz erreichbar machen

Diese Zeilen in die /etc/mosquitto/mosquitto.conf eintragen:
```
listener 1883
allow_anonymous true
```
und mosquitto neu starten ```systemctl restart mosquitto```

<a id="gpio-library-on-the-raspberry-pi"></a>
### GPIO-Bibliothek auf dem Raspberry Pi

Mit libgpiod (besser) - zwingend Version 2!
```
apt -y install libgpiod-dev
```
Zur Not als Ausweichlösung wiringpi
```
apt -y install wiringpi
```
<a id="gpio-library-on-the-odroid"></a>
### GPIO-Bibliothek auf dem Odroid

Mit libgpiod (besser) - zwingend Version 2!
```
apt -y install libgpiod-dev
```
Zur Not als Ausweichlösung wiringpi
```
apt -y install libwiringpi-dev libwiringpi2 odroid-wiringpi
```

<a id="get-and-install-libwebsockets"></a>
### libwebsockets holen und installieren
Von Hand installieren muss man sie nur, wenn die Version der Distribution zu alt ist (nötig ist mindestens v4.3.0).

Ist die Version der Distribution in Ordnung, einfach
```
apt -y install libwebsockets-dev
```

sonst aus git holen
```
cd /usr/src/
git clone https://github.com/warmcat/libwebsockets.git
cd libwebsockets
mkdir build
cd build
cmake .. -DLWS_WITHOUT_EXTENSIONS=OFF -DLWS_WITH_HTTP3=OFF
make install
ldconfig
```
`-DLWS_WITHOUT_EXTENSIONS=OFF` schaltet die Websocket-Erweiterungen ein (braucht `zlib1g-dev`), ohne sie kennt der
Standard-Build kein permessage-deflate und der Websocket-Verkehr zum Browser läuft unkomprimiert.
`-DLWS_WITH_HTTP3=OFF` ist beim aktuellen `main` nötig: Mit HTTP/3 (seit 07/2026 voreingestellt) wechselt es zu GnuTLS,
was mit älteren GnuTLS-Versionen nicht baut (z. B. Debian bookworm, `gnutls_privkey_derive_secret`).
homectld braucht kein HTTP/3. Ist von einem fehlgeschlagenen Versuch noch ein build-Verzeichnis da, dieses zuerst löschen.

**Hinweis:** Die Versionen 4.4.0 bis 4.5.8 von libwebsockets (und `main` von 06/2025 bis 08/2026) haben einen Fehler in
permessage-deflate: Komprimierte Nachrichten des Browsers über etwa 2 kB werden mit
`lws_extension_callback_pm_deflate: rx buffer underflow` im Log verworfen und die Verbindung wird geschlossen (z. B. bleibt
das Speichern eines Dashboards oder des Setups ohne Wirkung). Behoben in `main` seit dem 30.08.2026 (Commit `3e9d2ae5e`),
mit eingeschalteten Erweiterungen also den aktuellen `main` (oder `v4.3-stable`) bauen. Ein Build ohne Erweiterungen ist
nicht betroffen.

<a id="build-and-install-the-homectld"></a>
### homectld bauen und installieren

```
cd /usr/src/linux-homectld
make clean all
make install
```
Damit sind der Daemon und die in `Make.user` eingeschalteten Dienste im Verzeichnis `/usr/local/bin` installiert.
In `/etc/homectld/daemon.conf` die Zugangsdaten der Datenbank prüfen. Mit den Vorgaben von oben ist keine Änderung nötig.

<a id="build-on-a-raspberry-pi-one-with-little-memory-like-1gb"></a>
#### Bauen auf einem Raspberry Pi (mit wenig Speicher wie 1 GB)

Der Compiler braucht für eine einzelne Quelldatei bis etwa 700 MB Speicher (`luabind.c` mit den Lua-Bindings, Vorgabe
`DEBUG = 1`). Mit 1 GB RAM und dem kleinen voreingestellten Swap beendet der Kernel den Compiler (Speicher erschöpft):
```
g++: fatal error: Killed signal terminated program cc1plus
```
Prüfen mit `dmesg | grep -i -E "out of memory|killed process"`, den aktuellen Speicher und Swap zeigen `free -h` und
`swapon --show`. Den Swap auf 2 GB vergrößern und `make` erneut aufrufen (ohne `clean`, ohne `-j`, die schon gebauten
Objekte bleiben erhalten):

Raspberry Pi OS bis bookworm (`dphys-swapfile`), ist `CONF_MAXSWAP` in `/etc/dphys-swapfile` gesetzt, muss es mindestens
2048 sein:
```
dphys-swapfile swapoff
sed -i 's/^#\?CONF_SWAPSIZE=.*/CONF_SWAPSIZE=2048/' /etc/dphys-swapfile
dphys-swapfile setup
dphys-swapfile swapon
```

Debian ohne Swap (kein `dphys-swapfile`), aktiv bis zum nächsten Neustart - um ihn zu behalten, die Zeile
`/swapfile none swap sw 0 0` in `/etc/fstab` ergänzen:
```
fallocate -l 2G /swapfile
chmod 600 /swapfile
mkswap /swapfile
swapon /swapfile
```
Auf einer SD-Karte ist das Bauen mit Swap langsam, `luabind.c` kann einige Minuten dauern.

<a id="first-start-of-homectld"></a>
## Erster Start von homectld
```
systemctl start homectld
```

<a id="enable-the-automatic-start-at-boot"></a>
### Automatischen Start beim Booten einschalten
```
systemctl enable homectld
```

<a id="check-its-current-state"></a>
### Den aktuellen Zustand prüfen

```
systemctl status homectld
```

Er sollte jetzt 'enabled' und im Zustand 'running' sein!

<a id="check-the-log-for-errors"></a>
### Das Log auf Fehler prüfen

```
grep -i "error" /var/log/homectld.log
```

## Backup
Die Daten der Datenbank homectl mit allen aufgezeichneten Werten sichern:

```
homectld-backup.sh [-d] [<directory>]
```

Das Backup wird nach `<directory>` geschrieben (Vorgabe: das aktuelle Verzeichnis), mit `-d` in ein Unterverzeichnis pro
Tag (`<directory>/YYYYMMDD`). Die Dumps liegen in `dumps/`, daneben `config.tgz`, `user-images.tgz`, `etc.tgz` und
`packages.txt`.

Es entstehen mindestens diese Dumps:

```
config-dump.sql.gz
errors-dump.sql.gz
jobs-dump.sql.gz
menu-dump.sql.gz
samples-dump.sql.gz
schemaconf-dump.sql.gz
sensoralert-dump.sql.gz
smartconfig-dump.sql.gz
valuefacts-dump.sql.gz
timeranges-dump.sql.gz
hmsysvars-dump.sql.gz
scripts-dump.sql.gz
...
...
```

Das Backup wieder einspielen:
```
gunzip NAME-dump.sql.gz
mysql -u homectl -phomectl -Dhomectl <  NAME-dump.sql.gz
```
NAME durch den Namen des Dumps ersetzen

<a id="mysql-hints"></a>
## Hinweise zu MySQL
Ist nicht zu erkennen, warum 'Access denied' kommt, alle Einträge der Tabelle user entfernen, deren Host-Wert Platzhalter
enthält (Einträge mit den Zeichen `%` oder `_`).
Ein sehr häufiger Fehler ist, einen neuen Eintrag mit `Host='%'` und `User='some_user'` anzulegen, in der Annahme, dass
damit auch die Verbindung von localhost auf demselben Rechner erlaubt ist. Das klappt nicht, weil zu den
voreingestellten Rechten ein Eintrag mit `Host='localhost'` und `User=''` gehört. Dessen Host-Wert `localhost` ist
genauer als `%`, deshalb wird er bei einer Verbindung von localhost dem neuen Eintrag vorgezogen! Richtig ist, einen
zweiten Eintrag mit `Host='localhost'` und `User='some_user'` anzulegen oder den Eintrag mit `Host='localhost'` und
`User=''` zu löschen. Nach dem Löschen `FLUSH PRIVILEGES` ausführen, damit die Rechte neu geladen werden.

Zur Analyse alle Benutzer anzeigen:
```
use mysql
SELECT host, user FROM user;
```

<a id="developer-notes"></a>
## Hinweise für Entwickler

<a id="update-material-design-icons"></a>
### Material Design Icons aktualisieren
wget https://cdn.jsdelivr.net/npm/@mdi/font@6.5.95/css/materialdesignicons.min.css
nach htdocs/css/ kopieren

[← Zurück zur Übersicht](README.md)
<!-- en: e38f4cc64dbcc7653e7f2db65cc0445789ad1eff -->
