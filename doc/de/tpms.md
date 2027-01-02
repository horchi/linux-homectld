[← Zurück zur Übersicht](README.md) | [English](../tpms.md)

<a id="tpms"></a>
<a id="tire-pressure-tpms"></a>
# Reifendruck (TPMS)

Druck, Temperatur und Batterie von Bluetooth-Ventilkappen (BLE) empfängt ein ESP32 (Sketch `tpms/`) und sendet sie per MQTT
an homectld (Sensortyp `TPMS`, zwei Sensoren pro Kappe: Druck und Temperatur, adressiert über die auf der Kappe
aufgedruckte ID). Der ESP32 hört nur passiv mit (keine Verbindung, kein Koppeln), die Kappen funktionieren gleichzeitig
weiter mit ihrer App.

Unterstützt werden Kappen, die zu Apps wie **LYTPMS / ITPMS (K)** passen (BLE-Herstellerdaten mit der Company-ID 172), z. B.

- WODHMIEY BLE-Ventilkappen, Batterie wechselbar - https://www.amazon.de/dp/B0GWH88YSV (getestet)
- Ventilkappen für dieselbe App, 0 - 6.8 bar, CR1632, Sätze mit 2 / 3 / 4 Stück - https://www.amazon.de/dp/B0DPMT9VKS (noch nicht getestet)

Achtung beim Kauf: Viele Sätze arbeiten mit 433 MHz statt Bluetooth, im Angebot muss Bluetooth / die App selbst genannt sein.

Bauen, Flashen (USB oder OTA), die Konfiguration (`wheels`, `learn`, ...) und das Datenformat sind in
[tpms/README.md](../../tpms/README.md) beschrieben.

[← Zurück zur Übersicht](README.md)
<!-- en: 089c045ccf59f4f57783b5db82efa4a85f79582c -->
