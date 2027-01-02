[← Zurück zur Übersicht](README.md) | [English](../standalone-server.md)

<a id="stand-alone-server-camper"></a>
# Stand Alone Server (Wohnmobil)

Einige Besonderheiten für einen 'Stand Alone Server', wie ich ihn im Wohnmobil verwende.
Hier dient der Mini-PC (bei mir ein Odroid N2+) als Server, deshalb ist das Netzwerk anders aufgebaut: eth0 hat eine feste
IP-Adresse und keinen Zugang zum Internet. Den liefert ein WLAN-Dongle, eingerichtet als wlan0. An eth0 hängt ein WLAN Access
Point für das "interne" Netz des Wohnmobils.

Der Server macht auch das IP-Masquerading, damit alle internen Geräte ins Internet kommen.
Außerdem läuft dnsmasq als DNS-Server/Relay und DHCP-Dienst.
Statt systemd-timesyncd wird chrony verwendet, da sich ersterer in diesem Aufbau als zu "pingelig" erwiesen hat.

Um die dafür mitgelieferten Konfigurationen der Dienste zu installieren, in Make.user im Hauptverzeichnis der Quellen von
homectld 'WOMO = 1' setzen.
`make config` bearbeitet Make.user im Dialog (Schalter und persönliche Angaben, braucht `apt install dialog`), die möglichen
Einstellungen und ihre Vorgaben stehen in Make.user.template.

## IP-Masquerading, Firewall, openvpn

Soll dieser 'Server' IP-Masquerading machen und/oder als Firewall dienen oder openvpn verwenden:

```apt -y install iptables openvpn```

<a id="static-fixed-ip"></a>
## Feste IP

Für eine feste IP an eth0 liegt eine Vorlage in contrib/womo/netplan/, sie wird einfach nach /etc/netplan kopiert:
```
cp contrib/womo/netplan/01-netcfg.yaml /etc/netplan/
```
Dann die Einstellungen wie die IP-Adresse anpassen.
Die dort gesetzte Route kann gelöscht werden, stört in der Regel aber nicht. Bei mir leitet sie die Broadcast-Signale für SatIp
des Dienstes Minisatip weiter, der auf dem Odroid läuft.

<a id="dnsdhcp"></a>
## DNS/DHCP

```apt -y install dnsmasq dnsmasq-utils```

Wird 'make install' von homectld NACH der Installation von dnsmasq aufgerufen, ist dessen Konfiguration (/etc/dnsmasq*)
automatisch vorbereitet. Nur das interne Subnetz muss mit ```SUBNET = 192.168.220``` in Make.user angepasst werden (auf das
eigene Subnetz)

Die Seite *Setup -> dnsmasq* (nur für Administratoren, vorhanden, wenn in `/etc/dnsmasq.conf` oder `/etc/dnsmasq.d/` eine
`dhcp-range` eingerichtet ist) zeigt die Geräte des DHCP-Servers:

- die Geräte mit fester Adresse (`dhcp-host`) und alle anderen, die eine Adresse aus dem dynamischen Bereich bekommen haben,
  mit Name, Aliasen (`cname`), IP, MAC, Ende der Lease und der Belegung des dynamischen Bereichs
- *online*: Alle festen Adressen und der dynamische Bereich werden einmal pro Minute geprüft (Ping und ARP-Tabelle) sowie beim
  Öffnen der Seite (Ergebnis nach 10 Sekunden). Ein Gerät, das nicht antwortet, schläft vielleicht, z. B. ein Smartphone.
  *belegt von* zeigt, dass ein anderes Gerät unter der festen Adresse antwortet. Der Punkt ist grün bei online, blau bei einer
  Lease ohne Antwort
- *Zuletzt gesehen* ist die letzte Antwort oder die letzte Erneuerung der Lease. dnsmasq vergisst abgelaufene Leases, deshalb
  speichert homectld es (Tabelle `dnsmasqhosts`), aufgezeichnet wird ab dem ersten Start dieser Version.
  Geräte, die länger als 14 Tage nicht gesehen wurden, findet der Filter *Lange nicht gesehen*
- Geräte mit selbst eingestellter Adresse fragen den DHCP-Server nicht, sie fallen nur bei der Prüfung ihres festen Eintrags
  oder des dynamischen Bereichs auf
- die Stecknadel gibt einem dynamischen Gerät eine feste Adresse außerhalb des dynamischen Bereichs, mit einem Namen und
  optional Aliasen. Sie ergänzt die Zeile `dhcp-host` (und eine Zeile `cname`) in den Dateien, in denen die anderen stehen, mit
  der Vorgabe `30-fixed.conf` und `40-alias.conf`
- der Stift ändert Name, IP und Aliase eines Geräts mit fester Adresse. Seine Zeile wird an ihrer Stelle geändert, weitere
  Felder und Kommentare bleiben erhalten. Der Knopf neben der IP bietet die freien Adressen außerhalb des dynamischen Bereichs
  an, begrenzt auf *Setup -> Daemon -> dnsmasq: Bereich feste Adressen* (z. B. `192.168.1.100-192.168.1.199`), wenn gesetzt.
  Eine neue Adresse muss eine freie aus dem Netz des DHCP-Servers sein, das Gerät übernimmt sie mit der nächsten Erneuerung
  seiner Lease oder wenn es sich neu verbindet
- das Schloss sperrt ein Gerät: dnsmasq ignoriert seine Anfragen (`ignore`), es bleibt als *gesperrt* mit seinem Namen in der
  Liste und lässt sich dort wieder freigeben. Feste Adresse, Name und Aliase bleiben für die Freigabe erhalten. Das ist kein
  Schutz für das Netz: Das Gerät behält seine Adresse, bis die Lease abläuft, und kann eine selbst eingestellte verwenden
- das Löschen eines Geräts mit fester Adresse entfernt seine Zeile `dhcp-host` und die `cname`-Zeilen seiner Aliase (die
  vorherige Datei bleibt als `<file>~` erhalten), dnsmasq wird 5 Sekunden nach der letzten Änderung neu gestartet. Einträge in
  `/etc/hosts` bleiben unberührt. Ein Gerät mit dynamischer Adresse lässt sich löschen, wenn es offline ist, seine Lease wird
  freigegeben. Es kommt wieder, sobald es erneut nach einer Adresse fragt

<a id="presence"></a>
### Anwesenheit

Jedes Gerät mit fester Adresse und Namen wird als Sensor vom Typ `PRES` (*Anwesenheit*) angeboten, z. B. die Smartphones der
Bewohner. Angelegt werden sie inaktiv, die gewünschten im IO Setup aktivieren und ihnen dort einen Titel geben.
*Setup -> Daemon -> Anwesenheit: Geräte* begrenzt sie durch einen regulären Ausdruck für den Namen (Groß- / Kleinschreibung
egal, leer: alle), z. B. `^iphone-|^ipad-`. Vorher angelegte Sensoren bleiben, werden aber nicht mehr aktualisiert.

- der Zustand wird einmal pro Minute aktualisiert, *da*, wenn das Gerät in den letzten 15 Minuten gesehen wurde (*Setup ->
  Daemon -> Anwesenheit: abwesend nach*). Ein schlafendes Smartphone beantwortet nicht jede Prüfung, bei einer kurzen Zeit gilt
  es zwischendurch als abwesend
- *weg seit* ist der Zeitpunkt, zu dem das Gerät zuletzt gesehen wurde
- die Vorlage *Anwesenheit* für das HTML-Widget zeigt bis zu 8 Personen, ihre Parameter sind die Sensoren (`p1` ... `p8`) und
  optional Namen (`n1` ... `n8`, Vorgabe ist der Titel des Sensors). Personen ohne Sensor sind ausgeblendet
- die Sensoren lassen sich wie alle anderen verwenden, z. B. in Lua-Skripten, Szenen oder als Symbol-Widget
- ein iPhone braucht für dieses WLAN eine feste MAC: *Einstellungen -> WLAN -> (i) -> Private WLAN-Adresse* darf nicht auf
  *Rotierend* stehen

<a id="time-synchronization"></a>
## Zeitsynchronisation

Falls es aufgrund der Art der Netzwerk- / Internet-Anbindung mit systemd-timesyncd zu Problemen kommt, auf chrony umstellen
```
apt -y install chrony
systemctl disable --now systemd-timesyncd
systemctl enable --now chrony
```
<a id="check"></a>
### Prüfen
```
chronyc tracking
timedatectl
```

## IP-Masquerading

Um als Router zu arbeiten, sind einige Regeln für iptables nötig, sie sind im Skript fwpn vorbereitet, das auch als Systemdienst
eingerichtet ist (fwpn.service). Es muss nur das eigene Subnetz in /etc/default/fwpn eingetragen werden.
Auch die anderen Optionen von fwpn lassen sich in /etc/default/fwpn überschreiben.
MSQ_DEV in fwpn lässt sich mit dem Skript msqdevice.sh im WEB Interface umschalten, wenn der Zugang zum Internet z. B. über
usb0 statt wlan0 läuft

## Alfa Tube-U4G LTE USB-Modem

```
apt install modemmanager usb-modeswitch libqmi-utils network-manager
```

Für den Internet-Zugang mit einem Alfa Tube-U4G LTE USB-Modem wird das Skript `lte-autoconnect.sh` mit dem zugehörigen Dienst
`lte-modem.service` installiert. Damit wird die Verbindung mit
```
systemctl start lte-modem.service
systemctl stop lte-modem.service
```
gestartet bzw. wieder beendet. Das ist auch in das Dashboard integriert.
Soll die Verbindung nach jedem Booten automatisch aufgebaut werden, den Dienst stattdessen aktivieren:
```
systemctl enable lte-modem.service
```

<a id="check-der-verbindung-und-signal-qualität"></a>
### Verbindung und Signalqualität prüfen
```
mmcli -m $(mmcli -L | grep -oP 'Modem/\K[0-9]+') --signal-get
```

<a id="zyklischen-check-der-lte-verbindung-mit-auto-reconnect-bei-verbindungsverlust-einrichten"></a>
### Regelmäßige Prüfung der LTE-Verbindung mit automatischem Neuverbinden einrichten

Alle 5 Minuten per crontab-Eintrag prüfen
```(crontab -l 2>/dev/null | grep -Fv "/usr/local/bin/lte-autoconnect.sh"; echo "*/5 * * * * /usr/local/bin/lte-autoconnect.sh > /dev/null 2>&1") | crontab -```
Ist der Dienst 'lte-modem.service' absichtlich 'aus', führt das NICHT zu einer neuen Verbindung!

### Hinweis zum USB-Port

Das Tube-U4G kann manchmal viel Strom ziehen (besonders bei schlechtem Empfang beim Senden).
Da am Odroid bereits viele USB-Geräte hängen, sollte das Tube-U4G an einem der USB-3.0-Ports (blau) stecken.
Gibt es Verbindungsabbrüche, könnte ein aktiver USB-Hub mit eigener Stromversorgung nötig sein, normalerweise liefert der N2+
an den blauen Ports aber genug Strom.

[← Zurück zur Übersicht](README.md)
<!-- en: 3a4004163952591c30ff5b09c88a0fc2d62a11e1 -->
