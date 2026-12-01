# Govee H601E -> ESPHome

ESPHome-Firmware für die **Govee H601E (Recessed Downlight 2)** mit Funkmodul
`H1008_ESP8685H4_V1.1` (ESP8685 = ESP32-C3, 4 MB Flash).

- Hauptlicht: RGB + Kaltweiß + Warmweiß, 16 Bit je Kanal
- Außenring: 26 adressierbare RGB-LEDs inkl. ESPHome-Effekte
- Komplett lokal, keine Cloud, kein Matter
- Werksreset durch 5× schnelles Aus-/Einschalten

---

## Hardware

| Bauteil | Funktion |
|---|---|
| ESP8685 (Modul H1008) | Steuerung |
| U3, U4 – SM18635E (Sunmoon) | LED-Treiber Hauptlicht, je 5 Kanäle, 16 Bit, Eindraht-Protokoll |
| U5 (ohne Beschriftung) | Nebencontroller an SDA/SCL, von der Firmware nicht benutzt |
| Q1/Q2 | Schalter für die LED-Versorgung (+30 V) |
| CN1 | +30 V vom externen Netzteil |
| CN2 | Flachbandkabel zum Außenring |

### GPIO-Belegung

| GPIO | Funktion |
|---|---|
| GPIO1 | Daten Hauptlicht (U3 → U4) |
| GPIO5 | LED-Versorgung ein (HIGH) |
| GPIO9 | BOOT (Pad `A0`) – nur zum Flashen |
| GPIO10 | Daten Außenring |
| GPIO18/19 | vermutlich SDA/SCL zu U5 (von der Firmware nicht benutzt) |
| GPIO20/21 | UART RX/TX (Pads `RX`/`TX`) |

### Modul-Pads (Antenne oben)

```
     L      R
1 - A0     SCL → U5 Pin 4
2 - X3     SDA → U5 Pin 2
3 - X2     Ring (GPIO10)
4 - ?      ?
5 - ?      TX
6 - ?      RX
7 - X1     ?
8 - 3V3    GND
```
X1–X3 führen zu Transistoren (u. a. LED-Versorgung GPIO5).

---

## Umbau

### Öffnen

![Clip Removal](https://github.com/DarthDestroyer/govee-h601e-2-esphome/blob/main/images/remove_clips.jpg)

1. Federbügel entfernen: kleines Metallteil mittig innen in den Federhalter stecken und nach unten drücken, bis sich der Bügel lösen lässt.
2. Gehäuse öffnen (4 Schrauben).
3. Kleber an den 2 Steckverbindern entfernen (Ring-Flachbandkabel, Antenne).
4. Platine ausbauen.

### Verkabelung (USB-TTL-Adapter, **3,3 V!**)

![Closeup](https://github.com/DarthDestroyer/govee-h601e-2-esphome/blob/main/images/close_up1.jpg)
![Closeup](https://github.com/DarthDestroyer/govee-h601e-2-esphome/blob/main/images/close_up2.jpg)
![Closeup](https://github.com/DarthDestroyer/govee-h601e-2-esphome/blob/main/images/close_up3.jpg)
![Closeup](https://github.com/DarthDestroyer/govee-h601e-2-esphome/blob/main/images/close_up4.jpg)

| Platine | Adapter |
|---|---|
| 3V3 | 3V3 |
| GND | GND |
| TX | RX |
| RX | TX |

Zum Flashen **A0 beim Einstecken des Adapters auf GND** halten (Download-Modus).

> Platine dabei **nicht** am Netzteil betreiben.

### Vorbereitung

```
pip install esptool
```

### Backup (pro Lampe – Matter-Schlüssel sind gerätespezifisch!)

```
esptool --chip esp32c3 --port COM4 read_flash 0 0x400000 govee_h601e_<nr>_backup.bin
```

### Erstes Flashen

ESPHome erkennt den Chip als `ESP8685` und verweigert den Web-Flash.
Darum das erste Image mit esptool schreiben:

1. ESPHome → Gerät → *Install* → *Manual download* → *Factory format*
2. Flashen:
   ```
   esptool --chip esp32c3 --port COM4 write_flash 0x0 govee-h601e.factory.bin
   ```

Danach laufen alle Updates per OTA.

### Zurück zur Original-Firmware

```
esptool --chip esp32c3 --port COM4 write_flash 0x0 govee_h601e_<nr>_backup.bin
```
Nur das **eigene** Backup der jeweiligen Lampe verwenden.

---

## Installation in ESPHome

Ordnerstruktur:
```
esphome/
├── govee-h601e.yaml
└── components/
    └── govee/
        └── h601e/
            ├── __init__.py
            ├── light.py
            ├── govee_h601e.h
            ├── govee_h601e.cpp
            └── h601e_encoder.h
```

### Konfiguration

```yaml
external_components:
  - source:
      type: local
      path: components/govee
    components: [h601e]

logger:
  hardware_uart: UART0

h601e:
  # alle Angaben optional (Standardwerte)
  main_pin: GPIO1
  ring_pin: GPIO10
  power_pin: GPIO5
  # current:            # 6-Bit-Stromregister 0–63, Govee-Werte:
  #   red: 18
  #   green: 18
  #   blue: 18
  #   white_1: 25
  #   white_2: 25
  # diagnostic:         # optionaler Text-Sensor zur Fehlersuche
  #   name: "Diagnose"

light:
  - platform: h601e
    type: main
    id: main_light
    name: "Hauptlicht"
    cold_white_color_temperature: 6500 K
    warm_white_color_temperature: 2700 K
    # white_1_is_cold: false   # nur ändern, falls Kalt/Warm vertauscht

  - platform: h601e
    type: ring
    id: ring_light
    name: "Außenring"
    effects:
      - addressable_rainbow:
      - addressable_color_wipe:
      - addressable_scan:
      - addressable_twinkle:
```

Die vollständige Beispiel-Datei ist `govee-h601e.yaml`.

**Nicht** zusätzlich verwenden: `esp32_rmt_led_strip`, `power_supply` oder GPIO-Schalter
auf GPIO1/5/10 – diese Pins steuert die Komponente selbst.

### Werksreset per Lichtschalter

```yaml
factory_reset:
  resets_required: 5
  max_delay: 10s
```

Lampe **5× aus- und wieder einschalten**, jeweils innerhalb von 10 s.
Der Ring blinkt bei jedem Einschalten zur Bestätigung (siehe `on_increment` in der Beispiel-Datei).
Danach startet die Lampe im Werkszustand mit eigenem WLAN-Hotspot.

---

## Fehlersuche

| Symptom | Ursache / Lösung |
|---|---|
| Kalt- und Warmweiß vertauscht | `white_1_is_cold: true` setzen |
| Hauptlicht dunkel, Ring geht | Diagnose-Sensor aktivieren; `SPI ESP_OK` und `Power ON` prüfen |
| Web-Flash meldet falschen Chip | Erstes Flashen mit esptool (siehe oben) |
| GPIO-Testschalter zeigen keine Reaktion | Normal: Beide Lichter brauchen Datenprotokolle, kein PWM |
