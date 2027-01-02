/*
 * ---------------------------------------
 * Home Control Daemon /  Revision History
 * ---------------------------------------
 *
 */

#define _VERSION     "0.1.123"
#define VERSION_DATE "01.01.2027"

#ifdef GIT_REV
#  define VERSION _VERSION "-GIT" GIT_REV
#else
#  define VERSION _VERSION
#endif

/*
 * ----------------------------------------

2027-01-01: version 0.1.123
    - change: WEBIF: faster reconnect when the page returns to the foreground (iOS)
    - added:  HTTP interface to switch sensors by smartphone shortcuts (iOS, Android), list per user
    - added:  info dialog: tab 'Kurzbefehl'
    - added:  help in german (first pages), config item 'Sprache der Hilfe'
    - bugfix: info dialog not centered, help dialog hard to read

2026-12-28: version 0.1.122
    - bugfix: dashboard: gauges showed outdated values after the tab was in the background

2026-12-27: version 0.1.121
    - change: LMC: playlist shows the played tracks too
    - change: LMC: repeat button distinguishes whole playlist and single track
    - added:  LMC: info line above the playlist
    - added:  LMC: small screens: control bar stays at the top while scrolling

2026-12-25: version 0.1.120
    - added:  votromqtt: Votronic VCC charging converter (booster)
    - added:  votromqtt: template unit votromqtt@.service for additional devices
    - bugfix: votromqtt: wrong charging phase of the MPP charge controller

2026-12-24: version 0.1.119
    - bugfix: script sensors: result got invalid while the watched sensors did not change

2026-12-23: version 0.1.118
    - change: schema pages: picture centered in the free space
    - added:  URL parameter 'tab': start tab of the heating page (p4menu)
    - bugfix: chart page: tooltip showed values of different times

2026-12-23: version 0.1.117
    - added:  dashboard setup: raster and widget size by mouse also for the layouts 'Fließend' and 'Raster'

2026-12-23: version 0.1.116
    - change: dashboard layout 'Frei': widgets centered in the window, smaller only if the space is needed

2026-12-23: version 0.1.115
    - added:  kiosk mode 4: without menu and dashboard bar
    - change: VDR page: bar with the background of the page heads
    - added:  dashboard layout 'Frei': free position and size of the widgets by drag and drop
    - added:  widget width and height in steps of 1/4, up to 8
    - added:  script sensors: selection by the widget 'Choice' (command 'switch')
    - bugfix: script sensors: changed choices were not stored
    - bugfix: chart page: 'Refresh' always reloaded the same time range

2026-12-21: version 0.1.114
    - added:  p4mqttd: MQTT login (-U user, -W password file)
    - change: MQTT converters in the table mqttconverters (mqtt.d is imported once), topics with + and #
    - bugfix: MQTT converters: topic and message could inject shell commands

2026-12-20: version 0.1.113
    - bugfix: setup: placeholders in descriptions shown as &lt;...&gt;
    - bugfix: home automation interface: empty messages with a single topic
    - added:  documentation of the message formats of the home automation interface

2026-12-19: version 0.1.112
    - added:  documentation of the MQTT interface for own sensors (doc/own-sensors.md)

2026-12-19: version 0.1.111
    - bugfix: sensors with types of older versions (e.g. with blanks) could not be deleted

2026-12-16: version 0.1.110
    - added:  LMC: play or append a whole genre, artist, album or year
    - added:  LMC: mark tracks as LMS favorites
    - added:  LMC: layout for phones in landscape
    - added:  setup page 'dnsmasq': devices of the DHCP server, online check, fixed addresses, aliases, block
    - added:  presence sensors (PRES) of the devices known by dnsmasq, HTML widget template 'Anwesenheit'
    - change: LMC: shuffle disabled while the random mix is running
    - bugfix: LMC: browsing a year showed all tracks
    - change: sensor types checked on adding (1-8 letters/digits)
    - bugfix: IO setup: category of a deleted type remained until reload
    - added:  dashboard view rights to dashboard setup

2026-12-14: version 0.1.109
    - added:  LMC: remove single tracks from the playlist, clear the playlist, save it as LMS playlist
    - added:  LMC: source of the tracks (local, Spotify, stream) shown in the playlist

2026-12-14: version 0.1.108
    - change: MQTT: homectld2mqtt/changes only on a change of value, state or text (was every update)

2026-12-13: version 0.1.107
    - added:  GPS: trips bracket tours and standalone events by time, costs and consumption of the whole trip (new table 'gpstrips')
    - added:  GPS: event 'camping' (camp site costs), night stop and camping costs shown separately
    - added:  gpsmqtt: u-blox M10 receiver settings via UBX CFG-VALSET (e.g. Radiolink SE100), udev rule for the SE100 adapter
    - change: gpsmqtt, weewxmqtt: paho-mqtt 2.x callback API (no deprecation warning), paho 1.x still supported
    - change: gpsmqtt: status mode (-s) exits after 10 s without valid NMEA (wrong baud rate or wiring)
    - bugfix: gpsmqtt.service: depends on systemd-udevd.service (alias udev.service missing on newer Ubuntu)

2026-12-13: version 0.1.106
    - change: HASP panel firmware: default timezone Europe/Berlin (was UTC)

2026-12-08: version 0.1.105
    - bugfix: chart: ranges below one day not up to now, end on range change kept at now
    - bugfix: login: 'Login fehlgeschlagen' on reload of the login page without login

2026-12-07: version 0.1.104
    - bugfix: MQTT: messages > 64 KB sent with a wrong length, broker dropped the connection ('malformed packet', e.g. p4mqttd 'parlist')
    - change: MQTT: socket errors of send / recv logged by stderr (were lost in the journal)

2026-12-07: version 0.1.103
    - bugfix: web: 304 response without stream end, images not loaded via HTTP/3 (iOS home screen app)
    - change: MQTT: error of the connection with the reason and the size of the last message (homectld, p4mqttd)
    - added: installation doc: build on a Raspberry Pi with little memory (enlarge the swap)
    - change: VDR: remote control of osd2web (fb.html) via the proxy instead of an own one
    - bugfix: light rules: toggle of a scene with condition 'state' only switched on
    - bugfix: chart: lane titles cut off when the first y-axis is on the right
    - change: chart: axis dialog with OK (apply and close), apply keeps it open
    - change: samsungtv: faster detection of power on / off, power on from standby by KEY_POWER at once
    - change: dashboard setup: order of the buttons like in the widget setup (Abbrechen, Ok)

2026-12-06: version 0.1.102
    - bugfix: libwebsockets build from source with -DLWS_WITH_HTTP3=OFF (GnuTLS build failed on bookworm)

2026-12-04: version 0.1.101
    - change: database: table and column names quoted in the SQL statements (MySQL reserved words like groups, function)

2026-12-03: version 0.1.100
    - added: chart page: regexp filter of the sensor selection (title, type:address)
    - added: homectld-backup.sh: target directory, option -d for a directory per day, -h/--help
    - change: S 3200: date and time of the heating (P4UD:0x03) in two lines
    - added: chart page: text sensors (e.g. state of the heating) as status lane with a segment per state
    - added: chart page: settings of the y axes (side, visibility, min / max)
    - change: chart page: buttons 'Achsen' and 'Refresh' in the row below the chart
    - bugfix: chart page: 'Refresh' was checked again after switching it off
    - added: chart dialog and chart widget: text sensors as segments per state, dialog with the duration per state
    - change: chart widget: text and on/off sensors as flat lane, value 'An' / 'Aus' instead of 1.00
    - bugfix: dashboard: chart, symbol-value and gauge widget without value stopped the build of the dashboard
    - change: charts: selects with the complete primary key (bar chart of a year 0.9 s -> 0.2 s)

2026-12-02: version 0.1.99
    - added: HTML widgets: data-confirm (action only by a second click within 2 s), vibration at actions
    - change: Samsung TV remote: switching off only by a double click and vibration at actions (by babelbernd)
    - change: widget setup: bar width >= 1, scale step of Meter/MeterLevel not negative (0 = automatic) (by babelbernd)
    - bugfix: Meter/MeterLevel: max. 50 ticks, endless loop at very small scale range fixed (by babelbernd)
    - added: build warning if libwebsockets is built without extensions (no permessage-deflate)
    - added: LMC: source of the current track (library, Spotify, radio, ...)
    - added: LMC: menu 'Apps' (SpotOn/Spotify) with browsing, search, open/play/append of lists and tracks
    - added: LMC: menu step back
    - added: Zigbee page: switch for each channel (light) of a device
    - added: light rules: optional date range (e.g. 15.11. - 06.01.)
    - change: cleaned unused img/icon images, widget defaults now using MDI symbols instead

2026-12-02: version 0.1.98
    - change: backup.sh: tables by 'show tables', dump errors detected, config.tgz only if files exist

2026-12-02: version 0.1.97
    - added: p4d-migrate.sh: option --until, samples only up to this day
    - change: p4mqttd README: script sensors (SC) not taken over

2026-12-01: version 0.1.96
    - added: samsungtv: apps (-A) by SAMSUNGTV_APPS in /etc/default/samsungtv2mqtt, empty arguments ignored

2026-11-30: version 0.1.95
    - added: samsungtv.py: option --apps lists the installed apps with their app id
    - change: README samsungtv / denon: sensor topic, broker and activation of the sensors

2026-11-29: version 0.1.94
    - change: Samsung TV: apps Spotify and Rakuten TV, buttons in the remote widget

2026-11-29: version 0.1.93
    - change: IO setup: filter 'inaktive'
    - change: IO setup: scroll position kept after deleting a sensor
    - change: IO setup: deleting a sensor optionally with its data (samples, peaks, alerts, schema)
    - change: IO setup: filter expression also matches the sensor type / id
    - change: p4d-migrate.sh: script sensors (SC) not taken over

2026-11-29: version 0.1.92
    - change: p4mqttd: unused pumps of the hydraulic modules detected
    - change: IO setup: filter 'belegte' as default

2026-11-29: version 0.1.91
    - added: p4mqttd: detection of not connected / configured sensors, state 'U' in the IO setup

2026-11-28: version 0.1.90
    - change: widget defaults: symbols of the blinds (FHB, HMB) and the rain alarm (FHS)
    - change: switches of deCONZ / free@home with unit 'btn', default widget symbol

2026-11-28: version 0.1.89
    - change: setup: password fields masked (MQTT, free@home)

2026-11-28: version 0.1.88
    - bugfix: IO setup: sections of free@home empty ('@' in the title)
    - bugfix: IO setup: section of a new sensor type missing until reload

2026-11-28: version 0.1.87
    - added: free@home (Busch-Jaeger) via the Local API of the SysAP 2.0, make switch FREEATHOME

2026-11-28: version 0.1.86
    - bugfix: S 3200: date / time of the heating (P4UD:0x03) in English, now formatted by homectld

2026-11-28: version 0.1.85
    - added: dashboard setup dialog: symbol of the dashboard in the title
    - added: dashboard setup dialog: radius of the widgets per dashboard

2026-11-28: version 0.1.84
    - added: HASP panel: back to page 1 after a configurable time without use
    - added: HASP panel: alive state (online / offline) and display state on the setup page
    - added: HASP panel: sensor HASP:0x01 to wake / switch off the display (dashboard, scenes)
    - added: scenes: step 'goto' (Springe zu)
    - added: HTML widgets: field 'active', parameter '-' in the widget setup = empty
    - change: HTML widget 'Heizung S 3200': heating circuits only with active sensors
    - bugfix: chart page / list page: scroll position jumped on page change and redraw

2026-11-27: version 0.1.83
    - change: HASP panel: make switch HASP, file upload (scripts, MDI subset), crash fixes, font size, color condition, swipe, card color
    - added: setup page: config 'hiddenCategories' to hide unused categories
    - added: setup page: user defined config items can be deleted
    - bugfix: setup page: multi select values containing blanks

2026-11-26: version 0.1.82
    - added: script lms-folder.sh to enable / disable a music folder in LMS
    - change: script setup dialog: help shown as table, JSON editor for the arguments
    - bugfix: chart page: 'Invalid date' in the tooltip
    - change: chart page: grid lines in the color of the left scale, active bookmark highlighted
    - bugfix: chart page: selected sensors lost after a page change
    - bugfix: dashboard: date of the time widget in English on some browsers
    - change: light themes: widget font, gauge scale and chart widget scale in a darker gray
    - added: dashboard: color of the meter widget selectable
    - change: images of the heating state follow the color scheme, config 'iconSet' removed

2026-11-25: version 0.1.81
    - bugfix: Zigbee page: reachable state of a device updated without reload
    - change: dashboard: turning ring instead of a gray background while a scene / script is running
    - bugfix: dashboard: image of a symbol widget not vertically centered

2026-11-24: version 0.1.80
    - bugfix: p4d-migrate.sh: failed if the databases have different collations
    - change: p4d-migrate.sh: stops on any SQL error, also in the dry run

2026-11-23: version 0.1.79
    - bugfix: deCONZ lights could no longer be switched after a reconnect to the database

2026-11-23: version 0.1.78
    - change: p4mqttd: commands answered at once while busy or without connection ('notready' with reason)
    - change: p4mqttd: status with 'reason', line held by another process detected
    - change: p4mqttd: lost line detected faster
    - change: p4mqttd: read menu or values separately (initmenu / initvalues / initall), lists kept on failure
    - bugfix: p4mqttd: addresses delivered several times by the control polled several times
    - change: p4mqttd: short name as title if the control has no description (like p4d)
    - change: S3200: reason shown if p4mqttd is not reachable
    - added:  config item type ctButton, S3200 read buttons moved from the service menu to the setup

2026-11-22: version 0.1.77
    - change: failed login (wrong password / unknown user) always logged

2026-11-22: version 0.1.76
    - bugfix: web: failed login showed no message

2026-11-21: version 0.1.75
    - bugfix: web: login page disappeared again after a reload without login

2026-11-21: version 0.1.74
    - change: installation doc: aptitude removed, libwebsockets note (package or self built)

2026-11-21: version 0.1.73
    - bugfix: make install-dependencies hung (endless recursion)
    - bugfix: make install-dependencies: apt version check failed with non-English locale
    - change: installation doc: package list fixed for Ubuntu 26.04

2026-11-21: version 0.1.72
    - added:  help dialog for the configuration settings
    - added:  documentation of all configuration settings
    - change: 'Mail Benachrichtigung' switches all mails
    - bugfix: config 'webSSL' was not read

2026-11-17: version 0.1.71
    - added: clang-tity code checker
    - change: fixed minor check findings (improvements)

2026-11-17: version 0.1.70
    - bugfix: widget order of dashboards was lost on store

2026-11-16: version 0.1.69
    - added:  VDR remote: EPG list (what's on now / schedule of a channel) with channel switch, needs osd2web >= 0.3.4

2026-11-16: version 0.1.68
    - change: redesigned chart dialog of the dashboard
    - added:  logical values as status bands in charts

2026-11-15: version 0.1.67
    - change: code improvements, fixed cppcheck findings
    - added:  dynamische Pelletbefüllung (Based on a script by David92)

2026-11-14: version 0.1.66
    - change: minor dashboards swipe fix
    - change: added permessage-deflate hint to install documentation

2026-11-14: version 0.1.65
    - change: Smoother swiping of the dashboards on touch devices

2026-11-14: version 0.1.64
    - change: code cleanup

2026-11-14: version 0.1.63
    - change: fixed minor compiler warnings
    - change: improved make config

2026-11-14: version 0.1.62
    - change: Code review and optimization in accordance with the C++23 standard

2026-11-14: version 0.1.61
    - change: Improved schema edit

2026-11-14: version 0.1.60
    - change: Moved HTML template for mixer to 'heizkreis'

2026-11-14: version 0.1.59
    - added:  HTML template for mixer

2026-11-14: version 0.1.58
    - change: Improved stylesheets blue, yellow and light
    - change: Improved handling of schema 'wires'

2026-11-14: version 0.1.57
    - change: Improved weather widget

2026-11-14: version 0.1.56
    - change: dashboard: blinds (HMB) as Symbol / Symbol-Value / Symbol-Text: always the shutter symbol
             (window-shutter), the shutter is drawn down to the position (the closed symbol over the open one, cut
             off at the position, moves animated), pulses while moving; the color is mixed between 'Farbe' (0 % = zu)
             and 'Farbe An' (100 % = auf), 'on' already at a position > 0 % (was 100 %); list page: shutter symbol
             open / closed in the mixed color
    - added: dashboard: blinds (HMB) with active shading show a small sun (title: state of the shading); the daemon
             sends 'shadeActive' with the sensor data
    - change: widget dialog of a blind (HMB, not on HASP): no choice of the symbol (Icon, Icon an, images,
             'Aktivität anzeigen' hidden), both colors always shown as 'Farbe zu, auf, condition'

2026-11-13: version 0.1.55
    - bugfix: format / narrowing warnings on 32 bit systems with 64 bit time_t (time_t printed by %lld with cast)

2026-11-13: version 0.1.54
    - change: build: the MQTT services w1mqtt, bmsmqtt, votromqtt, victronmqtt and i2cmqtt moved to sub directories
             (own Makefile, common rules in Make.module, service and default file in the directory), built / installed
             only if enabled in Make.user (W1MQTT, BMSMQTT, VOTROMQTT, VICTRONMQTT, I2CMQTT = 1, default off,
             also in 'make config'); lib/victron and lib/i2c moved to victronmqtt/ and i2cmqtt/
    - change: build: lib/ is built as static lib lib/libhorchi.a (lib/Makefile), homectld, the services and hmmqtt
             link against it; the services link with --as-needed (only the used shared libs are recorded)
    - change: build: gpio.c / gpio.h / gpio-test.c moved to lib/, the gpio test is built by 'make -C lib gpiotst'
    - change: build: header dependencies of hmmqtt (homematic) by the compiler (-MMD), changes of lib/ headers rebuild it
    - change: build: 'make build-deb' includes w1mqtt (W1MQTT=1)
    - bugfix: i2cmqtt.service: binary path was fixed to /usr/local/bin, <BINDEST> now
    - change: Make.user.template: description of the P4 switch (p4mqttd)
    - change: state and error mail of the S 3200: new HTML layout like the HTML widget 'Heizung S 3200'
    - bugfix: scripts/mail.sh: a subject with non ASCII characters (umlauts, emoji) is encoded (RFC 2047), the
             mail clients showed the raw UTF-8 ('STÃRUNG')
    - added: setup page 'Commands': 'Test Status Mail' and 'Test Störungs Mail' of the S 3200 (only if p4Enabled,
             independent of p4Mail, subject 'TEST ...'; the error mail with the last 5 errors, not counted as mailed)
    - bugfix: setup page 'User': 'Reset Passwort' reset the password also on 'Abbrechen' (to the hash of an empty
             value) and logged the new password to the browser console
    - bugfix: lib/db.h: build error on 32 bit systems with 64 bit time_t (armhf since Debian trixie, time_t is
             'long long' there): setValue(cDbFieldDef*, long long) added to cDbRow / cDbTable; cDbValue::setValue(long
             long) handles date time fields now (a time stamp set by the field name was dropped there with 'Setting
             invalid field format'), int / long delegate to it
    - change: WEBIF style: the setup pages in a new card style (own style sheet per page), setup and main menu as
             tabs with icons, main menu with live states (S 3200, setup, connection, messages)
    - bugfix: setup page 'Alerts': 'Speichern' reset the sensor type of the P4 alerts to 'VA' (the alert was never
             checked), the sensor is selected from the existing ones now
    - bugfix: setup page 'Syslog': the lines were inserted as HTML; 'Wifi': the SSIDs were inserted as HTML
    - bugfix: system services: 'Kill' sent 'Stop' (and KillUnit was called with a wrong signature), template units
             logged errors on each load and aren't listed any more (like 'static' and 'alias' units)
    - bugfix: setup menu jumped back to the start after a selection

2026-11-11: version 0.1.53
    - bugfix: p4mqttd: the in/outputs (P4DO / P4DI, e.g. the pumps of the heating circuits) were always 'off' in the
             homectld, the state was sent as integer and getBoolFromJson() takes it as false; sent as boolean now
    - change: p4mqttd: the mode of an in/output (sensor text) is sent as 'Auto' / 'Manual' instead of 'A' / 'M'
    - change: state mail of the S 3200: in/outputs with the state and the mode, e.g. 'on (Auto)', instead of the mode only
    - added: dashboard: blinds (HMB) - a long press on the symbol opens a slider for the position [%] (0 = zu,
             100 = auf), like the brightness of the dimmable lights
    - change: dashboard: widgets 'Symbol-Value' / 'Symbol-Text' handle the press like 'Symbol': a long press opens the
             color / brightness / position dialog, toggled on release, no toggle when scrolling over the symbol
    - bugfix: dashboard: the color / brightness dialog was sometimes shifted to the right at the first opening,
             centered horizontally by the CSS now
    - added: HTML widget templates 'Gasflasche', 'Wassertank' and 'Abwassertank'
    - bugfix: setup dialog of an HTML widget: the sensor of a parameter couldn't be selected on iOS (the datalist
             offers no list there), a button beside the input opens a select of the active sensors now
    - added: delivered HTML widget templates (etc/configs/htmlWidgetTemplates.json, replaces the snippet files of
             denon / samsungtv), imported at the start and read only (column htmlwidgets.READONLY), only to duplicate;
             the sensors are set per widget on the dashboard; defaults of a template which change are taken over
             into its widgets; dashboardwidgets.WIDGETOPTS enlarged to 4000
    - added: make switch DEVEL_INSTANCE (Make.user, default off) - option for the developers, e.g. the delivered
             HTML widget templates are editable in the WEBIF ('Export Auslieferung')
    - added: hmmqtt: running times of the blinds - MQTT 'runtime' reads / writes the reference running times down / up
             of the actor (channel 1, list 1, no new pairing needed), result as 'event/runtime' and in the device
             list (stored in the device file)
    - added: hmmqtt: characteristic of a blind ('half': level of the actor at half the height of the window) - the %
             of a blind is the share of its running time, not of the window height (50 % was almost closed); the
             levels of MQTT are the visible ones now (0 / 50 / 100 -> 0 / half / 100, linear between), the level of
             the actor is sent as 'actorLevel'
    - added: setup page 'HomeMatic': column with the running times, 'Lesen' and the panel 'Laufzeiten' per blind
             (running times down / up and half height, written once to the actor; 'Ab messen' / 'Auf messen' as a
             stop watch while the blind drives as usual), see doc/homematic.md
    - change: README viewer of the WEBIF: all markdown files of the repository and the files they link (e.g.
             p4mqttd/README.md with the disclaimer) are opened in the viewer instead of at GitHub (htdocs/repo/,
             symlinks created by htdocs/genrepo.sh on every make); other files are shown as text
    - change: TASMOTA.md moved to tasmota/TASMOTA.md
    - change: schema (main menu and S 3200), edit mode: a menu line below the menu ('Sensor hinzufügen', 'Template
             hinzufügen', 'Leitung hinzufügen', 'Speichern', 'Beenden') replaces the context menu, leaving with
             unsaved changes asks to store or discard them
    - change: schema: sensors are added explicitly - 'Sensor hinzufügen' offers the active sensors which are not yet
             in the schema (with search), the selected one is placed by the mouse; no more rows are created
             automatically for all active sensors, elements without a position are not shown and removed from
             schemaconf by the next 'Speichern'; sensors can be deleted from the schema like the other elements
    - change: schema: 'User Constant' is named 'Template' and is placed by the mouse like a sensor
    - added: schema: lines (CN / P4CN) completely new - a polyline with any number of points (one line around
             corners) drawn as SVG with an animated flow, direction selectable, optional JavaScript condition of the
             flow (false / 0 stops, a negative value reverses it); created by clicks (double click / Enter ends),
             in the edit mode moved by the mouse, handles to move / add / remove the points, a click opens the dialog
             (color, flow color, width, speed, layer)
    - change: schema: dialog of an element in the style of the other settings dialogs, the JavaScript with CodeMirror,
             preview button (taken back without 'Ok'), color and width of the border, sensor name in the title;
             mouse hint '<title> - <name of the sensor> (<id>)'
    - bugfix: schema: 'Bezeichnung' had no effect (the title is part of the valuefacts, not of the sensor data);
             the checkboxes 'Bezeichnung' / 'Einheit' were shown checked even if off; changes of the dialog became
             visible only with the next value of the sensor; elements can be dropped above other elements and lines
    - bugfix: storeSchema: an element created and deleted before the first store was stored
    - change: schema: fitted into the page keeping the aspect ratio (also on resize of the window), scaled by a CSS
             transform - the positions of the elements and lines stay pixel of the picture, the mouse positions of
             the edit mode are converted
    - added: schema: zoom by pinch on the phone (one finger scrolls), double tap zooms in / back to the fitted size,
             Ctrl + wheel on the PC

2026-11-11: version 0.1.52
    - added: Fröling S 3200 via the new service p4mqttd (directory p4mqttd/, built on its own, serial line + MQTT, no
             database; works beside the stand alone p4d, see doc/p4.md): sensors P4VA / P4DI / P4DO / P4AO / P4UD with
             widget defaults and state images, only the active sensors are polled, time synchronization, mails on
             errors and state changes (p4Mail); page 'S3200' (p4PageTitle) with the tabs service menu (changing of
             parameters and time ranges, rights), errors, pellets and an own schema (p4Schema); duration of the states
             (P4SD); p4mqttd/scripts/p4d-migrate.sh takes over the data of the p4d
    - added: MQTT last will (Mqtt::setWill); images of the p4d in htdocs/img/p4/
    - change: symbol widgets with an image show it as big as an MDI symbol (60 % of the widget)
    - bugfix: widget 'Special Symbol' with an MDI symbol in 'symbol' (error in updateWidget)
    - bugfix: WebSocket service thread at 100 % CPU for ever: an entry of the client list without a connection (created by
             a late callback of a closed connection) kept the writable callback armed; such entries are ignored now
             (and not created any more), the members of the client struct are initialized
    - added: add widgets dialog: filter not case sensitive

2026-11-11: version 0.1.51
    - added: scenes (scenes.c), sensor type 'SCN' - a list of steps performed one after the other, e.g. a multi media
             automation (receiver on, TV on, wait for the TV, select inputs / app, ..); a virtual actor: a symbol
             widget starts the scene by a click, a click on a running scene aborts it ('working' like the scripts,
             the widget is grayed; the text shows the progress 'Schritt 3/7: warte auf <sensor>' and at the end
             'fertig' / 'abgebrochen' / 'Timeout bei Schritt n' / the error); the steps are stored in the SETTINGS
             of the sensor: { "steps": [ { "do": "set|wait|waitfor|stop|scene", ... } ] }
             set      sensor <type>:<address> ('key') and 'value': missing / "toggle" toggles, true / false (or
                      "on" / "off") the state, number a level (brightness, volume), text a choice (input, app);
                      'action': "color" / "ct" for color lights; 'continue': true - a failing step doesn't abort
             wait     pause of 'sec' seconds
             waitfor  waits until the condition (key, op, value) is true, 'timeout' seconds (default 30), then the
                      scene is aborted (or goes on with 'continue': true)
             stop     ends the scene
             scene    starts (or aborts, 'mode': "stop") the scene 'id'; a running scene is not started again
             shell    runs the command 'cmd' (e.g. "/usr/sbin/etherwake -i eno1 00:1e:06:43:48:8e") in the background,
                      the scene goes on at once, the output is logged; not by a shell (posix_spawn, the line is split
                      into arguments, no pipes / expansion), the program (absolute path) must be in the whitelist
                      /etc/homectld/scene-commands-whitelist.conf (JSON list, not changeable by the WEBIF)
             every step: optional 'if' { key, op ( == != < > <= >= ), value } - skipped if not true, and 'title'
             the steps run in meanwhile() without blocking, scenes run in parallel (one instance per scene), they are
             not continued after a restart of homectld
    - added: WEBIF: setup dialog of the scenes (sensor setup, page 'Szenen' with '+', gear): list of the steps with
             sensor / value / condition selection (choice list for sensors with choices), move / delete, JSON view,
             'Speichern' and 'Speichern und Testen' (stores and starts / aborts the scene, the dialog stays open)
             while the scene runs the dialog marks the running step (blue), a failed step with the message (red:
             error, timeout) and steps which failed but went on (orange); the daemon sends { step, result, warnings }
             with the sensor ('scene')

2026-11-10: version 0.1.50
    - added: samsungtv/samsungtv.py: Samsung Tizen TV (2016+, tested with QLED GQ65Q8F) via MQTT, type 'SAMTV',
             service 'samsungtv' (Make.user: SAMSUNGTV = 1, settings /etc/default/samsungtv2mqtt); python module
             samsungtvws (like the Home Assistant integration) and paho-mqtt in a venv (/usr/local/lib/homectld-samsungtv,
             'make install' installs python3-venv if missing); power (on by Wake-on-LAN, off by KEY_POWER only if the
             REST PowerState is 'on'), volume / mute (UPnP RenderingControl), app (started by REST, shows the visible
             app, list by -A) and one push button sensor per key (address 10.., list by -K); free keys / apps by MQTT
             ({"key": "KEY_HOME"} / {"app": "Netflix"}); the sensors except power are reported only while the TV is
             on (invalid 2 minutes after power off); 'off' only after two failed requests in series (the TV doesn't
             answer sometimes); pairing once by 'samsungtv.py -H <ip> --pair', the token in /etc/homectld/samsungtv.token;
             the source (KEY_HDMI1..4) is disabled, ignored by the Q8F (see script);
             the TV closes a websocket after about 20 seconds without an answer to its pings (samsungtvws answers only
             while reading), so a reader thread keeps the connection (opened in advance while the TV is on) - otherwise
             the first key after a pause was delayed by the reconnect or got lost
    - added: init message of MQTT sensors: optional "restore": false - homectld doesn't restore the last state of
             the 'status' sensors (the TV must not be switched on by a restart of homectld)
    - added: samsungtv/htmlwidget-samsungtv-fb.json: HTML widget snippet 'Samsung TV Fernbedienung' (looks like the small
             Samsung remote: power, d-pad, back / home, play / pause, volume and channel rocker, app buttons); it grows
             with the widget keeping the aspect ratio, but never gets smaller than its natural size (170 x 480 px)
    - added: HTML widget: data-set with a text value (not a number) sends it as choice to the sensor (e.g.
             data-set="SAMTV:0x04" data-value="Netflix")
    - added: denon/denon.py: Denon / Marantz AV receiver (AVR-X series, tested with the AVR-X3000) via MQTT, type 'DENON',
             service 'denon' (Make.user: DENON = 1, settings /etc/default/denon2mqtt); the status is polled by HTTP,
             the commands are sent by HTTP (the ASCII commands of the telnet port), python standard library and
             paho-mqtt only; main zone and zone 2: power, volume (display in dB, push buttons louder / quieter by
             -S dB, never above -V), mute, source (names as renamed at the receiver, without the deleted inputs),
             surround mode (main zone); the sensors except power are reported only while the zone is on; free
             commands by MQTT ({"cmd": "MVUP"})
    - added: denon/htmlwidget-denon.json: HTML widget snippet 'Denon AVR' (front of the receiver: display with source,
             surround mode and volume, volume buttons, mute, 8 source buttons, zone 2 with the same); scales with
             the widget like the Samsung remote (natural size 352 x 445 px)
    - fixed: samsungtv, denon: the widget parameters (widgettype, symbols) are sent with the first message of each
             sensor, not only with the first of the service - the sensors which are published first when the TV /
             zone is switched on were added by homectld without them and became the default widget (meter)
    - added: sensor groups 'Samsung TV' (SAMTV) and 'Denon AV Receiver' (DENON), request of the init at start
    - fixed: WEBIF widget 'Balance': 'Skala Min' is used (it was replaced by -'Skala Max' for every value >= 0, also for an
             unset one - now only if unset); zero outside of the range: the fill starts at the edge and the zero mark
             is omitted; the scale shows min / max only if zero is outside (before also min/2, 0, max/2 beyond the bar)
    - added: widget 'Balance' (WEBIF and HASP): 'Skala Crit Min' / 'Skala Crit Max' - red mark in the bar with the value
             labeled at the mark (scale values close to it are omitted); option 'Bar Breite' (height of the bar,
             like the level meter; 7 = dialog default is taken as unset)
    - added: WEBIF: the scroll position of the dashboard page is remembered per dashboard (rebuild after an app
             switch, change of the dashboard, reload of the page; stored in the localStorage)

2026-11-09: version 0.1.49
    - added: WEBIF: export / import of dashboards as JSON file (menu dialog of the dashboard page, full control);
             the export asks which dashboards (all preselected), the file contains title, symbol, group, order,
             options and the widgets with their options ("type": "homectld-dashboards"); the import shows the
             dashboards of the file and how many widgets refer to sensors not present here, existing dashboards
             (same title, without title same symbol) are overwritten or added as copy ('<title> (2)'); HTML widgets
             carry the name of their snippet, at the import the snippet is assigned by this name (the snippets
             themselves are not part of the export, use the snippet export)
    - added: WEBIF: Ctrl+click on a dashboard button opens the setup dialog of this dashboard without the setup mode
             (like the widgets, full control), the active dashboard is not changed
    - added: WEBIF: long touch (touch devices, no Ctrl key) acts like Ctrl+click: widget title (resp. the whole HTML
             widget) -> widget setup / mode toggle, dashboard button -> dashboard setup; not in the setup mode, the
             following click and the context menu / callout of the browser are suppressed
    - added: WEBIF: option 'Value anzeigen' for the radial meter too (hides the value box)
    - fixed: WEBIF: widget setup dialog shows the option 'Value anzeigen' only for the meters (radial / linear), it
             was offered for all widget types (e.g. HTML) without any effect

2026-11-09: version 0.1.48
    - added: WEBIF page 'Zigbee': devices paired with deCONZ but without any light / sensor (no DDF at deCONZ, e.g. a
             Tuya device with a new manufacturer name, or the interview not finished) are shown at the top marked
             'ohne DDF - nicht nutzbar', with the reason (manufacturer / model) and what to do (own DDF in
             /opt/deCONZ/ddf/<vendor>/, or wake / pair again); the running search reports them too (deCONZ 'devices')
    - added: WEBIF page 'Zigbee': the icon of a light not active in homectld switches it by deCONZ directly (state
             of deCONZ)
    - change: time control of the blinds (HMB): the positions [%] at 'Zu' / 'Auf' per range (beside the label of
             the row, e.g. 22:00 to 30 % and 23:30 closed) instead of once for all ranges of the blind; ranges
             stored before take the former position of the blind ("levelIn" / "levelOut" of the actor) until
             stored again, then these are removed
    - change: dialog 'Zeitsteuerung' of a blind: tabs 'Zeiten' and 'Beschattung' (look of the tabs of the info
             dialog) instead of one long page
    - added: enable / disable single ranges of the time control (checkbox per row, lights, groups, blinds and the
             outputs DO / GPIO) and single rules of switches / motion sensors ('Aktiv'), switched off they stay
             configured, shown dimmed and in the info dialog '(ausgeschaltet)'; "enabled": false in the range /
             rule, skipped by the daemon (also at catching up after a start); a running off timer of a switched
             off rule still ends
    - change: WEBIF: time rows: all fields of the same height (the time input was higher), a wrapped line stays
             beside the label 'Zu' / 'Auf' / 'Gültig' instead of below it, the labels of the same width
    - change: README: doc/lights.md (position per range, tab 'Beschattung', switching off ranges / rules)

2026-11-07: version 0.1.47
    - added: light rules, action 'Dimmen': still holding the button at the end of the range it dims back after a
             pause of 1 s, back and forth until the release; the end is taken from the brightness reported by the
             lights (lowest / 100 %), latest after the full transition time; without release at most 60 s
    - change: README: doc/lights.md (action 'Dimmen': back and forth while holding)

2026-11-07: version 0.1.46
    - added: WEBIF setup page 'Zigbee' (admin only, checked by the daemon too, offered if the 'deCONZ HTTP URL' is
             set): the gateway (URL, websocket state, name, version of deCONZ and of the stick firmware, channel,
             PAN ID, API key); 'Suche starten' opens the Zigbee network for new lights and sensors (180 s, countdown,
             'Suche beenden' closes it at once, hints for the pairing modes); the devices of deCONZ grouped by their
             MAC (manufacturer, model, software version, reachable, battery, last seen, filter), per resource the
             kind, the name at deCONZ (editable), the sensor of homectld (DZL / DZS, 'aktiv', own title, 'Speichern'),
             the ID at deCONZ and the current value (switches: the last button event and when); a device found by
             the search is marked as new at the top and its sensors are activated at once; 'Entfernen' deletes all
             resources of the device at deCONZ and their sensors in homectld (the recorded values stay), a light
             optionally leaves the network and resets to factory defaults; 'API-Key holen' / 'Neu registrieren'
             registers homectld at deCONZ (gateway unlocked in Phoscon), stores the key, reads the devices and
             connects the websocket without restart
    - added: deCONZ: new and deleted devices are taken at once by the websocket events 'added' / 'deleted' (also
             paired / deleted in Phoscon - new ones inactive as before, deleted ones keep their sensor in homectld),
             while searching 'lights/new' / 'sensors/new' are checked every 5 s too
    - added: light rules: action 'Dimmen (Taste halten)': holding the button (e.g. 1001) dims the targets, the
             'Stopp bei Taste' (release, e.g. 1003) stops it ('bri_inc' of deCONZ); 'Übergang' is the time over
             the full range (default 4 s); off targets go on with the lowest brightness and get brighter, else
             darker from 50 % on and brighter below, holding again within 5 s dims in the other direction
    - change: deCONZ: the button events of the switches are sent to the WEBIF with the update (was only with the
              next complete update)
    - bugfix: deCONZ: events of unknown devices (e.g. 'Daylight') added entries with address 0 to the maps of the
              lights / sensors; a failed registration (API key) didn't free its result
    - change: GPIO: without a board model (/proc/device-tree/model, e.g. x86 PC) the mapping is not searched and
              'GPIO: Failed to load mapping' is not logged anymore
    - bugfix: WEBIF: the times 'vor ...' of the page 'MQTT Konverter' and of the info dialog ('aktualisiert',
              'geändert') took the time offset between browser and server in a wrong unit
    - change: lib/curl: HTTP DELETE (del())
    - change: README: doc/deconz.md (setup page 'Zigbee', API key by the WEBIF), doc/lights.md (action 'Dimmen')

2026-11-07: version 0.1.45
    - added: time control of lights, groups and blinds (DZL, DZLG, HMB): a limit of a time range missed while
             homectld was stopped (restart, power off) is caught up at the start, up to 2 h back, per actor only
             the last one (e.g. 'Zu' at 22:00 and 'Auf' at 06:30 missed -> only 'Auf'); it waits until deCONZ
             (websocket connected, devices read) and MQTT are ready, at most 2 min; the time up to which the
             limits are done is stored once a minute and at the stop in /var/cache/homectld/actortimes.json;
             logged ('Time control: Catching up the limits since ...', '... caught up the limit of ...');
             the actions of the time control are done in the order of their limits
    - added: WEBIF setup page 'MQTT Konverter' (admin only, checked by the daemon too, the scripts run as root): the
             converter scripts of /etc/homectld/mqtt.d for MQTT messages of foreign devices (e.g. TASMOTA) as script,
             alias (symbolic link to a script, one script for several topics) or skip (empty file, the messages are
             dropped); editor (CodeMirror, shell mode, Ctrl-S stores, template for a new script), new / store /
             duplicate / alias / delete (a script with aliases can't be deleted or replaced); the topics received via
             the subscribed topics ('Zusätzliche sensor Topics') without converter are listed with their last message
             (marked if homectld understands them directly), a click creates a converter; the editor shows by which
             subscription the topic is received or warns if it isn't subscribed (the converter would never be
             called) and the last message of the topic; after storing, the next call of the script is the first one
             again (call count 1, init); button 'Testen': runs the script of the editor (also unsaved) with
             the test message (the last message of the topic, editable, also without one), a stand-in of mosquitto_pub first in the PATH notes the
             messages instead of publishing them, shown formatted (red if no JSON or type / address / value is
             missing) with the output of the script, as a regular call (count 2), at most 5 s
    - change: README: new chapter doc/mqtt-converter.md (how the converters work, message format, setup page,
              test); TASMOTA.md: the examples are in etc/mqtt.d of the source tree (was configs/mqtt.d)

2026-11-07: version 0.1.44
    - change: README: the screenshots are shown on the WEBIF page 'README' too (moved from contrib/ to doc/img/,
              images of the markdown are taken relative to its file), as previews of 400 px width side by side,
              a click opens the full size (also on GitHub), not wider than the page (phone)
    - bugfix: deCONZ: the websocket (events of the buttons, motion sensors, values) was connected to a fixed address
              (192.168.200.101:443), with deCONZ on another host / port no events came; the host is taken from the
              config 'deCONZ HTTP URL', the port from deCONZ (its config 'websocketport', 443 if it can't be
              queried), logged at the start ('DECONZ: Websocket at ...'); after the first registration (new API
              key) the websocket is connected at once (was only after the next start); an 'http://' in front of
              the 'deCONZ HTTP URL' is skipped
    - change: README: doc/deconz.md corrected (the URL is host:port without http, websocket)
    - bugfix: HISTORY.h: compiler warning (comment opener in the text of 0.1.43)

2026-11-07: version 0.1.43
    - change: sensor setup: the buttons of a sensor are icons in one column (info, setup, clone, delete, colored, a
              missing one keeps its place so the icons stay in columns), the button 'Letzte Nachricht' (JSON) is
              replaced by 'Info'; it opens the info dialog of the dashboard (same code, sensorInfoDialog(), tabs
              Daten / Regeln / JSON) for each sensor with data, without a widget the unit of the sensor is taken
    - change: info dialog of the dashboard: the tab 'Regeln' gets at least the width of the dialog (on a phone the
              data tab is wider than 60vw), 'Nächste Aktion' in blue
    - change: README split into chapters: README.md with introduction, features, quick start and an overview
              linking doc/installation.md, webif.md, hardware.md, lights.md, homematic.md, tpms.md, gps.md, hasp.md,
              garmin.md, lua.md, windy.md, standalone-server.md (each with a link back to the overview), new chapter
              doc/deconz.md (setup, API key, lights / groups / sensors, battery, invalid sensors)
    - change: WEBIF page 'README': shows README.md and doc/<name>.md (htdocs/doc -> ../doc), links between them open in
              the viewer, anchors scroll in the page, other files of the project open at GitHub; the help buttons
              (GPS tours, fuel stops, HASP, Garmin) open their chapter
    - bugfix: make install: the README of the WEBIF was a dangling symlink in WEBDEST (htdocs/README.md ->
              ../README.md copied as link), the page 'README' couldn't load it; the files are copied now (cp -L)

2026-11-06: version 0.1.42
    - added: info dialog of the dashboard, tab 'Regeln': the next automatic action with its time ('Nächste Aktion:
             Aus – heute 22:30 (Zeitsteuerung)'), each block of the time control with its next action ('Nächste'),
             the running off timers of the light rules (e.g. after a motion) with their rule and time, while the
             motion sensor still reports motion as 'frühestens'; calculated by the daemon on opening the dialog
             (command 'nextactions'), like the switching itself: actors (DZL, DZLG, HMB) at the limits of their
             ranges, DO / GPIO (auto mode) the next change of their state, date ranges, ranges over midnight and the
             sun times of the day of the action (up to 8 days ahead); without action the reason (Handbetrieb,
             Zeitsteuerung ausgeschaltet, Sensor nicht aktiv)
    - added: color dialog of the deCONZ color lights: mode 'Farbe' | 'Weiß' (radio buttons, only for lights with a
             white mode, opened in the current mode of the light); 'Weiß' switches RGB+CCT lights to their own white
             LEDs (colormode 'ct') with a slider warm <-> cold (shown in K) and one for the brightness, sent on release
             (toggleio action 'ct'); the daemon takes colormode, ct and the ct range from deCONZ, a nonsense range
             (GLEDOPTO GL-S-007Z reports 0 - 65279) is taken as 153 - 454 mired (6500 - 2200 K)
    - bugfix: dashboard: switching a light by a tap on the phone sometimes didn't react or switched twice, the
              emulated mouse events after the touch toggled it a second time; mouse events up to 1 s after a touch
              are ignored, a touch taken by the browser (touchcancel, e.g. scrolling) switches nothing, a second
              toggle of the same light within 600 ms is dropped
    - bugfix: deCONZ: a light toggled again before the event of deCONZ to the toggle before got the same state once
              more (seemed not to react), a light (not a group) takes the new state at once now
    - bugfix: dashboard: the symbol and the color dialog of a color light got dark resp. lost the color after
              switching it (e.g. bright orange -> dark orange), an event of deCONZ without brightness / color
              (only 'on') replaced the data of the light in the WEBIF without them; the update of a light
              contains brightness, hue and saturation always now
    - change: color and brightness dialog of the lights: no text selection / callout on touch

2026-10-31: version 0.1.41
    - added: dashboard widget 'HTML' (widgettype 18, 'HTML:0xNN' like spacer / time, 'Widget hinzufügen' -> HTML):
             shows a snippet of the new table 'htmlwidgets' (name, kind, code, css, parameters), the widget
             references it by its options {"snippet": <id>, "params": {...}}, so one snippet serves several widgets
             with other sensors (e.g. 'Raumklima' for each room); kind 'html' is a template with placeholders
             {{W1:0x01}}, {{W1:0x01|1}} (decimals), {{W1:0x01.unit}} (value, text, unit, title, valid, battery, last,
             peakmax, peakmin), {{DZL:0x03 ? an : aus}} and parameters {{p.<name>}} (a sensor key as parameter
             works like the key), actions by the attributes data-toggle, data-set / data-value and data-chart;
             kind 'iframe' is a URL; the CSS of a snippet applies to its widgets only (nested into '.htmlw-<id>');
             a widget is rendered again only if a sensor it uses changed and the result differs; {{w.id}} is a
             unique id of the widget for own ids (id="{{w.id}}-temp"); CSS with unbalanced braces (would leave the
             nesting and apply to the whole WEBIF) is not stored and not applied
    - added: WEBIF setup page 'HTML Widgets' (admin only, storing is checked by the daemon too): list of the snippets,
             editor (name, kind, code, CSS, default parameters as JSON; CodeMirror with own modes for the template
             with its placeholders / actions, CSS and JSON, Ctrl-S stores, example texts in empty fields by the
             CodeMirror addon placeholder.js, now in lib/codemirror) with live preview of the current values
             and warnings for constructs affecting the WEBIF (<style>, <link>, <script>, on...= handlers, ids
             without {{w.id}}),
             new / store / duplicate / delete; the widget setup of the dashboard selects the snippet and sets
             its parameters (empty -> default of the snippet)
    - added: HTML widgets: expressions in the placeholders (own parser, no eval): calculations + - * / and
             ( ) with numbers and refs ({{p.vl - p.rl|1}}), comparisons > < >= <= == != in conditions
             ({{p.temp > 25 ? warm : ok}}, text in '...'), fields age / changed (seconds since the last update /
             change) and the format |ago ('vor 3 min'), widgets using them are rendered again every 30 s;
             a calculated number without |digits is rounded to 2 decimals
    - added: setup page 'HTML Widgets': export of all snippets resp. of the selected one as JSON file
             ('homectld-htmlwidgets', name, kind, code, CSS, parameters, no ids) and import of such a file;
             existing names are asked for: overwrite (the widgets show the new state at once) or as copy
             ('<name> (2)'); the daemon stores the import in one go (storehtmlwidgets action 'import')

2026-10-30: version 0.1.40
    - change: widget setup: height factor up to 4 (was 2)
    - added: the sensor data to the WEBIF contain the state ('state') of each sensor, e.g. the presence of a deCONZ
             motion sensor (its 'value' stays 0), usable in HTML widgets as {{DZS:0x23.state ? ja : nein}}
    - added: dashboard option 'Layout' Fließend | Raster (dialog of the dashboard, default Fließend as before):
             'Raster' places the widgets by a CSS grid of half widget units, a higher widget spans rows and the
             widgets beside fill them (e.g. one of height 2 beside two rows of height 1); the widgets keep their
             sizes, the order stays, the columns follow the window width, a spacer with linefeed spans the row
    - added: dashboard: Ctrl+click on the title of a widget opens the widget setup without the setup mode ('full
             control' needed, outputs with modes keep Ctrl+click for the mode), on an HTML widget on the whole widget
    - added: dialog 'Add Widget': double click on an entry adds only this one at once
    - change: backup.sh: table 'htmlwidgets' added
    - added: ESP32 sketch tpms (tpms/, like alpicool): tire pressure of BLE valve caps (LYTPMS app, manufacturer
             id 172) by a passive scan, two sensors per cap by the ID printed on it: TPMS:0x<ID>1 pressure [bar]
             with the battery [%] (column 'Batterie' of the sensor setup), TPMS:0x<ID>2 temperature [°C];
             only the caps of the config 'TPMS:<deviceid>' "wheels": ["318C4B", ...] are sent, with "learn" each
             new cap is added by itself (each device with company id 172, logged with format, rssi, address in
             the data); published at once on new data, the same data again with the next 'interval' (the caps
             repeat each packet ~10 times), nothing without a packet, all after a start of homectld; the message
             of the pressure carries the details of the cap (JSON tab of the info dialog); the scan runs without
             WLAN / MQTT too (values on the serial console); sensor type title 'Reifendruck', default widget
             'value', init requested at the start; the HTML widget 'Reifendruck Womo' maps the caps to the wheels
    - added: MQTT sensors: optional 'maxage' (seconds) in the message, without data for this time the sensor
             gets invalid (also if the device itself is gone), its last update stays
    - added: MQTT sensors with config (ESP32 sketches): parameters of the init message missing in the stored config
             (e.g. after a firmware update) and new items of arrays (caps learned by tpms) are added, the stored
             values are kept (before only the very first init was taken)
    - added: configuration: storing a changed config of an MQTT sensor (category 'Sensors') sends it to the sensor
             at once (was only at its next init / restart of the daemon), JSON compared by content
    - added: configuration: the JSON of the category 'Sensors' is shown indented in a higher box with fixed font,
             invalid JSON is not stored (marked red, message with the error)
    - bugfix: configuration: storing a category with only one item (e.g. 'Sensors') wasn't confirmed
              ('Konfiguration gespeichert')
    - bugfix: configuration: a category with only one item was shown very narrow (the table shrinks to its content)
    - bugfix: alpicool, kenwood: a '$' in the WLAN password was replaced by make / the shell ('&' and ':' broke sed),
              the ESP got a wrong password; the values go unchanged into config.h now (perl)
    - added: GPS tours: ferry, button 'Fähre' in the tool bar of an active tour (dialog price / note like the other
             events) starts the crossing (event 'ferry' with the current position), the same button ends it
             (with confirmation, 'Tour beenden' ends it too); on the ferry the recording goes on with a GPS fix
             (GPS:0x00 'Sat State', a point only on leaving the pause radius), no automatic pause; without GPS
             (in the hold) no points; a ferry open at a restart of homectld (switched off on the ferry) is
             resumed; ended without fix the next point is its end position, the distance up to it belongs
             to the ferry; table 'gpstourevents': new columns ENDLAT, ENDLON, ENDDISTANCE
    - added: GPS tours: the map draws the route on a ferry in its own color (teal), without points on the ferry
             begin and end are connected by a dashed line (tooltip with time, duration, km); the tour details
             show the ferries (count, duration, distance, costs), 'Strecke (GPS)' the driven distance and the
             ferry separately ('+ x km Fähre', live while on the ferry); the ferry time is not 'Fahrzeit', the
             ferry km are not taken for the consumption by GPS, the price counts to the total costs

2026-10-29: version 0.1.39
    - added: hmmqtt: the position of a running blind is shown, the actuator reports only the start and the end of
             a run; while it moves its status is requested every 2 s (no request while a command to it is pending,
             none if it didn't answer for 60 s)
    - bugfix: hmmqtt: a status request is answered by the actuator with INFO (its position) instead of an ACK,
              the request was repeated three times and reported as failed ('No answer of ..., giving up');
              an INFO with the counter of the request is taken as its answer now
    - change: config HomeMatic 'Anbindung' (homeMaticBridge) Aus | Node-RED | hmmqtt replaces the switch
              'HomeMatic Interface' (homeMaticInterface), taken over once at the start (on -> Node-RED resp. the
              bridge set before, off -> Aus), the old item is removed
    - bugfix: HomeMatic: the blinds weren't switched after a start of the daemon without answer of the CCU
              (listDevices), the commands had no channel ('channel undefined' at Node-RED); the channels are
              loaded from the table 'homematic' at the start now
    - bugfix: deCONZ: the battery of the sensors was lost with each event without battery (motion, button, value),
              the battery events of deCONZ were ignored, the battery of the switches wasn't taken at all;
              the battery is kept now, taken from the battery events and for switches at the init (without
              their last button event)
    - bugfix: deCONZ: the init made the last data of a sensor fresh (valid, last update = now), also of a sensor
              silent for a long time (empty battery); the time of the data at deCONZ (lastupdated) is taken
              now, a measuring sensor with data older than 3 hours is invalid (faded); at runtime temperature,
              humidity and pressure sensors without data for 3 hours get invalid (the Aqara ones report hourly)
    - bugfix: deCONZ: devices renamed in Phoscon kept their old name / title in homectld, the name is taken
              at each init now (an own title of the sensor setup stays)
    - added: battery symbol in the color of the charge (green, yellow < 60 %, orange < 30 %, red < 15 %) in the
             info dialog of the dashboard and as column 'Batterie' in the sensor setup
    - added: deCONZ: the MAC of the lights / sensors as the deCONZ log shows it (e.g. 00158D0002310239), in the info
             dialog of the dashboard (tab 'Daten') and below the ID in the sensor setup
    - change: deCONZ: internal resources are skipped: 'Daylight', 'CLIPDaylightOffset' (day segments of Phoscon,
              'Offset Ref ...') and 'Configuration tool' (the coordinator itself)
    - bugfix: dashboard: spacers without title were shown as empty boxes (since 'title for spacer'), they are
              invisible again outside of the setup mode, with title they show the widget background
    - change: theme color --green added to all style sheets

2026-10-26: version 0.1.38
    - added: HomeMatic without CCU and Node-RED: new service hmmqtt (homematic/, built / installed with 'HOMEMATIC = 1'
             in Make.user) talks BidCos-RF via a CUL stick (CC1101 868 MHz, culfw) and is controlled by MQTT
             (base topic 'homematic': status, devices, state/<channel>, pairing, event/paired|removed retained / events,
             set/<channel>, get/<channel>, pair, remove); it takes the address (hmId) of the former CCU, the paired
             devices keep working; BidCos frames with counter, ACK and 3 repeats, status requests at the start, pairing
             (writes itself as central into the device) and removing, own device list (/var/lib/hmmqtt/devices.json),
             sniff mode -s (only log the received frames, e.g. beside the CCU); device types so far: blind actuators
             HM-LC-Bl1PBU-FM, HM-LC-Bl1-FM, HM-LC-Bl1-SM, HM-LC-Bl1-PB-FM (level, stop, position / direction)
    - added: config HomeMatic 'Anbindung' (Node-RED | hmmqtt) and 'MQTT Topic des Dienstes hmmqtt' (category renamed
             'HomeMatic'); with hmmqtt the blinds are taken from the devices of the service (same addresses HMB:0xNN via
             the table 'homematic'), their position / moving / direction from its states, the commands (by hand, time
             control, shading) go to the service instead of Node-RED; a change of the settings reconnects MQTT
    - added: WEBIF setup page 'HomeMatic' (with hmmqtt only): state of the service, pairing (60 s with the remaining
             time), status request of all devices, device list (name, type, serial, rf address, firmware, position,
             last heard, RSSI) with 'Abmelden'
    - bugfix: deCONZ: lights of the type 'Color temperature light' were taken as color lights (the long press opened
              the color wheel, a change switched the light on with an error 'hue not available'); they are dimmable
              only now, the capabilities of the deCONZ lights are updated on every start
    - added: deCONZ lights switched by the light rules or the time control are checked: a command lost on the air
             (APSDE-DATA.confirm 0xA7 / 0xE9, the light stayed on / off) is repeated if the state of the light
             differs 5 s to 80 s after it, twice at most ('repeating' / 'giving up' in the log); the same command
             to the same light within 2 s is sent once (off timer and 'follow' at the same time); switching by
             the WEBIF ends the check; groups are not checked
    - added: dashboard: long press on a dimmable light without color opens a brightness dialog (slider 1 - 100 %,
             sent on release)
    - change: dashboard: the long press of a light is cancelled by moving the finger / mouse (scrolling the
              dashboard opened the color wheel, a touch on it switched the light on); the color and the brightness
              dialog close by ESC and by a click / touch beside them
    - bugfix: dialog 'Regeln' (DZS): the checkbox 'Nur im Zeitfenster' was invisible (missing label), the option
              could not be switched on for a rule without a time window
    - change: info dialog of the dashboard: the time control is shown in the tab 'Regeln' (was in the tab 'Daten'),
              with the position resp. brightness and the date range
    - change: dialogs: the right margin is inside the scroll area, the scrollbar at the right edge

2026-10-25: version 0.1.37
    - added: shading of the blinds (shade.c), section 'Beschattung' of the dialog 'Zeitsteuerung' of a blind (HMB):
             while the sun shines on the window (azimuth range, minimal elevation) and optional the brightness
             (lux sensor) and the outside temperature reach their thresholds for 'Verzögerung Beschatten' minutes
             the blind moves to the shading position, after the conditions are gone for 'Verzögerung Ende' minutes
             back to the position before; it moves only down (a lower blind stays), moves back only if it still
             stands at the shading position, moved by hand no shading for this blind until the next day, the time
             control has priority; the state is shown in the tab 'Regeln' of the info dialog, kept in memory only
    - added: sun position (azimuth / elevation) of the sun times, shown in the dialog 'Zeitsteuerung' ('Sonne jetzt')
    - added: deCONZ: the brightness 'state/lux' of light sensors (ZHALightLevel) is taken as value
    - added: time ranges (outputs, deCONZ lights / groups, blinds) optional valid on some days of the year only
             ('Gültig' day / month from - to, also over the turn of the year), e.g. to close a blind later in
             summer; a range over midnight belongs to the day of its start; shown in the info dialog
    - change: dialog 'Zeitsteuerung': the time ranges are shown one below the other (were side by side and ran out
              of the dialog), the button '+' below the last one, the dialog scrolls vertically

2026-10-25: version 0.1.36
    - added: sun times (sun.c): dawn, sunrise, sunset and dusk of the day (civil twilight -6°, sunrise / sunset
             -0.833°), new text sensor SUN:0x01 'Sonne' with all four times (Plain Text widget shows them as table,
             on the HASP panel the tabs are replaced by blanks); recalculated once a day, on a change of the
             configuration and if the position moved more than 10 km; midnight sun / polar night are handled
             (without dawn / dusk sunrise / sunset are used, without these the sun is up / down all day)
    - added: config 'Standort aus GPS' (Daemon, default off): position for the sun times and the weather from the
             GPS receiver (GPS:0x0a), also the last known one, else latitude / longitude of the configuration
    - added: time ranges of the outputs (tab 'Zeiten'): start and end either a fixed time or a sun event
             (Morgendämmerung, Sonnenaufgang, Sonnenuntergang, Abenddämmerung), each with an offset in minutes;
             the resolved time of today is shown next to it; existing ranges stay valid
    - added: time control of deCONZ lights / groups (DZL, DZLG) and HomeMatic blinds (HMB), dialog 'Zeitsteuerung'
             (Sensor Setup -> Setup): switched only at the limits of the ranges (unlike DO / GPIO), switching by
             hand stays until the next limit; on / off (brightness optional) resp. position at 'Zu' / 'Auf';
             a limit may be 'keine'; limits missed by a restart are not caught up; a moving blind gets LEVEL, not STOP
    - added: light rules without LUA (lightrules.c), dialog 'Regeln' of the deCONZ switches / motion sensors (DZS):
             trigger button code or motion, action Umschalten / An / Aus / Folgen, targets (lights, groups, outputs),
             brightness, transition, optional time range for switching on, off timer retriggered by each event
             which switches off only what the rule switched on; each button event / motion is an event, also the
             same value again; the timers are kept in memory only
    - added: info dialog of the dashboard: tab 'Regeln' with the rules of a sensor resp. the rules switching a
             light and a running off timer; the time ranges are shown resolved ('Sonnenuntergang -30 (16:44)')
    - change: dashboard: day / night of the clock by the sun times of the daemon (also with the GPS position)
    - change: deCONZ groups are switched with an explicit state by the time control and the light rules
             (toggling by the WEBIF as before)
    - change: openweathermap: requested for the position of 'Standort aus GPS'

2026-10-18: version 0.1.35
    - bugfix: WEBIF: a websocket connection closed without the close handshake (page reload, mobile client vanished)
              kept its entry in the client list; its queue grew with every broadcast and the service thread armed the
              writable callback on every loop, 100 % CPU of one core until the restart; the client is removed now,
              a choked connection is retried every 200 ms instead of every loop

2026-10-18: version 0.1.34
    - added: GPS: view 'Sat' on the map page for aligning the dish: bearing line to the TV satellite (config
             'TV-Satellit: Orbitposition', default Astra 19.2 E), the vehicle axis and the outline of the motorhome on
             the map, azimuth, elevation,
             LNB skew and the angle relative to the vehicle (vehicle from above), the vehicle axis is the course of
             the last movement (new sensor GPS:0x0b 'Heading' of gpsmqtt.py, kept while standing, switch 'rückwärts
             eingeparkt' for + 180°); the text of the DVB signal monitor with start / stop, its sensor is configured
             as 'TV-Satellit: Signal-Sensor' (e.g. SC:0x30 of dvb-signal.sh), without it the view is not offered;
             the view opens at the maximum zoom; for a crank mast the turns for the elevation ('TV-Satellit: Kurbel',
             degrees per turn, default 12 = Kathrein HDM 140)
    - change: GPS map: the current position is shown as motorhome symbol (mdi-rv-truck) instead of the blue dot
    - added: GPS: receiver option 'Galileo aktivieren' (u-blox 8: GPS + Galileo + GLONASS via UBX CFG-GNSS, the
             u-blox 7 answers with NAK), sent with the other receiver settings
    - bugfix: GPS: after a daemon restart the live map stayed empty (world map) as long as the position did not
              change (receiver with static hold at standstill), the unchanged position is taken over now
    - added: contrib/armbian/enable-header-dtd.sh: option --uart1 enables UART1 of the ODROID M1 header (/dev/ttyS1,
             e.g. for a GPS module), documented in contrib/armbian/README.md
    - change: make git: the commit message is taken from the HISTORY block via a file, line feeds and '$' in the
              text stay intact (were lost by the shell quoting)

2026-10-06: version 0.1.33
    - bugfix: dashboard menu: the buttons were sorted as strings (order 10 before 2), with more than 10 dashboards
              the order looked random and every drag & drop scrambled it further
    - change: drag & drop of dashboard buttons and widgets: dragged to the left the element is placed in front
              of the drop target instead of behind it
    - added: dashboard widget type 'Balance' like the HASP one: horizontal bar with zero in the middle for
             bipolar values (negative to the left in the first color, positive to the right in the second),
             scale from 'Skala Max' (symmetric) or a negative 'Skala Min', option 'Richtung tauschen'
    - added: dashboard widget type 'Level' like the HASP one: MDI symbol filled by percentage in the bar
             color (range from the scale), the outline variant of the symbol as frame, option 'Füllung als Fläche'
    - bugfix: GPS tours: the GPS drift at standstill (100-200 m, 2-24 km/h shown) kept storing points and
              interrupted the pause every few minutes, a night stop of 9.5 h counted as 4.9 h pause and 10 km;
              movement for the pause now means leaving the radius 'gpsTourPauseRadius' (default 200 m) around
              the position of the last movement, no points are stored while paused
    - added: GPS tours: each automatic pause is stored as event 'Stillstand' (type 'halt', new column
             gpstourevents.endtime, added automatically) and listed with begin, end and duration; a pause /
             night stop entered during the halt takes over its begin, end and duration, the halt is not listed twice;
             the tour head shows the driving time (duration minus pauses)
    - added: GPS: u-blox receiver settings 'Static Hold' [km/h] and dynamic model 'Automotive' (Setup -> GPS), sent
             via MQTT to gpsmqtt.py (registers its command topic with 'init', default <topic>/in) which writes
             them into the receiver (UBX CFG-NAV5) on every port open; the u-blox 7 keeps them in RAM only
    - added: Make.user switch GPS: 'make install' installs the GPS service (gps.u-blox),
             'make install-dependencies' installs its python modules
    - bugfix: GPS map: zooming (buttons, wheel, pinch) stopped the following of the position in the live view and
              in the map of the tour being recorded, only dragging stops it now; after a zoom the position is centered again
    - added: GPS map: zoom buttons (+ / -) in the button column on the right, in the style of the other map buttons
    - change: GPS tours: the recording state symbol of the tool bar is replaced by the color of the 'Touren' button
              and of the 'Map' tab of the main menu (visible on every page): red while recording, orange while paused;
              new theme color --orange, --red added to the light / blue / yellow themes
    - bugfix: GPS map: a tour with a tiny extent (recorded at standstill) opened at the maximum zoom, nothing to
              zoom in any more; the tour and 'Zentrieren' fit to zoom 17 at most, the tiles go to zoom 19 now (was 18)
    - change: the live position is logged with the new eloquence flag 'Gps' (formerly always), on movement
              only and at most every 10 seconds
    - bugfix: gpsmqtt.py: only the talkers GP / GN were read, the RMC sentence of combined receivers ('$GNRMC',
              u-blox 8 and newer) was missed by a typo (speed stayed 0, no date / fix state); RMC and GGA of any
              talker are used now; options -d (device) and -b (baud rate) for other receivers; receiver notes in the README
    - bugfix: GPS: gpsmqtt.py published the position 0/0 (and the geocoding of it) before the first fix after its
              start; the position sensors are published only with a position now, the daemon ignores 0/0 for
              the live map and the tour
    - change: 'make restart' does the full install (optional parts included) and restarts, besides the daemon,
              the running services of the repository (w1mqtt, bmsmqtt, votromqtt, i2cmqtt, victronmqtt, mopeka,
              thetford, gpsmqtt); 'make lrestart' stays daemon only

2026-10-04: version 0.1.32
    - added: widget option 'Spin bei Aktivität' for symbol widgets: while the sensor is on the dashboard symbol
             turns (formerly hard coded for mdi-snowflake) and the HASP Symbol / SymbolValue widgets show a
             turning ring (spinner) around the symbol; existing snowflake widgets need the option set once
    - bugfix: LUA sensors (CV / DO) with watch() dependencies were re-evaluated on every process() call (each
              incoming MQTT value) as long as the result did not change, since the check compared the change
              time of the dependency with the change time of the result; now compared with the last run of the
              script. Scripts accumulating time between the calls (e.g. the compressor runtime of the day)
              saw only 1-5 s per call and lost them by rounding - broken since the end of July
    - added: LUA: every(seconds) requests a periodic run of the script in its own interval, in addition
             to the watch() dependencies
    - change: LUA: no forced run of all scripts once per minute any more, a script runs on its watch()
              changes and its every() interval; without both declarations it runs every 60 seconds (as before);
              a saved script runs again at once. Scripts with watch() only that depend on the passing of
              time (hold times, timeouts) need an every() now
    - change: contrib/lua-examples/danfoss-compressor-time.lua: counts seconds in the script (every(10)),
              only the result is rounded to minutes; takes the stored minutes over after a daemon restart
    - bugfix: HASP: a stale sensor (device offline, e.g. ALPICOOL) kept its last state on the panel,
              it is shown as 'off' now like on the dashboard
    - bugfix: int columns read from the database could carry stale upper bytes (bound as 4 byte MYSQL_TYPE_LONG
              into the 8 byte value): the periodic evaluation built sensor keys like 'CV:0xffffffff00000003',
              the LUA bookkeeping (watch / every / last run) was split between two keys per sensor
    - bugfix: LUA scripts were run during the initialization (GPIO setup) before the bindings existed, the
              failed first run ('watch' nil) counted as done and the script never collected its watch() / every()
    - bugfix: an unchanged ADS (i2c analog) value cleared the pending evaluation of the LUA sensors triggered by
              another sensor; CV results (e.g. 'Strom (Verbraucher)' from BMS:0x02) lagged behind by minutes
    - added: HASP setup: buttons 'Panel wecken' (sends 'idle off': display on, idle cycle restarts),
             'Panel neu starten' (reboot, with confirmation) and 'Screenshot' (opens the screenshot page of
             the panel's web server; the IP comes from the panel's statusupdate, requested with every page send)

2026-10-04: version 0.1.31
    - added: HASP: widget type 'Balance' - horizontal bar with zero in the middle for bipolar values
             (battery current, grid power): negative to the left (red), positive to the right (green),
             symmetric scale from 'Skala Max' or asymmetric with a negative 'Skala Min', option 'Richtung tauschen'
    - added: HASP: widget type 'Timer' (pseudo sensor TIMER:0x01) - countdown of 1..60 minutes running in the
             panel firmware with the board buzzer as alarm, step buttons (option 'Schritte', default -1 / +1 / +5)
             and Start-Stop act locally, time display and buttons grow with the card height;
             needs the firmware 0.7.0.2 (commands custom/timer and custom/beep, update over WLAN with openHASP/ota.sh)

2026-10-03: version 0.1.30
    - change: GPS tours: the tab bar shows only the recording state symbol, the details
              (distance, points) moved behind 'aktiv' / 'pausiert' in the head of the tour
    - change: GPS tours: mdi icons for the 'Live' / 'Touren' buttons, the tool bar looks like the dashboard
              menu (background, button size with the big dashboard symbols / kiosk) instead of its own style by display width
    - added: GPS tours: each stored point is pushed to the WEBIF ('gpstourpoint' with distance and
             points), the tour list / head / map update per point; the map of the tour being recorded
             grows with the points and can optionally follow the position (button like the live view)
    - change: GPS tours: the tour map no longer re-fetches all points on state changes, only the events
    - added: WEBIF reloads itself after an update: index.html carries a build id (meta 'webif-build',
             genindex.sh), the page compares it with the server's index.html on every socket connect;
             iOS home screen apps kept the old start page from their own cache, even after a force quit
    - change: index.html: home screen icon also as 'apple-touch-icon' (the 'precomposed' variant is deprecated),
              switched with the instance icon like the favicon
    - bugfix: HASP: the objects of a card are sent in one jsonl message with a pause between the messages;
              one message per object overran the receive queue of the panel (64), cards were missing now and then
    - bugfix: HASP: CSS color names of the widget settings (e.g. 'green', 'gray' of older dashboard widgets)
              were not understood, the panel showed the default colors (blue for 'on')
    - added: HASP: idle times of the panel (dim / display off) on the HASP setup page, sent with the pages
    - bugfix: script sensors: a 'title' reported by a script replaced the script name in the valuefact,
              the script could not be called any more ('scripts.d/<title>: not found')
    - added: script sensor dvb-signal.sh: switch which monitors the DVB signal (dvb-fe-tool --femon) about
             once per second for aligning the dish, lock / level / C/N as text of the widget
    - change: setup: the sensor filter of the HASP page is kept for the session, the signal filter of the Wifi page permanently
    - change: HASP: Level widget: the fill refers to the drawn height of the symbol (glyph bounds from the
              MDI font; a drop looked full at 83 %), option 'Füllung als Fläche' fills a rectangle behind
              frame symbols without a filled variant (e.g. mdi-crop-landscape as a tank)
    - added: HASP: widget type 'Choice' (button matrix of the choices of the sensor, the current value is
             highlighted, a touch sends the choice to the command topic like the dashboard choice widget)
    - bugfix: HASP: touch on a symbol of a sensor with a MQTT command topic (e.g. KENWOOD, VICTRON) was
              ignored as 'not controllable', it is switched via the topic now like from the WEBIF
    - added: GPS: view 'Tankstopps' (gas station icon): all fuel stops of all tours, fuel stops can be
             entered outside of a tour (with date / time), consumption from full tank to full tank
             across the tours and the average over all fills
    - change: GPS tours: the consumption chain of a tour starts at the last full tank before the tour
              (any tour or standalone), the odometer of the tour start is used only without one ('ab Tour-Start');
              the tour details show date and odometer of that full tank
    - bugfix: GPS live map: following stopped itself after the first automatic pan

2026-09-27: version 0.1.29
    - change: iOS home screen app: status bar 'black-translucent' without viewport-fit=cover / theme-color and the
              menu fixed at the top (like the epgd WEBIF), which avoids the iOS 27 status bar blur over the menu
    - change: footer: height by content, single-line status message, clear of the rounded display corners in the iOS app

2026-09-25: version 0.1.28
    - added: widget dialog: button 'Reset' resets the widget's settings to the defaults of the
             valuefact, as if it was just added to the dashboard
    - added: dashboard widgets whose sensor (valuefact) no longer exists or is inactive are shown
             marked (dashed red frame, 'Sensor fehlt' / 'Sensor inaktiv') instead of hidden / empty
    - added: choice widget: option 'Buttons' shows the choices as a wrapping button field instead of a list
    - change: symbol widget: a stale sensor (e.g. ALPICOOL offline) is displayed as 'off' (symbol, color, no animation)
    - added: config option 'Große Dashboard Symbole' (WEB Interface), the URL parameter 'kiosk' has priority

2026-09-20: version 0.1.27
    - bugfix: restored status sensors of MQTT devices (e.g. TASMOTA via mqtt.d) showed 'on' after a start
              until their first message: the kind was unknown and the value (-1) was published instead of
              the state; the kind is stored and restored with the IO state (new column iostates.kind)
    - change: i2cmqtt -h describes the supported chips (purpose, channels, ranges, addresses)
    - added: make install-dependencies (contrib/install-dependencies.sh): installs the build / runtime dependencies for
             Armbian and Ubuntu, libgpiod 2 and libwebsockets from source if needed, optional parts
             (WOMO incl. mariadb-server and mosquitto, MOPEKA, THETFORD, GARMIN) according to Make.user

2026-09-19: version 0.1.26
    - added: kenwood: receiver for the steering wheel remote (ESP-NOW, enabled by KENWOOD_REMOTE_MAC),
             remote sketch kenwood/kenwood-remote for the ESP32-C3 Super Mini
    - bugfix: MQTT converter scripts (/etc/homectld/mqtt.d) were only called for JSON payloads
              (since 05/2026, e.g. TASMOTA 'OFF' failed with 'Can't parse json'), checked before parsing again
    - bugfix: crash (atoi(nullptr)) in switchCommand() when the state of a sensor was restored on its
              MQTT init message; the stored state is passed now, TASMOTA gets ON/OFF instead of TOGGLE
    - bugfix: switching TASMOTA devices sent JSON instead of ON/OFF/TOGGLE (since 05/2026), devices are
              recognised by their command topic (cmnd/...) independent of the type set by the converter script
    - bugfix: sensors restored from iostates at start were shown dimmed (invalid) in the WEBIF until the
              first new data arrived (since 0.1.17); restored data is marked valid, 'last' is stored and
              restored too (new column iostates.last, added automatically); the IO state is now stored
              for sensors without recording as well, so all sensors show their last data after a start

2026-09-19: version 0.1.25
    - added:  kenwood: OTA firmware update for the ESP32 sketches (make upload-ota, also alpicool),
              scanned NEC codes of the DMX8019DABS, presets, power via ACC relay, ESP-NOW remote (planning)
    - change: Sensor setup in the WEBIF shows newly registered sensors without page reload
    - added:  'Add Widget' dialog allows selecting several widgets at once, across filters
    - bugfix: WEBIF: after a login the login page came back (it was stored as start page),
              now the dashboard opens; enter in the login fields submits (form with default button)
    - bugfix: WEBIF: no dashboard was active when none was remembered (e.g. after a login with
              fresh storage), now the first one is selected
    - change: replyResult() takes a printf-style format (status, client, format, ...), old signature removed
    - change: cDbTable::find() / fetch() and cDbStatement::fetch() return bool instead of int (yes/no)

2026-09-17: version 0.1.24
    - change: build: the unused defines _POOL / _WOMO are gone (the make variable WOMO still selects contrib/womo)
    - bugfix: build with GCC 15 (Ubuntu 26.04): sol.hpp optional<T&>::emplace called a non-existing construct()

2026-09-16: version 0.1.23
    - added:  contrib/cleanup-false-zeros.sql: removes the false 0 samples
              and repairs the peaks (dry run by default, see the header)
    - change: the peaks (min / max in the widget) are maintained also for sensors without recording

2026-09-16: version 0.1.22
    - change: Garmin: edit / bulk edit sends type, name and location in one request per activity
              (garmin.py edit, one call instead of one per field)
    - added:  Garmin: filter on the location (with suggestions), the name filter matches the name only
    - added:  Garmin: shift / ctrl click on a check box selects the range from the last clicked one
    - added:  Garmin: sort the lists by a click on the column header
    - bugfix: progress dialog: the 5 minute timer of an earlier dialog closed a later one
              (e.g. the one of the bulk edit), the dialog of the bulk edit lives as long as the daemon waits
    - bugfix: progress dialog: the spinner was cut on the right (fixed width 125px vs. the dialog margins)
    - added:  make gzip-web (gz): only refresh the gzip twins of the web files, no install
    - added:  Garmin: distance from the GPS track when Garmin's deviates by more than the configured
              percentage (config 'Distanz aus dem Track ab Abweichung', default 50 %); computed when a
              track is loaded, stored in the new column activities.trackdistance, the list marks it in
              italics, the details show both values, the track header shows the track length
    - change: Garmin: the sync stores the values of the list entry as preliminary details (no
              'details' call needed for most values), the dialog offers 'Details nachladen' for the
              rest (min. HR, avg. temperature); 'make install' + a full
              sync ('alle') fill them for the existing activities
    - added:  config item type 'ComboChoice' (ctComboChoice): text input with the values stored before
              as suggestions (internal item '<name>History' with value and label, the label is resolved by
              the WEBIF, setup.js comboLabelResolvers), used for 'Windy App Spot ID' - the spot name comes
              from Windy's widget endpoint, spots are picked by name, a button forgets the entered value
    - change: the icon font (mdi, 400 kB) is preloaded with the page, the icons appeared late when the
              font was first requested by the first icon drawn (e.g. on the setup page)
    - change: web server: mime types for fonts (woff2, woff, ttf), json and ico (were text/plain)
    - bugfix: Garmin: the type filter's options followed the name / location filter only with the next
              list push and stayed restricted after the filter was cleared
    - bugfix: Garmin: details with an emoji in the description could not be stored (tables are utf8mb3),
              the JSON is written ASCII escaped now; the sync message counted all activities as new
    - bugfix: start: loadIoStates() reset the values received during the init to 0 (float read as int),
              the first store wrote them as 0 (since 0.1.17); invalid / script init data is not stored
    - change: code cleanup: the empty subclass HomeCtl (specific.*) is gone, Daemon is renamed to HomeCtl,
              the configuration items moved to the new config.c

2026-09-14: version 0.1.21
    - added: System Services: 'Options' in the burger menu opens /etc/default/<service> in the
             editor (only if the file exists), save or save & restart the service
    - change: make install: systemd units are only written when their content changed,
              'systemctl daemon-reload' only in this case (installUnit in Make.config)

2026-09-14: version 0.1.20
    - added: Garmin: location editable, bulk edit (check boxes in the list, group check box) of
             type / name / location via garmin.py settypes / renames / setlocations
    - added: Garmin: world map of the activities (start positions as points colored by type,
             legend filters, click opens the track), speed / time / altitude on hovering the track
    - added: 'Zentrieren' button on the maps (live map, Garmin track, activity map)
    - change: Garmin: water sports show km/h next to the knots everywhere (list, details, track, hover)
    - added: GPS tours: odometer at start / end and a comment (gpstours, editable with the name), events while
             recording (fuel stop with liters, price and odometer, toll, pause, night stop, note)
             with the current position in the new table 'gpstourevents'; costs and fuel consumption
             per stop (partial fills count to the next full tank, by odometer and by GPS distance) and average are calculated and
             shown in the list, the tour info and as markers on the map (edit / delete)
    - change: tour name dialog in the look of the other dialogs, field labels in dialogs
              in the dialog text color (the panel gray was too pale)

2026-09-13: version 0.1.19
    - bugfix: dialogs on phones: size and center by the visible area (on iOS Safari the OK
              button ended below the screen), buttons wrap, Garmin details in one column
    - added: scroll arrows at the button strips (main tabs, dashboards, setup menu) when
             there is more to scroll, a click scrolls, on touch devices swipe as before
    - change: loading: files with version tag are cached a year ('immutable'), others get
              Last-Modified / 304; 'make install' creates gzip twins (<file>.gz) which the
              daemon serves; CodeMirror (LUA editor) is loaded on demand; moment without
              the locale bundle (de only)

2026-09-13: version 0.1.18
    - added: Garmin table shows two dots per activity: details / track already loaded
    - added: GPS tour stop asks for the end: now or the arrival at the final position
             (config 'Tour: Toleranz Ankunft', default 200 m)
    - change: build: HISTORY.h is included by main.c only (a version bump rebuilds main.o instead
              of everything), dependency rules keep the lib/ paths (header changes there rebuild
              the objects now), -pipe, compile echo shows the directory

2026-09-13: version 0.1.17
    - change: SensorData got setters (setValue/setState/setText/touch) which maintain
              last, changedAt, valid and a 'dirty' flag; store() writes a sensor only with
              new data (dirty) instead of comparing time stamps (the 'time(0) - 1' hack is gone);
              last, changedAt, valid and dirty are private now (getters, named mutators)
    - added: The last raw message (JSON) of a sensor is kept and shown in the widget info
             dialog on a second tab 'JSON' (MQTT, Deconz, Arduino, W1, ...)

2026-09-12: version 0.1.16
    - added:  Garmin Connect activities fetched on demand via
              garmin/garmin.py into the new table 'activities', grouped by type, details,
              change of type and name, GPS track on a map colored by speed (see garmin/README.md)
    - change: Browser cache time of the WEBIF files reduced from 1 hour to 10 minutes;
              htdocs/index.html is generated from index.html.in with versioned asset
              URLs (?v=<content hash>), browsers load changed files right after 'make'
    - added:  'make config' edits Make.user interactively (dialog based), GARMIN switch
              in Make.user to include the Garmin script in 'make install'

2026-09-12: version 0.1.15
    - added:  WEBIF Setup -> Wifi: 'Forget' button deletes stored connection profiles,
              list of all stored profiles with the bound device, the present wifi
              device (vendor, product, MAC) is shown; the last profile of a SSID is
              renamed to the SSID when duplicates ('SSID 1', ...) are deleted
    - bugfix: Wifi connect failed for stored networks after a change of the USB wifi
              stick (profile bound to the old interface name), the profile is unbound now

2026-09-12: version 0.1.14
    - added:  WEBIF widgets can show the peak min value in addition to the peak max
              (Value, Chart, MeterLevel, Gauge); the Meter widget shows min/max
              above the gauge
    - bugfix: The first store after a daemon start wrote a sample with value 0 for
              every sensor which had not reported yet (poisoned charts and peak min)

2026-09-12: version 0.1.13
    - added: Support of the INA219 current/power monitor in the i2cmqtt service
             (option --ina), publishes bus voltage, current and power; the shunt
             resistor is configurable and defaults to 0.1 Ohm

2026-09-12: version 0.1.12
    - added: ESP32 sketch kenwood/ to control a Kenwood car radio via the steering wheel
             remote wire (MQTT -> NEC codes), power state read from P.CONT

2026-09-12: version 0.1.11
    - added: Recording of GPS tours (WEBIF: Map -> Touren), points are stored on movement,
             auto pause/resume, survives a restart; new table 'gpstours'

2026-09-08: version 0.1.10
    - added: Support of openHASP touch panels (e.g. Elecrow CrowPanel) as display.
             Pages and widgets are configured in the WEBIF (Setup -> HASP Panel),
             the daemon sends them via MQTT, shows live values and handles touches
             on switch widgets. Widget types: Symbol, SymbolValue, Value, Text,
             Meter, MeterLevel, Time and Level (symbol filled by percentage).
    - added: Help buttons in the WEBIF open the README at the related section

2026-01-27: version 0.1.9
    - added: Support of LTE modem (Alfa Tube-U4G LTE USB Modem)

2025-12-21: version 0.1.8
    - change: Improvemets regarding http and websocket handling

2025-08-05: version 0.1.7
    - added: TASMOTA interface

2025-02-23: version 0.1.6
    - change: Update of README

2024-12-18: version 0.1.5
    - change: Improved deconz websocket reconnect

2024-05-07: version 0.1.4
   - change: Style improvements
   - change: Added color condition for meters bar color
   - added:  script update.sh to update homectld via WEBIF

2024-05-05: version 0.1.3
   - change: improved info dialog

2024-05-05: version 0.1.2
   - fixed: Pool pump steering

2024-05-01: version 0.1.1
   - added:  raspberry pi porting
   - change: style adjustments

2024-03-03: version 0.1.0
   - added:  i2c bus components
   - added:  victron protocol
   - change: many improvements
   - added:  configurable widget color condition
   - added:  condition for automatic outputs
   - added:  demo code for systemd interface

2023-01-07: version 0.0.7
   - change: minor improvements

2022-10-24: version 0.0.6
   - change: minor improvements like vdr url

2022-07-19: version 0.0.5
   - change: git merge

2022-07-19: version 0.0.4
   - change: development

2022-01-31: version 0.0.3
   - change: first release of common homectld version

2021-05-25: version 0.0.2
   - change: changes and fixed

2020-04-16: version 0.0.1
   - start of implementation

 * ----------------------------------------
 */
