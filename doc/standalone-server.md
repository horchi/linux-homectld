[← Back to the overview](../README.md) | [Deutsch](de/standalone-server.md)

# Stand Alone Server (camper)

Some specials for a 'Stand Alone Server' like I use in my camper.
Since the mini PC (in my case, an Odroid N2+) is being used as a server in this scenario, the network setup is different: eth0 has a static IP address and cannot access the internet. Internet access is provided by a Wi-Fi dongle configured as wlan0. A Wi-Fi access point for the RV’s “internal” network is connected to eth0.

The server also handles IP masquerading to provide all internal clients with Internet access.
Additionally, dnsmasq runs as a DNS server/relay and DHCP service.
Crony is used instead of systemd-timesyncd because the latter proved to be too “fussy” in this setup.

To enable the install some of the provided service configurations
enable it by setting 'WOMO = 1' in Make.user in the projects (source) root directory of the homectld.
`make config` edits Make.user interactively (switches and personalization, needs `apt install dialog`),
the possible settings and their defaults are in Make.user.template.

## IP masquerading, firewall, openvpn

If you use this 'server' for IP masquerading and/or as firewall or like to use openvpn:

```apt -y install iptables openvpn```

## Static/Fixed IP

to get a fixed IP for your eth0 device you find a teplate in contrib/womo/netplan/
just copy it to /etc/netplan:
```
cp contrib/womo/netplan/01-netcfg.yaml /etc/netplan/
```
and adjust the settings, such as the IP address, to your preferences.
The route set there can be deleted, but it generally doesn't cause any problems. In my setup,
it is used to route SatIp broadcat signals from the Minisatip service which I'm running on the Odroid.

<a id="dnsdhcp"></a>
## DNS/DHCP

```apt -y install dnsmasq dnsmasq-utils```

if you call 'make install' of the homectld AFTER the install of dnsmasq the setup (/etc/dnsmasq*) will prepared automatically,
just adjust your inrternal internal subnet by setting ```SUBNET = 192.168.220``` in Make.user (to your subnet)

The page *Setup -> dnsmasq* (admin only, offered if a `dhcp-range` is configured in `/etc/dnsmasq.conf` or
`/etc/dnsmasq.d/`) shows the devices of the DHCP server:

- the devices with a fixed address (`dhcp-host`) and all others which got an address of the dynamic range,
  with name, aliases (`cname`), IP, MAC, end of the lease and the usage of the dynamic range
- *online*: all fixed addresses and the dynamic range are checked once a minute (ping and ARP table) and when the
  page is opened (result after 10 seconds). A device which doesn't answer may sleep, e.g. a phone. *belegt von* shows that another
  device answers at the fixed address. The dot is green for online, blue for a lease without an answer
- *Zuletzt gesehen* is the last answer or the last renewal of the lease. dnsmasq forgets expired leases, therefore
  homectld stores it (table `dnsmasqhosts`), the recording starts with the first start of this version.
  Devices not seen for more than 14 days are found by the filter *Lange nicht gesehen*
- devices with an address configured by themselves don't ask the DHCP server, they are only seen by the check of
  their fixed entry or of the dynamic range
- the pin gives a dynamic device a fixed address outside of the dynamic range, with a name and optional aliases. It adds the
  `dhcp-host` line (and a `cname` line) to the files with the other ones, by default `30-fixed.conf` and `40-alias.conf`
- the pencil changes name, IP and aliases of a device with a fixed address. Its line is changed at its place, further
  fields and comments are kept. The button beside the IP offers the free addresses
  outside of the dynamic range, limited to *Setup -> Daemon -> dnsmasq: Bereich feste Adressen* (e.g.
  `192.168.1.100-192.168.1.199`) if set. A new address must be a free one of the network of the DHCP server, the device takes it
  with the next renewal of its lease or when it connects again
- the lock blocks a device: dnsmasq ignores its requests (`ignore`), it stays in the list as *gesperrt* with its name
  and can be released there. A fixed address, the name and the aliases are kept for the release. This is no protection of the
  network: the device keeps its address until the lease expires and it can use an address configured by itself
- deleting a device with a fixed address removes its `dhcp-host` line and the `cname` lines of its aliases (the previous file is kept as `<file>~`),
  dnsmasq is restarted 5 seconds after the last change. Entries of `/etc/hosts` are not touched. A device with a
  dynamic address can be deleted when it is offline, its lease is released. It comes back if it asks for an address again

### Presence

Each device with a fixed address and a name is offered as sensor of the type `PRES` (*Anwesenheit*), e.g. the phones of
the residents. They are created inactive, activate the needed ones in the IO setup and give them a title there.
*Setup -> Daemon -> Anwesenheit: Geräte* limits them by a regular expression on the name (case insensitive, empty: all),
e.g. `^iphone-|^ipad-`. Sensors created before are kept, they are no longer updated.

- the state is updated once a minute, *da* if the device was seen within the last 15 minutes (*Setup -> Daemon ->
  Anwesenheit: abwesend nach*). A sleeping phone doesn't answer each check, a short time reports it as absent in between
- *weg seit* is the time the device was seen last
- the HTML widget template *Anwesenheit* shows up to 8 persons, its parameters are the sensors (`p1` ... `p8`) and
  optional names (`n1` ... `n8`, default is the title of the sensor). Persons without a sensor are hidden
- the sensors can be used like all others, e.g. in LUA scripts, scenes or as a symbol widget
- an iPhone needs a fixed MAC for this WLAN: *Settings -> WLAN -> (i) -> Private Wi-Fi Address* must not be *Rotating*

## Time synchronization

Falls es Aufgrund der Art der Netzwerk/Internet Anbindung mit dem systemd-timesyncd
zu Probmelmen kommt auf chroony umstellen
```
apt -y install chrony
systemctl disable --now systemd-timesyncd
systemctl enable --now chrony
```
### Check
```
chronyc tracking
timedatectl
```

## IP masquerading

to act as a router some settings IP table rules are necessary, this are prepared in the fwpn script.
which is also set up as a systems service (fwpn.service). All you have to do is update your subnet in /etc/default/fwpn.
The other options in fwpn can also be overridden via /etc/default/fwpn.
Note that the MSQ_DEV in fwpn can be switched via the msqdevice.sh script service in the web frontend if the internet is accessed via usb0 rather than wlan0, for example

## Alfa Tube-U4G LTE USB Modem

```
apt install modemmanager usb-modeswitch libqmi-utils network-manager
```

Für den Internet Zugangmittels einem Alfa Tube-U4G LTE USB Modem wird das Script `lte-autoconnect.sh` nebst zugehörigen Service `lte-modem.service`
installiert. Damit kann die Verbindung mittels:
```
systemctl start lte-modem.service
systemctl stop lte-modem.service
```
gestartet bzw. wieder beendet werden. Das ist auch ins Dashboard der GUI integriert.
Sofern die Verbindung nach jedem boot automatisch aktiviert werden soll kann man den Service stattdessen enabeln:
```
systemctl enable lte-modem.service
```

### Check der Verbindung und Signal Qualität
```
mmcli -m $(mmcli -L | grep -oP 'Modem/\K[0-9]+') --signal-get
```

### Zyklischen Check der LTE Verbindung mit Auto Reconnect bei Verbindungsverlust einrichten

Alle 5 Minuten mittels crontab Eintrag checken
```(crontab -l 2>/dev/null | grep -Fv "/usr/local/bin/lte-autoconnect.sh"; echo "*/5 * * * * /usr/local/bin/lte-autoconnect.sh > /dev/null 2>&1") | crontab -```
Wenn der Service 'lte-modem.service' absichtlich 'aus' ist führt das NICHT zu Neu-Verbindung!

### Hinweis zum USB Port

Das Tube-U4G kann manchmal viel Strom ziehen (besonders bei schlechtem Empfang beim Senden).
Da am Odroid bereits viele USB-Geräte hängen achte darauf, dass der Tube-U4G an einem der USB 3.0 Ports (blau) hängt.
Falls es Verbindungsabbrüche gibt, könnte ein aktiver USB-Hub mit eigener Stromversorgung nötig sein, aber der N2+ liefert an
den blauen Ports normalerweise genug Saft.

[← Back to the overview](../README.md)
