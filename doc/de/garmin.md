[← Zurück zur Übersicht](README.md) | [English](../garmin.md)

<a id="garmin-activities"></a>
# Garmin Aktivitäten

Der Tab *Garmin* zeigt die Aktivitäten eines Garmin Connect Kontos (z. B. aufgezeichnet mit einer Fenix), gruppiert nach
der Art der Aktivität. Es gibt ihn, wenn die Anmeldung bei Garmin vorhanden ist (`/etc/homectld/garmin`).

- Installation und einmalige Anmeldung: siehe `garmin/README.md` (`garmin.py login`, geht mit und ohne
  Zwei-Faktor-Anmeldung, die Token gelten etwa ein Jahr)
- es wird nichts regelmäßig abgefragt - geholt werden die Aktivitäten nur mit dem Knopf *Abgleich mit Garmin*, der nach dem
  Zeitraum fragt (seit der letzten Aktivität, seit einem Datum oder alle). Datenmenge etwa 3-4 kB pro Aktivität, Tracks
  werden dabei nicht geladen
- gespeichert werden die Aktivitäten in der Tabelle `activities`, nicht als Sensoren und nicht in `samples`
- die Gruppen pro Art lassen sich einklappen und zeigen Anzahl, Gesamtdauer, Gesamtdistanz und die höchste Geschwindigkeit.
  Wassersport (Windsurfen, Kitesurfen, Segeln, ...) zeigt die Geschwindigkeit in Knoten, Laufen und Gehen als Pace
- *Details* zeigt die Werte der Aktivität. Die meisten speichert schon der Abgleich aus dem Listeneintrag
  (Geschwindigkeiten, Herzfrequenz, Kalorien, Höhenmeter, Training Effect, min. / max. Temperatur, ...) als vorläufige
  Version. *Details nachladen* holt den Rest von Garmin (min. Herzfrequenz, mittlere Temperatur), der Punkt in der Liste
  markiert die vollständig geladenen
- ein Klick auf eine Zeile öffnet die Details, der Stift einen Dialog zum Ändern der Art (z. B. für Aktivitäten, die mit dem
  falschen Profil aufgezeichnet wurden), des Namens und des Ortes bei Garmin, der Papierkorb löscht die Aktivität bei
  Garmin (nach Rückfrage). Beides braucht das Recht zum Steuern
- mehrere bearbeiten: Kästchen in den Zeilen (das im Kopf der Gruppe wählt die ganze Gruppe, ein Klick mit Shift oder Strg
  alle Zeilen von der zuletzt angeklickten bis zu dieser), *Auswahl bearbeiten* ändert Art, Name und/oder Ort aller
  gewählten Aktivitäten, leere Felder bleiben, wie sie sind. Garmin kennt keine Sammeländerung, garmin.py sendet eine
  Anfrage pro Aktivität mit allen geänderten Feldern (je etwa 1 s)
- Filter: Art, Zeitraum, Name und Ort (Name / Ort sind reguläre Ausdrücke, das Feld für den Ort schlägt die bekannten Orte
  vor). Ein Klick auf einen Spaltenkopf sortiert die Listen (nochmal: umgekehrt)
- *Track* in den Details lädt den GPS-Track, von Garmin vereinfacht auf 1000 Punkte oder mindestens einen Punkt pro 15
  Sekunden, und zeigt ihn auf einer Karte, eingefärbt nach der Geschwindigkeit. Zeigt man auf einen Abschnitt, erscheinen
  Geschwindigkeit, Uhrzeit und Höhe. Details und Tracks werden in den Tabellen `activities` / `activitytracks`
  aufbewahrt, *Neu laden* holt sie erneut
- Prüfung der Distanz: Bei manchen Wassersport-Einheiten zählt die Uhr (fast) keine Distanz, obwohl der GPS-Track
  vollständig ist (z. B. 6 m bei 35 Minuten Windsurfen). Wird ein Track geladen, speichert homectld seine Länge (Summe der
  Abschnitte) in `activities.trackdistance`. Weicht die Distanz von Garmin um mehr als die eingestellten Prozent ab
  (*Distanz aus dem Track ab Abweichung*, Vorgabe 50 %, 0 = aus), zeigen die Liste, die Summen der Gruppen und die Details
  die Distanz des Tracks (kursiv, die Details zeigen beide Werte). Der Abgleich der Liste lädt keine Tracks, die Prüfung
  gilt also nur für Aktivitäten mit geladenem Track
- *Karte*: Weltkarte mit den Startpositionen der Aktivitäten als Punkte, eingefärbt nach der Art (die Legende filtert nach
  der Art), ein Klick auf einen Punkt öffnet den Track. Die Filter für Zeitraum, Name und Ort gelten auch hier
- die Karten haben einen Knopf *Zentrieren*, der die ganze Strecke / alle Punkte ins Bild holt

[← Zurück zur Übersicht](README.md)
<!-- en: 4af87eb042b24b772fccc18cda37eb09fc18f5c3 -->
