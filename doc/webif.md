[← Back to the overview](../README.md) | [Deutsch](de/webif.md)

# The WEB interface

The default username and password for login to the web interface is:
```
User: homectl
Password: homectl
```

## Connect to the WEB interface

The default Port is 61109. You reach the WEB interface with this url (replace your-ip):

http://your-ip:61109

### URL Parameters

kiosk   - start in kiosk mode:

// 0 - with menu,    normal dash symbols, use normal-widget-height-factor
// 1 - without menu, big dash symbols,    use kiosk-widget-height-factor
// 2 - with menu,    big dash symbols,    use kiosk-widget-height-factor
// 3 - with menu,    big dash symbols,    use normal-widget-height-factor
// 4 - like 1 but without the dashboard bar (to show a single dashboard, see parameter dash)

The big dash symbols can also be enabled permanently by the config option
'Große Dashboard Symbole' (Setup -> Konfiguration -> WEB Interface), the URL parameter kiosk has priority.

heightFactor
group
backTime
page - specify the start page (dashboard, setup, chart, ...)
dash - specify the start page of the dashboard (dashbord ID)
tab  - specify the tab of the page p4menu (menu, errors, cmd, pellets, schema)

For example to start in kiosk mode 2

http://your-ip:61109/index.html?kiosk=2

### iOS home screen app

The WEB interface can be added to the iOS home screen (Safari -> share -> 'Add to Home Screen') and runs
as a standalone app then. The status bar is transparent, the menu row is fixed at the top (since iOS 27
the status bar blurs scrolling content below it, a fixed element stays sharp). Note: iOS caches the
page settings per icon, after an update of homectld delete and re-add the icon if the layout looks odd.

### Switch by smartphone shortcuts

Single sensors (lights, sockets, blinds, scenes, scripts, ...) can be switched by an icon on the home screen, without
opening the WEB interface. The daemon provides a HTTP request for it:

```
POST /api/switch?sensor=<type>:<address>&action=toggle|on|off
Authorization: Bearer <token>
```

The URL and the token are found in the info dialog of the widget (click on its title), tab `Kurzbefehl`, each with a
button to copy it. The token is also on the page of the user (menu `User`). The tab is shown only for sensors the user
may switch.

There are two ways, they can be combined: a shortcut per sensor (own icon, one tap) or one shortcut for all (shows a
list to choose from, maintained in the WEB interface).

#### A shortcut per sensor

For iPhone and Android, each with its own steps.

##### iPhone

With the app 'Shortcuts' (Kurzbefehle), the German names in brackets:

1. In the info dialog of the widget, tab `Kurzbefehl`, select the action (`Umschalten`, `Ein`, `Aus`; for blinds `Ein` is
   up and `Aus` is down) and copy the URL
2. Create a new shortcut with the action 'Get Contents of URL' (Inhalte von URL abrufen) and paste the URL
3. Expand the action and set the method to `POST`
4. Add a header - the German app calls it 'Neue Überschrift', not 'Neues Feld': key `Authorization`, as value paste the
   token (it starts with `Bearer `). The request body stays empty
5. Optional: add 'Show Notification' (Mitteilung anzeigen) with the contents of the URL, e.g. `Floor: ein`
6. Test it with the play button, allow the access to the address at the first time
7. Choose name, symbol and color and add it to the home screen (Zum Home-Bildschirm)

For the next sensor duplicate the shortcut (long press) and replace URL, name and symbol, the token is kept.

##### Android

With the app 'HTTP Shortcuts' (https://http-shortcuts.rmy.ch), the names of the german app in brackets:

1. In the info dialog of the widget, tab `Kurzbefehl`, select the action and copy the URL
2. In the app create a 'Regular HTTP Shortcut' (Normaler HTTP Shortcut) with a name and an icon
3. 'Basic Request Settings' (Allgemeine Einstellungen): method `POST` and the URL
4. 'Request Headers' (Request-Header): add the header `Authorization`, as value paste the token (it starts with `Bearer `).
   The request body stays empty
5. 'Response Handling' (Response-Einstellungen): show the response as toast, e.g. `Floor: ein`
6. Test it, then long press on the shortcut in the list of the app, 'Place on Home Screen' (Auf Homescreen platzieren)

#### One shortcut for all

Every user has an own list. Entries are added by the button `In meine Liste` of the tab `Kurzbefehl` (the selected action
belongs to the entry, a blind can be added twice as up and down). On the page of the user (menu `User`) they are
renamed, sorted and removed. The title starts with an emoji as symbol, it can be changed there too.

Changes of the list need no change of the shortcut, it's created only once. For iPhone and Android, each with its own
steps.

##### iPhone

With the app 'Shortcuts' (Kurzbefehle), the German names in brackets:

1. 'Get Contents of URL' (Inhalte von URL abrufen): URL of the page of the user (`URL kopieren` at the list), method `GET`,
   header (Neue Überschrift) `Authorization` with the token, it's on this page too
2. 'Split Text' (splits a text by a separator, not the 'Teilen' to send something): the contents of the URL by new lines
3. 'Choose from List' (Aus Liste auswählen, not 'Liste' - this one shows the entries `Eins` and `Zwei`): the split text
4. 'Get Contents of URL' again: the same URL and header, method `POST`, request body `JSON` with a new field (Neues Feld) of
   the type text, key `entry`, as value select the variable 'Chosen Item' (Ausgewähltes Objekt)
5. 'Show Notification' (Mitteilung anzeigen) with the contents of the URL of step 4

To give it to another user remove the token from the steps 1 and 4, with the own token everyone gets the own list.

The requests behind it: `GET /api/shortcuts` returns the titles (one per line), `POST /api/shortcuts` with the JSON body
`{ "entry" : "<title>" }` switches the entry.

##### Android

In the app 'HTTP Shortcuts' (https://http-shortcuts.rmy.ch) create a 'Scripting Shortcut' (Scripting-Shortcut, below the
advanced types) with this code. Replace the URL by the one of the page of the user (`URL kopieren` at the list) and
`Bearer <token>` by the copied token:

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

It shows the list, switches the selected entry and shows the answer.

#### Messages

| Message | Reason |
|---|---|
| `Token unbekannt` | header `Authorization` missing, token incomplete or reset |
| `Nur mit der Methode POST möglich` | the method is still `GET` |
| `Keine Berechtigung` | the user may not switch this sensor |
| `Die Liste ist leer` | no entry added to the list of this user |
| `Eintrag fehlt (Feld 'entry')` | key of the JSON field isn't `entry` or the value is empty |
| `'...' ist nicht in der Liste` | wrong variable as value, or the entry was renamed meanwhile |

#### Notes

- The token is the one of the login, it belongs to the user with all of his rights. Remove it before you share a
  shortcut. If a phone gets lost reset the token (setup page of the users, `Reset Token`), all devices of this user
  have to log in again and need the new token in their shortcuts.
- With https the phone has to trust the certificate, a self signed one has to be installed on the phone.
- Test with curl: `curl -X POST -H 'Authorization: Bearer <token>' 'http://your-ip:61109/api/switch?sensor=SCN:0x01&action=on'`

## First steps with the WEB interface

### Layout of a dashboard

The option `Layout` of the dashboard (setup mode, pencil of the dashboard):

- `Fließend`: row by row, a higher widget makes its whole row higher
- `Raster`: a higher widget spans rows, the widgets beside fill them
- `Frei`: every widget has its own position. `Widgets pro Zeile` sets how many widgets of width 1 fit side by side,
  the arrangement is the same on all displays. The area used by the widgets is centered (not in the setup mode), in a
  narrower window first the blank space at the left and right gets smaller, then the widgets. On changing to `Frei`
  the actual arrangement is taken over.

The setup mode shows the raster (a cell is a quarter widget), in all layouts the size of a widget is changed by
dragging its corner at the bottom right.

Arrange the widgets of `Frei` in the setup mode, in steps of a quarter widget:

- move: drag the widget (touch: its title), a widget of the same size changes the place, others move down
- other dashboard: drag the widget on its button
- `Esc` cancels, the button with the arrow closes the gaps (all widgets move up)

On small displays (phone) the widgets are arranged automatically in the same order and can't be moved. Spacers
`Zeilenumbruch` / `Zentrieren` without title aren't shown, they are only needed by the other layouts.

### To enable some sensors

1. Log in to the web interface
2. Go to Setup -> IO Setup
3. Enable the desired sensors (for example, script sensors)

Script sensors are the scripts in `/etc/homectld/scripts.d` (templates `example_sensor.sh` and
`example_switch.sh`), one sensor per script. `dvb-signal.sh` is a switch for aligning a satellite
dish: a click starts a monitor which reads `dvb-fe-tool --femon` (package `dvb-tools`) and shows
lock, signal level and C/N about once per second as the text of the widget (type SymbolText), a
second click or 30 minutes stop it. The adapter number is the argument of the sensor (IO setup,
default 0); a lock and the C/N need a tuned frontend, e.g. a running stream of minisatip.

A script can offer a selection for the widget type Choice: it reports `"kind":"text"`, the actual value as `text`
and the comma separated `choices`. On a selection it is called with the command `switch` and the selected value
as 5th argument (only values of `choices` are accepted).

Some sensor categories are only available once the corresponding interface service has been activated and is running.
You can implement this interface service yourself using C/C++, Python, a shell script, and many other languages.
The interface between these services and homectld is MQTT, it's not yet fully documented here; for now, you can only refer to the examples and the code.

Services are already provided for some common components/devices:
- Theford refrigerators
- Mopeka gas level sensor
- One-Wire sensors
- Votronic MPP charge controller and VCC charging converter (booster)
- Victron (at least the interface to the inverter is already working with it)
- RTL433 wireless sensors
- BMS (the widely used version, which is also used by Liontron)

### Points to check
- reboot the device to check if homectld is starting automatically during startup

[← Back to the overview](../README.md)
