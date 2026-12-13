# Pasar un robot a la tabla de particiones de la 0.6.7 sin perder nada

La 0.6.7 cambia la tabla (`partitions_16m.csv`): ranuras de app de 0x540000, `assets` en
0xAA0000 y `lnvs` nueva en 0xFF0000. `nvs` (0x9000: WiFi, ajustes, recordatorios, hábitos, UUID),
`otadata`, `phy_init` y `batlog` no se mueven, así que basta con grabar por USB solo lo que cambia.
**Nunca** el `merged-binary.bin` entero: borra `nvs`.

| Qué | Dirección | De dónde |
|---|---|---|
| Tabla de particiones | 0x8000 (0x1000) | `merged-binary.bin` [0x8000, 0x9000) |
| App | 0x20000 | `xiaozhi.bin` |
| Recursos | 0xAA0000 | `merged-binary.bin` desde 0xAA0000 hasta el final |
| `otadata` | 0xD000 (0x2000) | borrar: arranca en `ota_0` |
| `lnvs` | 0xFF0000 (0x10000) | borrar: ahí había restos de los recursos viejos |

Pasos (esptool v5 del entorno de ESP-IDF; `COMx` el del robot):

1. Comprobar la placa (la app que lleva dice `latiddo-proto` o `latiddo-waveshare-154`) y hacer
   una copia completa: `esptool --chip esp32s3 --port COMx --baud 921600 --after no-reset
   read-flash 0x0 0x1000000 copia_16MB.bin` (unos 3 min). Con ella se puede volver a como estaba.
2. Borrar `otadata` y `lnvs`: `esptool ... --after no-reset erase-region 0xd000 0x2000` y
   `erase-region 0xff0000 0x10000`.
3. Grabar en una sola orden la tabla, la app y los recursos de la misma compilación:
   `esptool ... --after hard-reset write-flash 0x8000 tabla.bin 0x20000 xiaozhi.bin 0xaa0000 assets.bin`.
4. Al arrancar: `/api/status` dice la versión nueva y los ajustes, los recordatorios y los hábitos
   siguen ahí; el registro dice `ota_0` y que el WiFi conectó con la red de antes.

El cargador de arranque (0x0) no cambia. Un robot que se quede con la tabla vieja recibe
actualizaciones por WiFi mientras la app quepa en 0x4C0000 (`latiddo_ota` lo comprueba).
