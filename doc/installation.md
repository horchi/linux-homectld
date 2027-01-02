[← Back to the overview](../README.md) | [Deutsch](de/installation.md)

# Installation

## Prerequisites
The described installation method and dependencies fit to ubuntu 24.04, the homectld work also with other Linux distributions

Language pack 'de_DE.UTF-8' is required as language package:
```
dpkg-reconfigure locales
dpkg-reconfigure keyboard-configuration
reboot
```

Set system timezone, for example Berlin
```
timedatectl set-timezone Europe/Berlin
```

Change hostname
```
hostnamectl set-hostname new-name
```
## Building and installing by source

### Preliminary
Update your system
```
apt update
apt dist-upgrade
```

Perform all following steps as root user! Either by getting root or by prefix each command with sudo.
To become root type: `sudo -i`

### Installation of the MySQL Database
It's not required to host the database local at the Raspberry. A remote database is supported as well.

```
apt -y install mariadb-server
```
or if you like mariadb-server 10.6 on ubuntu 20.04 follow this instructions:
https://community.hetzner.com/tutorials/how-to-install-mariadb-10-6-on-ubuntu-20-04

Set the database root (db admin) password during installation!

#### Local database setup
If the database server is located locally (on same host as the daemon), after getting the sources (see below):

```
make install-db
```
This creates the database, the user (for local and remote access) and the grants, name, user and password
are taken from `NAME` in `Make.config` (default `homectl`). As root the login to the database works via
socket, otherwise the root password of the database is prompted. The tables are created by `homectld` at
its first start. The manual way:

```
> mysql -u root -Dmysql -p
  CREATE DATABASE homectl charset utf8;
  CREATE USER 'homectl'@'localhost' IDENTIFIED BY 'homectl';
  GRANT ALL PRIVILEGES ON homectl.* TO 'homectl'@'localhost' IDENTIFIED BY 'homectl';
  flush privileges;
```

#### Remote database setup
if the database is running remote, or you like to have remote access to the database:
```
> mysql -u root -Dmysql -p
 CREATE DATABASE homectl charset utf8;
 CREATE USER 'homectl'@'%' IDENTIFIED BY 'homectl';
 GRANT ALL PRIVILEGES ON homectl.* TO 'homectl'@'%' IDENTIFIED BY 'homectl';
 flush privileges;
```

### Get the sources and configure the build

```
cd /usr/src/
git clone https://github.com/horchi/linux-homectld/
cd linux-homectld
apt -y install dialog
make config
```
`make config` creates / edits `Make.user` interactively, all settings and their defaults come from
`Make.user.template` (it can also be edited by hand, `cp Make.user.template Make.user`):

- first dialog: the switches - the optional services which are built and installed by `make` / `make install`
  (all off by default), for example
  - `W1MQTT`, `BMSMQTT`, `VOTROMQTT`, `VICTRONMQTT`, `I2CMQTT`: the MQTT services for One Wire sensors, battery
    management system, Votronic, Victron (VE.Direct) and I2C sensors (see [hardware](hardware.md))
  - `HOMEMATIC` ([homematic](homematic.md)), `P4` ([p4mqttd](p4.md)), `GPS` ([gps](gps.md)), `GARMIN` ([garmin](garmin.md)),
    `SAMSUNGTV`, `DENON`, `MOPEKA`, `THETFORD`, `VDR`
  - `DECONZ` ([deCONZ](deconz.md)), `FREEATHOME` ([free@home](freeathome.md)): the interfaces of the daemon itself
  - `WOMO`: the motorhome / standalone server setup ([standalone server](standalone-server.md))
- second dialog: the personalization, e.g. `MQTT_HOST`, `SUBNET`, `WIFI_SSID` / `WIFI_PWD` (ESP32 sketches);
  an empty value leaves the setting unset

The previous `Make.user` is kept as `Make.user.bak`. Settings in `Make.user` which are not in the template are kept.
Call `make config` again at any time to change the selection, then `make install`.

### Install the build dependencies

The short way, after `Make.user` is set up:
```
make install-dependencies
```
It installs the packages below via apt, only the missing ones, installed packages are never upgraded.
libgpiod (version 2 needed) and libwebsockets (4.3.0 needed) are built from source if the versions of
the distribution are too old (e.g. Ubuntu 24.04 / Armbian noble ship libgpiod 1.6), the sources go to
`SRC_DIR` from `Make.user` (default `/usr/src`). The optional parts follow the switches of `Make.user`:
WOMO adds mariadb-server, mosquitto and the network tools (dnsmasq, NetworkManager, chrony, LTE modem,
iptables, openvpn), MOPEKA the python BLE modules, THETFORD paho-mqtt and usblini, GARMIN the python venv,
GPS the python modules of the u-blox GPS service (`gps.u-blox`, installed with `make install` like the others).
Always call it via make, the script `contrib/install-dependencies.sh` gets the switches from there.
`DRYRUN=1 make install-dependencies` only shows the commands. The manual way:

```
apt -y install build-essential libssl-dev libcurl4-openssl-dev uuid-dev libcap-dev libsystemd-dev cmake pkg-config net-tools nodejs zlib1g-dev
apt -y install libjansson-dev libmariadb-dev liblua5.3-dev mosquitto-clients jq jo bc util-linux-extra libgpiod-dev gpiod git
```

libwebsockets (at least version 4.3.0) is needed as well, either the package of the distribution
```
apt -y install libwebsockets-dev
```
or self built (if the version of the distribution is too old), don't install both. For permessage-deflate
(compressed websocket traffic) build it with `-DLWS_WITHOUT_EXTENSIONS=OFF`, see
[Get and install libwebsockets](#get-and-install-libwebsockets).

### Bluetooth devices (optional)

```
apt -y install libbluetooth-dev
```

### Local mosquitto broker (if you do NOT use a global one in your network)
```
apt -y install mosquitto
```
#### Make the broker accessible via network

Put this lines into your /etc/mosquitto/mosquitto.conf:
```
listener 1883
allow_anonymous true
```
and restart mosquitto ```systemctl restart mosquitto```

### GPIO library on the Raspberry Pi

Mit libgpiod (besser) - zwingend Version 2 !
```
apt -y install libgpiod-dev
```
zur Not fallback auf wiringpi
```
apt -y install wiringpi
```
### GPIO library on the Odroid

Mit libgpiod (besser) - zwingend Version 2 !
```
apt -y install libgpiod-dev
```
zur Not fallback auf wiringpi
```
apt -y install libwiringpi-dev libwiringpi2 odroid-wiringpi
```

### Get and install libwebsockets
We need to install it manually in case the version shipped with the distribution is to old
(we need at least version v4.3.0)

if the version shipped with the distribution is okay simple
```
apt -y install libwebsockets-dev
```

else get it from git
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
`-DLWS_WITHOUT_EXTENSIONS=OFF` enables the websocket extensions (needs `zlib1g-dev`), without it the
default build has no permessage-deflate and the websocket traffic to the browser goes uncompressed.
`-DLWS_WITH_HTTP3=OFF` is needed for the current `main`: with HTTP/3 (default on since 07/2026) it switches to
GnuTLS, which fails to build with older GnuTLS versions (e.g. Debian bookworm, `gnutls_privkey_derive_secret`).
homectld doesn't need HTTP/3. If a build directory exists from a failed build remove it first.

**Note:** the libwebsockets versions 4.4.0 up to 4.5.8 (and `main` from 06/2025 to 08/2026) have a bug in
permessage-deflate: compressed messages of the browser bigger than about 2 kB are dropped with
`lws_extension_callback_pm_deflate: rx buffer underflow` in the log, the connection is closed (e.g. storing a
dashboard or the setup has no effect). Fixed in `main` since 30.08.2026 (commit `3e9d2ae5e`), so build the
current `main` (or `v4.3-stable`) when the extensions are enabled. A build without extensions isn't affected.

### Build and install the homectld

```
cd /usr/src/linux-homectld
make clean all
make install
```
Now the home control daemon and the services enabled in `Make.user` are installed in folder `/usr/local/bin`
Check `/etc/homectld/daemon.conf` file for setting of your database login. If you have used the defaults above no change is needed.

#### Build on a Raspberry Pi (one with little memory like 1GB)

The compiler needs up to about 700 MB of memory for one source file (`luabind.c` with the Lua bindings, default `DEBUG = 1`).
With 1 GB RAM and the small default swap the compiler is killed by the kernel (out of memory):
```
g++: fatal error: Killed signal terminated program cc1plus
```
Check it with `dmesg | grep -i -E "out of memory|killed process"`, the current memory and swap with
`free -h` and `swapon --show`. Enlarge the swap to 2 GB and call `make` again (without `clean`, without `-j`,
the objects already built are kept):

Raspberry Pi OS up to bookworm (`dphys-swapfile`), if `CONF_MAXSWAP` is set in `/etc/dphys-swapfile` it
has to be at least 2048:
```
dphys-swapfile swapoff
sed -i 's/^#\?CONF_SWAPSIZE=.*/CONF_SWAPSIZE=2048/' /etc/dphys-swapfile
dphys-swapfile setup
dphys-swapfile swapon
```

Debian without swap (no `dphys-swapfile`), active until the next reboot - to keep it add the line
`/swapfile none swap sw 0 0` to `/etc/fstab`:
```
fallocate -l 2G /swapfile
chmod 600 /swapfile
mkswap /swapfile
swapon /swapfile
```
On a SD card the build is slow with swap, `luabind.c` may take some minutes.

## First start of homectld
```
systemctl start homectld
```

### Enable the automatic start at boot
```
systemctl enable homectld
```

### Check its current state

```
systemctl status homectld
```

it should now 'enabled' and in state 'running'!

### Check the log for errors

```
grep -i "error" /var/log/homectld.log
```

## Backup
Backup the data of the homectl database including all recorded values:

```
homectld-backup.sh [-d] [<directory>]
```

The backup is written to `<directory>` (default: the current directory), with `-d` into a sub directory per day (`<directory>/YYYYMMDD`).
The dumps are placed in `dumps/`, beside them `config.tgz`, `user-images.tgz`, `etc.tgz` and `packages.txt`.

This will create the at least this dumps:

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

To import the backup:
```
gunzip NAME-dump.sql.gz
mysql -u homectl -phomectl -Dhomectl <  NAME-dump.sql.gz
```
replace NAME with the name of the dump

## MySQL hints
If you cannot figure out why you get Access denied, remove all entries from the user table that
have Host values with wildcards contained (entries that match `%` or `_` characters).
 A very common error is to insert a new entry with `Host='%'` and `User='some_user'`, thinking that this allows you to specify localhost to connect from the same machine.
The reason that this does not work is that the default privileges include an entry with `Host='localhost'` and `User=''`. Because that entry has a Host value `localhost` that is more specific than `%`, it is used in preference to the new entry when connecting from localhost! The correct procedure is to insert a second entry with `Host='localhost'` and `User='some_user'`, or to delete the entry with `Host='localhost'` and `User=''`.
After deleting the entry, remember to issue a `FLUSH PRIVILEGES` statement to reload the grant tables.

To analyze this you can show all users:
```
use mysql
SELECT host, user FROM user;
```

## Developer notes

### Update Material Design Icons
wget https://cdn.jsdelivr.net/npm/@mdi/font@6.5.95/css/materialdesignicons.min.css
copy to htdocs/css/

[← Back to the overview](../README.md)
