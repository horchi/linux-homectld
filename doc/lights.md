[← Back to the overview](../README.md) | [Deutsch](de/lights.md)

# Light and Blind Control

Lights and groups of deCONZ (`DZL`, `DZLG`), lights and blinds of free@home (`FHL`, `FHB`), HomeMatic blinds (`HMB`)
and the outputs (`DO`, `GPIO`) can be switched by time and by switches / motion sensors (deCONZ `DZS`,
free@home `FHS`), configured in the WEBIF, no NodeRed and no Lua needed.
The setup of deCONZ / free@home itself is described in [deCONZ](deconz.md) and [free@home](freeathome.md).

## Sun times

The sensor `SUN:0x01` *Sonne* shows dawn, sunrise, sunset and dusk of the day. They are calculated for the
position of the configuration (latitude / longitude), with *Daemon -> Standort aus GPS* for the position of
the GPS receiver (useful in a motorhome). The dashboard switches day / night by them.

## Time zone

With *Daemon -> Zeitzone aus GPS* (default off) the time control, the rules and the sun times use the time zone of the
GPS position instead of the one of the system: 22:00 is 22:00 local time at the place of the motorhome.

- the zone is looked up without internet in a file with the borders of the time zones of Europe (incl. Azores, Canary
  Islands, Iceland and Turkey, accurate to about 100 m); countries with the same time are merged, e.g. `Europe/Paris`
  is used in Spain too
- the file `/var/cache/homectld/timezones.dat` (~0.4 MB) is built once by homectld (`homectld-update-timezones.py`,
  downloads about 25 MB) if the option is on, a GPS position is known and the file is missing; without internet it is
  tried again every 30 minutes
- outside of Europe and without GPS the last known zone stays, also after a restart
- *Daemon -> Zeitzonen aktualisieren* builds a new file, only needed if a country changed its time zone
- the borders are made of [timezone-boundary-builder](https://github.com/evansiroky/timezone-boundary-builder), data
  © OpenStreetMap contributors, license [ODbL](https://opendatacommons.org/licenses/odbl/)
- if the clock is put forward by the new zone the skipped fixed times are caught up; put back, a time can occur twice
- recordings, charts and the log stay in the time of the system, the WEBIF shows times in the zone of the browser
- the GPS tours and their events keep the time zone of the place, see [GPS](gps.md#local-time)
- needs a build with GCC 14 or newer (e.g. Debian trixie), else the option has no effect (message in the log); needs
  also the package `tzdata`

## Time control

*Sensor Setup*, setup of a light, group or blind -> dialog *Zeitsteuerung*:

- one or more time ranges, start and end either a fixed time (`06:30`) or a sun event (Morgendämmerung,
  Sonnenaufgang, Sonnenuntergang, Abenddämmerung) with an offset in minutes, e.g. *Sonnenuntergang -30*;
  the resolved time of today is shown next to it
- optional valid on some days of the year only (*Gültig* day / month from - to), e.g. to close a blind
  later in summer
- lights: on at the start, off at the end, optional with a brightness
- blinds: *Zu* at the start, *Auf* at the end, each range with its own positions for both [%] (e.g. 22:00 to
  30 % and 23:30 completely closed); ranges stored before take the former position of the blind until stored again
- switching only happens at the limits of a range; switched by hand it stays until the next limit
- a limit missed while homectld was stopped (restart, power off of the motorhome) is caught up at the start,
  up to 2 hours back and per light / blind only the last one (closed at 22:00 and opened at 06:30 -> only
  opened); it waits until deCONZ and MQTT are ready (at most 2 minutes). The time up to which the limits are
  done is stored once a minute in `/var/cache/homectld/actortimes.json`
- *Zeitsteuerung aktiv* switches the whole time control of the actor off without losing the ranges
- each range has its own checkbox (left of the row): unchecked it is switched off but stays configured, shown dimmed

The outputs (`DO`, `GPIO`) have their time ranges in the tab *Zeiten* of their setup, with the same sun events
and the checkbox per range.

## Rules of switches and motion sensors

*Sensor Setup*, setup of a deCONZ switch or motion sensor (`DZS`) -> dialog *Regeln*, one or more rules:

- trigger: a button code of the switch or *Bewegung* of the motion sensor
- action: *Umschalten*, *An*, *Aus* or *Folgen* (on with motion, off when the sensor reports no motion anymore)
- action *Dimmen (Taste halten)*: holding the button (e.g. `1001`) dims the targets, the button of *Stopp bei Taste*
  (release, e.g. `1003`) stops it; *Übergang* is the time over the full range (default 4 s). Off targets go on
  with the lowest brightness and get brighter, else darker from 50 % on and brighter below; holding again within
  5 s after the release dims in the other direction; still holding at the end (lowest brightness / 100 %) it dims
  back after a short pause (1 s), back and forth until the release (at most 60 s)
- targets: one or more lights, groups, outputs, scenes or the display of the HASP panel (`HASP:0x01`, e.g. a motion
  sensor wakes the panel; off / *Aus nach* switches its display off)
- optional brightness [%] and transition [s] (fading time)
- optional off timer *Aus nach* [s], restarted by each event, switches off only what the rule switched on
- optional time range (fixed or sun times), e.g. motion switches the light only at night
- optional *Nur an den Tagen* (day and month, also over the turn of the year, e.g. 15. Nov – 6. Jan): outside the rule
  switches nothing on, switching off still works - two rules with the complementary days switch other lights
  e.g. at Christmas
- *Aktiv*: unchecked the rule is switched off but stays configured (a running off timer still ends)

## Shading of the blinds

Dialog *Zeitsteuerung* of a blind, tab *Beschattung* (the time ranges are in the tab *Zeiten*): while the sun shines on the window the blind moves
to the shading position and later back.

- position at shading [%]
- sun range: azimuth from - to [°] (direction the window faces ± about 50°) and minimal elevation [°],
  the current sun position is shown (*Sonne jetzt*)
- optional brightness sensor (lux) and outside temperature sensor, each with a threshold
- delays for shading / end [min] (against passing clouds)
- the blind only moves down (a lower blind stays), moves back only if it still stands at the shading
  position; moved by hand there's no shading for this blind until the next day; the time control has priority

Without a brightness sensor only the sun position and the temperature are checked.

## Dashboard

- the info dialog of a widget (click on its title) shows in the tab *Regeln* the time control, the rules of a
  sensor, the rules switching a light, a running off timer and the shading state
- long press on a dimmable light opens a brightness slider, on a color light the color wheel

[← Back to the overview](../README.md)
