[← Zurück zur Übersicht](README.md) | [English](../webif.md)

<a id="the-web-interface"></a>
# Das WEB Interface

Benutzer und Passwort für die erste Anmeldung am WEB Interface:
```
User: homectl
Password: homectl
```

<a id="connect-to-the-web-interface"></a>
## Das WEB Interface aufrufen

Der voreingestellte Port ist 61109, das WEB Interface ist unter dieser URL erreichbar (your-ip ersetzen):

http://your-ip:61109

<a id="url-parameters"></a>
### URL-Parameter

`kiosk` - im Kiosk-Modus starten:

| Wert | Menü | Dashboard-Symbole | Höhe der Widgets |
|---|---|---|---|
| 0 | mit | normal | Faktor für normale Widget-Höhe |
| 1 | ohne | groß | Faktor für Kiosk-Widget-Höhe |
| 2 | mit | groß | Faktor für Kiosk-Widget-Höhe |
| 3 | mit | groß | Faktor für normale Widget-Höhe |
| 4 | wie 1, zusätzlich ohne die Dashboard-Leiste (um ein einzelnes Dashboard zu zeigen, siehe `dash`) | | |

Die großen Symbole lassen sich mit der Option *Große Dashboard Symbole* (*Setup -> Konfiguration -> WEB Interface*) auch
dauerhaft einschalten, der URL-Parameter `kiosk` hat Vorrang.

Weitere Parameter:

- `heightFactor`
- `group`
- `backTime`
- `page` - die Startseite (dashboard, setup, chart, ...)
- `dash` - das Dashboard, mit dem gestartet wird (ID des Dashboards)
- `tab` - der Tab der Seite p4menu (menu, errors, cmd, pellets, schema)

Beispiel für den Start im Kiosk-Modus 2:

http://your-ip:61109/index.html?kiosk=2

<a id="ios-home-screen-app"></a>
### App auf dem iOS Home-Bildschirm

Das WEB Interface lässt sich auf den Home-Bildschirm legen (Safari -> Teilen -> 'Zum Home-Bildschirm') und läuft dann wie
eine eigene App. Die Statusleiste ist transparent, die Menüzeile steht fest am oberen Rand (seit iOS 27 wird scrollender
Inhalt unter der Statusleiste unscharf, ein festes Element bleibt scharf). Hinweis: iOS merkt sich die Einstellungen der
Seite pro Icon. Sieht das Layout nach einem Update von homectld seltsam aus, das Icon löschen und neu anlegen.

<a id="switch-by-smartphone-shortcuts"></a>
### Schalten mit Kurzbefehlen des Smartphones

Einzelne Sensoren (Lichter, Steckdosen, Rollläden, Szenen, Skripte, ...) können über ein Icon auf dem Home-Bildschirm
geschaltet werden, ohne das WEB Interface zu öffnen. Der Daemon bietet dafür einen HTTP-Aufruf:

```
POST /api/switch?sensor=<type>:<address>&action=toggle|on|off
Authorization: Bearer <token>
```

URL und Token stehen im Info-Dialog des Widgets (auf den Titel klicken), Tab `Kurzbefehl`, jeweils mit einem Knopf zum
Kopieren. Das Token gibt es auch auf der Seite des Benutzers (Menü `User`). Der Tab erscheint nur bei Sensoren, die der
Benutzer schalten darf.

Es gibt zwei Wege, sie lassen sich kombinieren: ein Kurzbefehl pro Sensor (eigenes Icon, ein Tipp) oder ein Kurzbefehl
für alles (zeigt eine Liste zur Auswahl, die im WEB Interface gepflegt wird).

<a id="a-shortcut-per-sensor"></a>
#### Ein Kurzbefehl pro Sensor

Für iPhone und Android, jeweils eigene Schritte.

##### iPhone

Mit der App 'Kurzbefehle':

1. Im Info-Dialog des Widgets, Tab `Kurzbefehl`, die Aktion wählen (`Umschalten`, `Ein`, `Aus`; bei Rollläden ist `Ein`
   auf und `Aus` zu) und die URL kopieren
2. Einen neuen Kurzbefehl mit der Aktion 'Inhalte von URL abrufen' anlegen und die URL einfügen
3. Die Aktion aufklappen und als Methode `POST` wählen
4. Den Header anlegen, die App nennt ihn 'Neue Überschrift' (nicht 'Neues Feld'): links `Authorization`, rechts das Token
   einfügen (es beginnt mit `Bearer `). Der Haupttext der Anfrage bleibt leer
5. Optional: die Aktion 'Mitteilung anzeigen' mit den Inhalten der URL hinzufügen, z. B. `Flur: ein`
6. Mit dem Play-Knopf testen, beim ersten Mal den Zugriff auf die Adresse erlauben
7. Name, Symbol und Farbe wählen und 'Zum Home-Bildschirm' hinzufügen

Für den nächsten Sensor den Kurzbefehl duplizieren (lange drücken) und URL, Name und Symbol ersetzen, das Token bleibt
erhalten.

##### Android

Mit der App 'HTTP Shortcuts' (https://http-shortcuts.rmy.ch):

1. Im Info-Dialog des Widgets, Tab `Kurzbefehl`, die Aktion wählen und die URL kopieren
2. In der App einen 'Normaler HTTP Shortcut' mit Name und Icon anlegen
3. 'Allgemeine Einstellungen': Methode `POST` und die URL
4. 'Request-Header': den Header `Authorization` hinzufügen, als Wert das Token einfügen (es beginnt mit `Bearer `).
   Der Request-Body bleibt leer
5. 'Response-Einstellungen': die Response als Toast-Popup anzeigen, z. B. `Flur: ein`
6. Testen, dann in der Liste der App lange auf den Shortcut drücken, 'Auf Homescreen platzieren'

<a id="one-shortcut-for-all"></a>
#### Ein Kurzbefehl für alles

Jeder Benutzer hat seine eigene Liste. Einträge kommen mit dem Knopf `In meine Liste` im Tab `Kurzbefehl` dazu (die
gewählte Aktion gehört zum Eintrag, ein Rollladen kann also zweimal darin stehen, als auf und zu). Auf der Seite des
Benutzers (Menü `User`) werden sie umbenannt, sortiert und entfernt. Der Titel beginnt mit einem Emoji als Symbol, auch das
lässt sich dort ändern.

Änderungen an der Liste erfordern keine Änderung am Kurzbefehl, er wird nur einmal angelegt. Für iPhone und Android,
jeweils eigene Schritte.

##### iPhone

Mit der App 'Kurzbefehle':

1. 'Inhalte von URL abrufen': die URL von der Seite des Benutzers (`URL kopieren` bei der Liste), Methode `GET`, Header
   ('Neue Überschrift') `Authorization` mit dem Token, das auch auf dieser Seite steht
2. Den Text in eine Liste zerlegen, die Aktion aus dem Bereich Text mit dem Trennzeichen 'Neue Zeilen' (nicht 'Teilen'
   zum Verschicken): die Inhalte der URL nach neuen Zeilen
3. 'Aus Liste auswählen' (nicht 'Liste', die zeigt die Einträge `Eins` und `Zwei`): der geteilte Text
4. Noch einmal 'Inhalte von URL abrufen': dieselbe URL und derselbe Header, Methode `POST`, Haupttext `JSON` mit einem
   neuen Feld ('Neues Feld') vom Typ Text, Schlüssel `entry`, als Wert die Variable 'Ausgewähltes Objekt' wählen
5. 'Mitteilung anzeigen' mit den Inhalten der URL aus Schritt 4

Vor der Weitergabe an andere Benutzer das Token aus den Schritten 1 und 4 entfernen. Mit dem eigenen Token bekommt jeder
seine eigene Liste.

Die Aufrufe dahinter: `GET /api/shortcuts` liefert die Titel (einer pro Zeile), `POST /api/shortcuts` mit dem JSON-Text
`{ "entry" : "<Titel>" }` schaltet den Eintrag.

##### Android

In der App 'HTTP Shortcuts' (https://http-shortcuts.rmy.ch) einen 'Scripting-Shortcut' (bei den fortgeschrittenen
Typen) mit diesem Code anlegen. Die URL durch die von der Seite des Benutzers ersetzen (`URL kopieren` bei der Liste) und
`Bearer <token>` durch das kopierte Token:

```js
const url = 'http://your-ip:61109/api/shortcuts';
const auth = { 'Authorization': 'Bearer <token>' };

const text = r => r.response ? r.response.body : r.networkError;
const list = sendHttpRequest(url, { headers: auth });

if (list.status != 'success') {
   showDialog(text(list));
} else {
   const entry = showSelection(list.response.body.split('\n'));

   if (entry) {
      showToast(text(sendHttpRequest(url, { method: 'POST', headers: auth, body: JSON.stringify({ entry: entry }) })));
   }
}
```

Er zeigt die Liste, schaltet den gewählten Eintrag und zeigt die Antwort an.

<a id="messages"></a>
#### Meldungen

| Meldung | Ursache |
|---|---|
| `Token unbekannt` | Header `Authorization` fehlt, Token unvollständig oder zurückgesetzt |
| `Nur mit der Methode POST möglich` | als Methode ist noch `GET` gewählt |
| `Keine Berechtigung` | der Benutzer darf diesen Sensor nicht schalten |
| `Die Liste ist leer` | der Benutzer hat noch keinen Eintrag in seiner Liste |
| `Eintrag fehlt (Feld 'entry')` | der Schlüssel des JSON-Felds heißt nicht `entry` oder der Wert ist leer |
| `'...' ist nicht in der Liste` | falsche Variable als Wert, oder der Eintrag wurde inzwischen umbenannt |

<a id="notes"></a>
#### Hinweise

- Das Token ist das der Anmeldung, es gehört zum Benutzer mit allen seinen Rechten. Vor dem Teilen eines Kurzbefehls
  entfernen. Geht ein Handy verloren, das Token zurücksetzen (Setup-Seite der Benutzer, `Reset Token`). Danach müssen
  sich alle Geräte dieses Benutzers neu anmelden, und ihre Kurzbefehle brauchen das neue Token.
- Bei HTTPS muss das Handy dem Zertifikat vertrauen, ein selbst signiertes muss auf dem Handy installiert werden.
- Test mit curl: `curl -X POST -H 'Authorization: Bearer <token>' 'http://your-ip:61109/api/switch?sensor=SCN:0x01&action=on'`

<a id="first-steps-with-the-web-interface"></a>
## Erste Schritte mit dem WEB Interface

<a id="layout-of-a-dashboard"></a>
### Layout eines Dashboards

Die Option `Layout` des Dashboards (Setup-Modus, Stift des Dashboards):

- `Fließend`: Zeile für Zeile, ein höheres Widget macht seine ganze Zeile höher
- `Raster`: ein höheres Widget reicht über mehrere Zeilen, die Widgets daneben füllen sie auf
- `Frei`: jedes Widget hat seine eigene Position. `Widgets pro Zeile` legt fest, wie viele Widgets der Breite 1
  nebeneinander passen, die Anordnung ist auf allen Displays gleich. Der von den Widgets belegte Bereich wird zentriert
  (nicht im Setup-Modus). In einem schmaleren Fenster wird zuerst der freie Platz links und rechts kleiner, dann die
  Widgets. Beim Wechsel auf `Frei` wird die aktuelle Anordnung übernommen.

Der Setup-Modus zeigt das Raster (eine Zelle ist ein Viertel-Widget). In allen Layouts wird die Größe eines Widgets durch
Ziehen an seiner Ecke unten rechts geändert.

Die Widgets im Layout `Frei` im Setup-Modus anordnen, in Schritten von einem Viertel-Widget:

- verschieben: das Widget ziehen (Touch: am Titel), ein Widget gleicher Größe tauscht den Platz, andere rücken nach unten
- anderes Dashboard: das Widget auf dessen Knopf ziehen
- `Esc` bricht ab, der Knopf mit dem Pfeil schließt die Lücken (alle Widgets rücken nach oben)

Auf kleinen Displays (Handy) werden die Widgets automatisch in derselben Reihenfolge angeordnet und lassen sich nicht
verschieben. Abstandhalter `Zeilenumbruch` / `Zentrieren` ohne Titel werden nicht angezeigt, sie werden nur für die anderen
Layouts gebraucht.

<a id="to-enable-some-sensors"></a>
### Sensoren aktivieren

1. Am WEB Interface anmelden
2. *Setup -> IO Setup* öffnen
3. Die gewünschten Sensoren aktivieren (zum Beispiel Skript-Sensoren)

Skript-Sensoren sind die Skripte in `/etc/homectld/scripts.d` (Vorlagen `example_sensor.sh` und `example_switch.sh`), ein
Sensor pro Skript. `dvb-signal.sh` ist ein Schalter zum Ausrichten einer Satellitenschüssel: Ein Klick startet eine
Überwachung, die `dvb-fe-tool --femon` (Paket `dvb-tools`) liest und etwa einmal pro Sekunde Lock, Signalpegel und C/N als
Text des Widgets anzeigt (Typ SymbolText). Ein zweiter Klick oder 30 Minuten beenden sie. Die Nummer des Adapters ist das
Argument des Sensors (IO Setup, Vorgabe 0). Für Lock und C/N muss das Frontend auf einen Sender eingestellt sein, z. B.
durch einen laufenden Stream von minisatip.

Ein Skript kann eine Auswahl für den Widget-Typ Choice anbieten: Es meldet `"kind":"text"`, den aktuellen Wert als `text`
und die durch Komma getrennten `choices`. Bei einer Auswahl wird es mit dem Kommando `switch` und dem gewählten Wert als
5. Argument aufgerufen (nur Werte aus `choices` werden angenommen).

Manche Sensor-Kategorien gibt es erst, wenn der zugehörige Dienst aktiviert ist und läuft. Einen solchen Dienst kann man
selbst schreiben, in C/C++, Python, als Shell-Skript und in vielen anderen Sprachen. Die Schnittstelle zwischen diesen
Diensten und homectld ist MQTT. Sie ist hier noch nicht vollständig beschrieben, vorerst helfen nur die Beispiele und der
Code.

Für einige verbreitete Komponenten und Geräte gibt es schon Dienste:
- Kühlschränke von Thetford
- Gasfüllstand-Sensor von Mopeka
- One-Wire-Sensoren
- Votronic MPP-Laderegler und VCC-Ladewandler (Booster)
- Victron (zumindest die Anbindung des Wechselrichters funktioniert schon)
- RTL433-Funksensoren
- BMS (die weit verbreitete Variante, die auch Liontron verwendet)

<a id="points-to-check"></a>
### Zu prüfen
- Das Gerät neu starten und prüfen, ob homectld beim Hochfahren automatisch startet

[← Zurück zur Übersicht](README.md)
<!-- en: c218ed8cfd2188b0f8746b64775b74ce85ea26b8 -->
