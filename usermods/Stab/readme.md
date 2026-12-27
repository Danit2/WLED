# Usermod Stab

Anzeige und Bedienung für den LED-Majorettenstab mit eigener Platine (ESP32-S3-MINI-1U-N8, ab Schaltplan 1.0).

| Situation | Anzeige |
|---|---|
| Einschalten | Akkustand als Balken über den ganzen Stab, danach schwaches Warteleuchten an beiden Enden |
| Kurz tippen | Akkustand, nicht während einer Show |
| Nach einer Sequenz | Stab bleibt dunkel, das Warteleuchten kommt erst nach einigen Minuten zurück |
| 1,5 s halten | Licht zieht sich zum Taster zurück, danach schaltet der Anzeige-Chip die 5 V ab |
| Schwacher Akku | Helle Bilder werden begrenzt, damit die Zellen nicht überlastet werden |

## Bauen

`custom_usermods = FSEQ sd_card Stab`. In diesem Branch ist das bei `esp32s3dev_8MB_opi`, `esp32s3dev_8MB_qspi` und `esp32s3dev_8MB_none` schon eingetragen. Für die eigene Platine gilt `esp32s3dev_8MB_none` (kein PSRAM).

Den Battery-Usermod nicht dazunehmen, er braucht denselben Pin.

## Andere Boards

Beim Start prüft der Usermod, ob die Stab-Platine da ist: Am Taster-Pin muss ein festes Signal liegen und am Akku-Pin die halbe Akkuspannung. Fehlt eines davon oder ist ein Pin schon belegt, gibt er die Pins frei und tut nichts. Auf der Info-Seite steht dann „keine Stab-Platine erkannt“.

## Pins

| Pin | Signal |
|---|---|
| GPIO1 | halbe Akkuspannung (470k / 470k) |
| GPIO2 | EN_LINK über Schmitt-Trigger, ohne internen Pull-Widerstand |

Der Anzeige-Chip meldet den Taster mit kurzen Low-Pulsen von 0,2 ms: ein Puls = tippen, zwei Pulse = Stab geht aus.

## Einstellungen

| Name | Vorgabe | Bedeutung |
|---|---|---|
| akku-pin / taster-pin | 1 / 2 | -1 = nicht vorhanden |
| korrektur-mv | 0 | Abgleich der Spannung mit dem Multimeter |
| orange-unter / rot-unter | 60 / 25 % | Farben von Balken und Warteleuchten |
| balken-dauer / balken-helligkeit | 3 s / 15 % | höchstens 30 % |
| warteleuchten / warte-helligkeit | ein / 3 % | höchstens 10 % |
| warten-zurueck-nach | 10 min | nach der letzten Sequenz, 0 = nie |
| taster-am-ende | ja | aus, falls der Balken am falschen Ende beginnt |
| dimmen-ab-mv | 3400 | Akkuspannung unter Last, 0 = nie dimmen |
