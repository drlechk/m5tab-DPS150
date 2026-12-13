# WLAN-Scanner auf dem Tab5

Die [Bedienung](../README.md#wi-fi-and-web-control) ist im Handbuch beschrieben.
Der Kamera- und QR-Pfad wurde aus dem lokalen Projekt `m5tab-FilterLab`
übernommen und für die DPS-Oberfläche angepasst. Die Tab5-Kamera startet
ausschließlich über **QR-Code scannen**. Der Decoder und die um 90 Grad
gedrehte Vorschau verwenden denselben zentralen Ausschnitt. Bei einem
Treffer endet die Aufnahme. Das WLAN wird erst nach **Anwenden** gewechselt.

## Kamera und Decoder

- Basis: [offizielles M5Stack Tab5-Demo](https://github.com/m5stack/M5Tab5-UserDemo/blob/main/platforms/tab5/main/hal/components/hal_camera.cpp),
  Referenzstand `fe8aa051beb9385468f7e46b909e764169df3f7a`.
  Dessen SC202CS-Treiber bedient den als SC2356 bezeichneten Tab5-Sensor:
  24 MHz XCLK auf GPIO 36, Reset über P6 des Expanders an 0x43,
  1280 × 720 RAW8 über MIPI-CSI und RGB565 aus dem ISP.
- [Espressif esp_video 2.6.0](https://components.espressif.com/components/espressif/esp_video/versions/2.6.0):
  V4L2-Aufnahme, zwei Kamerapuffer, automatische Belichtungs-/Verstärkungsregelung.
  Abhängigkeiten sind im Manifest und Lockfile festgelegt.
  Die aus Espressifs `sc202cs_default.json` erzeugte Bildabstimmung wird über
  `CameraIpa.c` explizit eingebunden: Das vorgebaute IPA-Archiv exportiert
  ebenfalls die Profilsuche, dort jedoch mit einem Dummy-Profil. Ohne diese
  Korrektur kann die Kamera ohne automatische Belichtung, Weißabgleich und
  Gammakorrektur starten. Beim Start werden Profil und aktive Belichtungsregelung
  geprüft; ein fehlendes Profil wird als konkreter Kamerafehler angezeigt.
- [quirc](https://github.com/dlbeer/quirc), unverändert und unter ISC-Lizenz in
  `components/quirc`, Stand `f2e4271ae43a15d9263704e07bc86cba5697d74d`.
  Ein separater Worker wandelt den quadratischen RGB565-Ausschnitt mit
  2×2-Flächenmittelung in 360 × 360
  Graustufen um und dekodiert auch gedrehte bzw. gespiegelte Codes.
- WLAN-Nutzdaten folgen dem [ZXing-WIFI-Format](https://github.com/zxing/zxing/wiki/Barcode-Contents).
  Längenprüfung erfolgt nach dem Entschlüsseln der Escape-Zeichen; doppelte Felder,
  eingebettete Nullbytes und unvollständige Nutzdaten werden zurückgewiesen.

Der SCCB-Adapter nutzt für Sensorregister denselben M5Unified/M5GFX-I2C-Lock wie
Touch, Codec und Energieverwaltung. Dies ist erforderlich, weil M5GFX direkt auf
I2C-Register zugreift und nicht durch den separaten IDF-I2C-Lock geschützt wird.
`--wrap=sccb_new_i2c_io` ersetzt ausschließlich den Transport auf dem internen Bus;
der offizielle Sensor-, ISP- und Videotreiber bleibt unverändert. Der bereits
vorhandene I2C-Bus wird nicht neu initialisiert oder gelöscht.

Die Taktquelle für LEDC wird vor M5.begin ausgewählt. Der Scanner-Task
steuert P6 des ersten Expanders. Die Versorgung des DPS-USB-Anschlusses
liegt auf dem zweiten Expander. Die WLAN-Konfiguration läuft in einem
separaten Task, sodass der USB-Task und die Touch-Bedienung beim Warten
auf die Client-Adresse weiterarbeiten.
