[← Zurück zur Übersicht](README.md) | [English](../windy.md)

# Windy App

<a id="available-widgets-sensor-modes"></a>
## 📊 Verfügbare Widgets / Sensoren

Die Wetter-Widgets entstehen aus den Daten, die der Daemon liefert. Je nach Konfiguration und Hardware gibt es zwei
verschiedene Sensoren:

* **Windy App by Spot ID**
  Dieses Widget zeigt die Wind- und Wettervorhersage für den fest eingestellten Lieblings-Spot zum Windsurfen.
  Es verwendet die `Windy Spot ID` aus der Konfiguration und lädt immer diesen Spot, ideal für den Blick auf den Home-Spot.

* **Windy App by Spot GPS**
  Dieses Widget richtet sich nach der aktuellen Position. Ist ein GPS-Empfänger angeschlossen und aktiv (z. B. unterwegs im
  Wohnmobil), sucht es mit den aktuellen Koordinaten den nächsten Windsurf-Spot aus der Datenbank von Windy.app und zeigt ihn.

<a id="how-to-get-your-windy-app-api-key"></a>
## 🛠️ So kommt man an den API Key von Windy.app

Die Wetter-Widgets brauchen eine kostenlose Application ID von **Windy.app**. Ein Entwicklerkonto ist nicht nötig, die ID
wird direkt auf der Webseite erzeugt.

<a id="method-1-using-any-windsurf-weather-spot-fastest"></a>
### Weg 1: über einen beliebigen Windsurf- / Wetter-Spot (am schnellsten)
1. Die Seite eines beliebigen Spots auf [Windy.app](https://windy.app) öffnen (z. B. den [Spot Gialova Navarino](https://windy.app)).
2. Nach unten scrollen bis zum Abschnitt **"Live wind map. Install on your site."** oder **"Weather widget"**.
3. Dort steht der erzeugte HTML-Code, er sieht so aus:
   ```html
   <div data-windywidget="forecast" data-thememode="white" data-spotid="444217" data-appid="e6865e0c4a1713e956bd11fc0b5fec63"></div>
   ```
<a id="method-2-via-the-official-widget-generator"></a>
### Weg 2: über den offiziellen Widget-Generator
1. Den [Widget-Generator von Windy.app](https://windy.app) öffnen.
2. Das gewünschte Layout des Widgets wählen.
3. Den Knopf zum Erzeugen des HTML-Codes drücken.
4. Aus dem erzeugten Code die Hex-Zeichenfolge im Feld `data-appid` entnehmen.

Diese ID kopieren und in die Konfiguration einfügen (Setup -> Konfiguration -> WEB Interface -> Windy App ID).
> ⚠️ **Hinweis zum Präfix `widgets_`:** Setzt die Oberfläche das `widgets_` selbst vor den Schlüssel, gehört in die Konfiguration nur der reine Schlüssel mit 32 Zeichen. Das Präfix `widgets_` dann nicht selbst angeben.

<a id="how-to-find-a-specific-windsurf-spot-id"></a>
## Die ID eines bestimmten Windsurf-Spots finden
Soll das Widget immer einen bestimmten Lieblings-Spot laden, wird dessen eindeutige Spot ID angegeben:

1. Im Browser [Windy.app](https://windy.app) öffnen.
2. Mit der Suche den Spot finden (z. B. "Gialova Navarino").
3. Auf die URL in der Adresszeile des Browsers schauen, sie sieht so aus:
   `https://windy.app/.../spot/444217/...`
4. Die Zahl direkt nach `/spot/` ist die Spot ID, in diesem Beispiel **444217**.

Diese Zahl kopieren und in die Konfiguration einfügen (Setup -> Konfiguration -> WEB Interface -> Windy App Spot ID).
Jede dort gespeicherte Spot ID wird gemerkt und im Eingabefeld mit dem Namen des Spots vorgeschlagen (die Setup-Seite fragt
Windy danach), ein früher verwendeter Spot lässt sich also über den Namen auswählen. Der Papierkorb vergisst den
eingegebenen Wert. Windy bietet keine Suche eines Spots über den Namen an, angenommen wird nur die ID.

[← Zurück zur Übersicht](README.md)
<!-- en: 804f8304bd71477218becc6f9044c3d11945222b -->
