[← Zurück zur Übersicht](README.md) | [English](../homematic.md)

# HomeMatic

Die HomeMatic-Rollläden werden angebunden

- über Node-RED und eine CCU (wie bisher) oder
- direkt über einen **CUL868 USB-Stick** (busware) und den Dienst `hmmqtt` - ohne CCU und ohne Node-RED

Ausgewählt wird das unter *Setup -> HomeMatic -> Anbindung* (`Aus`, `Node-RED`, `hmmqtt`).

<a id="hmmqtt-with-a-cul-stick"></a>
## hmmqtt mit einem CUL-Stick

Bisher unterstützt: die Rollladenaktoren `HM-LC-Bl1PBU-FM`, `HM-LC-Bl1-FM`, `HM-LC-Bl1-SM`, `HM-LC-Bl1-PB-FM`.

1. Die culfw auf den CUL flashen (er wird ohne Firmware geliefert), siehe [homematic/README.md](../../homematic/README.md)
2. `HOMEMATIC = 1` in `Make.user` ergänzen, `make install`
3. Gerät und Adresse der Zentrale in `/etc/default/hmmqtt` setzen:
   `-d /dev/serial/by-id/usb-busware.de_CUL868-if00 -i <hmId>`.
   Beim Umstieg von einer CCU deren Adresse nehmen (`/etc/config/ids` der CCU, `BidCoS-Address`),
   dann arbeiten die an der CCU angelernten Geräte ohne neues Anlernen weiter.
   Die CCU und den CUL nie gleichzeitig mit derselben Adresse betreiben
4. `systemctl enable --now hmmqtt`
5. WEBIF *Setup -> HomeMatic -> Anbindung* = `hmmqtt`

Mit `hmmqtt` gibt es im Setup-Menü die Seite *HomeMatic*:

- Zustand des Dienstes und des CUL
- *Anlernen* (60 s, dann die Konfigurationstaste des Geräts drücken)
- Statusabfrage aller Geräte
- Geräteliste (Name, Typ, Seriennummer, Funkadresse, Firmware, Position, Laufzeiten, zuletzt gehört, Signal) mit
  *Abmelden*, bei Rollläden *Lesen* (Laufzeiten des Aktors) und *Laufzeiten*

Die Rollläden erscheinen wie bisher als Sensoren `HMB`, die Namen werden im Sensor Setup vergeben.

<a id="running-times-of-the-blinds"></a>
### Laufzeiten der Rollläden

Der Rollladenaktor hat keinen Positionssensor und erkennt die Endlagen nicht: Er berechnet die Position (%) aus seinen
Referenzlaufzeiten für ab und auf. Passen sie nicht zum Rollladen, stimmen die %-Werte nicht. Die Laufzeiten sind
Register des Aktors, sie lassen sich jederzeit schreiben, neu anlernen muss man dafür nicht (Werkseinstellung 50 s, an
einer früheren CCU eingestellte Werte bleiben erhalten).

*Laufzeiten* öffnet ein Feld mit den Laufzeiten ab / auf und dem Wert bei halber Höhe:

- die Werte eingeben (z. B. mit der Stoppuhr gemessen) und *Schreiben*: Die Laufzeiten werden in den Aktor geschrieben und
  zurückgelesen, das Ergebnis steht in der Ereigniszeile
- *Ab messen* / *Auf messen* als Stoppuhr: Der Rollladen fährt ganz normal von einer Endlage in die andere (er muss für
  *Ab messen* oben, für *Auf messen* unten stehen). *Halbe Höhe* klicken, wenn das Fenster halb verdeckt / halb frei ist
  (optional), und in der Endlage *Ist unten* / *Ist oben* - die Zeiten werden in die Felder übernommen. Beim Messen wird
  nichts in den Aktor geschrieben. Ist eine Laufzeit des Aktors zu kurz, um die Endlage zu erreichen, zuerst eine längere
  eintragen und schreiben.

*Halbe Höhe*: Die % eines Rollladens sind der Anteil seiner Laufzeit, nicht der Fensterhöhe (oben ist die Rolle dick, am
Ende schließen sich nur noch die Lamellen), z. B. ist er bei 50 % fast zu. Mit dem Wert des Aktors bei halber Höhe (leer:
keiner) rechnet der Dienst die % um: Die im WEBIF sind dann die sichtbaren (0 → 0, 50 → halbe Höhe, 100 → 100, dazwischen
linear).

Nach dem Schreiben stimmen die %-Werte ab der nächsten Fahrt in eine Endlage (dort gleicht der Aktor seine Position ab).

<a id="ccu-via-node-red-notes"></a>
## CCU über Node-RED (Notizen)

Den Rollladen `HMB:2` über Node-RED / CCU ganz schließen (MQTT):
```
mosquitto_pub --quiet -L mqtt://192.168.1.101:1883/homectld2mqtt/nodered -m '{ "id":"HMB:2","bri":0 }'
```
auf 50 %:
```
mosquitto_pub --quiet -L mqtt://192.168.1.101:1883/homectld2mqtt/nodered -m '{ "id":"HMB:2","bri":50 }'
```

[← Zurück zur Übersicht](README.md)
<!-- en: 6204e3c41e434dfb66f7ef5002a21b12de2867f0 -->
