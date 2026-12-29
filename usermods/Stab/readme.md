# Usermod Stab

Anzeige und Bedienung für den LED-Majorettenstab mit eigener Platine (ESP32-S3-MINI-1U-N8, ab Schaltplan 1.2). Auf den bisherigen Stäben ohne diese Platine zeigt er nur das Warteleuchten mit dem WLAN-Licht.

| Situation | Anzeige |
|---|---|
| Einschalten | Jede Hälfte zeigt den Akku in ihrem Kopf, vom Ende zur Mitte. Danach schwaches Warteleuchten an beiden Enden |
| Kein WLAN | Beide Enden blinken blau. Verbunden leuchten sie ruhig weiss. Ist einer der beiden Akkus schwach, beides in Rot |
| Kurz tippen | Akkustand, nicht während einer Show. Auf der dunklen Bühne blinken danach die Enden 3 s, falls das WLAN fehlt |
| Nach einer Sequenz | Stab bleibt dunkel, das Warteleuchten kommt erst nach einigen Minuten zurück |
| 1,5 s halten | Licht zieht sich zum Taster zurück, danach schaltet der Anzeige-Chip die 5 V ab |
| Schwacher Akku | Helle Bilder werden begrenzt, damit die Zellen nicht überlastet werden. Der schwächere Akku bestimmt für den ganzen Stab |

## Zwei Akkus

Ab Schaltplan 1.2 sind die Akkus in den beiden Köpfen nicht mehr verbunden. Den Akku im USB-Kopf misst der ESP selbst. Den Akku im Taster-Kopf misst der Anzeige-Chip dort und meldet ihn über EN_LINK, in den ersten 10 s jede Sekunde, danach alle 5 s und nach jedem Tippen.

Bis zur ersten Meldung bleibt die Hälfte beim Taster schwach weiss. Bleiben die Meldungen 20 s aus, richtet sich das Dimmen nur noch nach dem Akku im USB-Kopf und die Show läuft weiter. Die Info-Seite zeigt beide Werte. Der Balken und die Prozentwerte folgen nur ausserhalb einer Show, weil die Spannung unter Last einbricht.

## Bauen

`custom_usermods = FSEQ sd_card Stab`. In diesem Branch ist das bei `esp32s3dev_8MB_opi`, `esp32s3dev_8MB_qspi` und `esp32s3dev_8MB_none` schon eingetragen. Für die eigene Platine gilt `esp32s3dev_8MB_none` (kein PSRAM).

Den Battery-Usermod nicht dazunehmen, er braucht denselben Pin.

## Bisherige Stäbe und andere Boards

Beim Start prüft der Usermod, ob die Stab-Platine da ist: Am Taster-Pin muss ein festes Signal liegen und am Akku-Pin die halbe Akkuspannung. Fehlt eines davon oder ist ein Pin schon belegt, zum Beispiel durch LEDs, gibt er die Pins frei.

Dann läuft nur das Warteleuchten mit dem WLAN-Licht, ohne Akkustand und ohne Taster. Es benutzt die ersten 3 und die letzten 3 LEDs in WLED. Nach einer Sequenz bleibt der Stab auch hier dunkel. Auf der Info-Seite steht „keine Stab-Platine, nur WLAN-Licht“.

Wer das nicht will, schaltet `wlan-licht` oder den ganzen Usermod aus. An Matrix-Panels und PWM-Lampen tut er nichts.

## WLAN-Licht

Aussetzer unter 5 s werden ignoriert. Während einer Show und auf der dunklen Bühne blinkt es nie von selbst. Das Licht zeigt nur die Verbindung zum WLAN, nicht ob FPP den Stab erreicht.

## Pins

| Pin | Signal |
|---|---|
| GPIO1 | halbe Akkuspannung (470k / 470k) |
| GPIO2 | EN_LINK über Schmitt-Trigger, ohne internen Pull-Widerstand |

Der Anzeige-Chip meldet den Taster mit kurzen Low-Pulsen von 0,2 ms: ein Puls = tippen, zwei Pulse = Stab geht aus. Die Akkuspannung im Taster-Kopf sind zwei längere Pulse: 0,5 ms als Mass, 2 ms Pause, dann 0,5 bis 1,2 ms für 2,8 bis 4,2 V. Es zählt nur das Verhältnis der beiden.

## Einstellungen

| Name | Vorgabe | Bedeutung |
|---|---|---|
| akku-pin / taster-pin | 1 / 2 | -1 = nicht vorhanden |
| korrektur-mv | 0 | Abgleich der Spannung im USB-Kopf mit dem Multimeter |
| orange-unter / rot-unter | 60 / 25 % | Farben von Balken und Warteleuchten |
| balken-dauer / balken-helligkeit | 3 s / 15 % | höchstens 30 % |
| warteleuchten / warte-helligkeit | ein / 3 % | höchstens 10 %, beim Blinken doppelt so hell |
| wlan-licht | ein | Enden blinken, solange das WLAN fehlt |
| warten-zurueck-nach | 10 min | nach der letzten Sequenz, 0 = nie |
| taster-am-ende | ja | aus, falls die beiden Hälften vertauscht sind |
| dimmen-ab-mv | 3400 | Spannung des schwächeren Akkus unter Last, 0 = nie dimmen |
