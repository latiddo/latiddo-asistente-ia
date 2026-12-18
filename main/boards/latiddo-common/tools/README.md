# Herramientas de Latiddo

Scripts para generar o comprobar lo que lleva el firmware. No se ejecutan al compilar: sus
resultados (GIF, `.ogg`, `.c`) ya están en el repositorio.

## Firmware

- `cut_firmware.py`: corta la app y los recursos de un `merged-binary.bin`. Lee la tabla de
  particiones en 0x8000. Lo usa también la CI.
  `python cut_firmware.py merged-binary.bin --xiaozhi xiaozhi.bin --app app.bin --assets assets.bin`
- `make_wake_assets.py` (0.6.32): los recursos con la palabra «Hey Gigi», hechos a partir de los
  de la compilación («Latido»). La misma app vale para los dos: solo cambian `srmodels.bin` (el
  modelo WakeNet `wn9l_heygigi_tts3` en vez de MultiNet) e `index.json` (sin `multinet_model`). Lo
  usan `build_local.ps1` y la CI (`assets-heygigi.bin`), y `make_robot_release.py` lo publica.
  `python make_wake_assets.py --base build/generated_assets.bin --sdkconfig sdkconfig --esp-sr-models managed_components/espressif__esp-sr/model --out assets-heygigi.bin`

## Portal web

- `gen_portal.py`: comprime `../portal/index.html` y genera `../latiddo_portal_page.h`, que el
  firmware sirve en `/`. Hay que ejecutarlo tras cada cambio en la página. Es Python puro.
  `python gen_portal.py`
- Para ver la página sin robot, ábrela directamente en el navegador: con `file://` o `?demo` usa
  datos de ejemplo.

## Sonidos y corazón

Los dos generadores de sonido necesitan PyAV y numpy (`pip install av numpy`).

- `gen_alarm.py`: crea la alarma de temporizadores y recordatorios.
  `python gen_alarm.py ../../../assets/common/latiddo_alarm.ogg`
- `gen_focus_chime.py`: crea el aviso del Focus.
  `python gen_focus_chime.py ../../../assets/common/latiddo_focus.ogg`
- `gen_claude_images.py`: crea `latiddo_claude_images.c` (Pillow): la señal de advertencia de
  «Claude te necesita» y el guiño quieto de `winking.gif` para «Listo».
  `python gen_claude_images.py ../latiddo_claude_images.c`
- `gen_heart.py`: crea `latiddo_heart.c`, el corazón en RGB565. Es Python puro.
- `make_qr.py`: copia el generador de QR de LVGL 9.5 como `latiddo_qr.*`.

## Pantallas de información

- `gen_info_fonts.py`: crea `latiddo_font_pct_26.c` y `latiddo_font_bold_17.c` con Montserrat
  Bold (licencia OFL; la TTF viene con LVGL, en `tests/src/test_files/fonts/Montserrat-Bold.ttf`).
  Solo los caracteres que se ven; los dígitos con el mismo ancho, para que los números no
  bailen. Necesita Pillow.
  `python gen_info_fonts.py RUTA/Montserrat-Bold.ttf`
- `gen_claude_font.py`: crea `latiddo_font_claude_bold_60.c`, el «Claude» en negrita de
  «Claude te necesita»: Noto Sans Bold 60 px (licencia OFL), el doble que la Noto Sans 30 de
  «te necesita», como en el Pulse; solo las letras de «Claude». Necesita Pillow.
  `python gen_claude_font.py C:/Windows/Fonts/NotoSans-Bold.ttf`
- `gen_segment_clock.py`: crea `latiddo_font_segments_52.c`, el reloj de 7 segmentos de
  Inicio (0-9 y «:»). Diseño propio, sin fuentes de terceros; Python puro. Con `--png hoja.png`
  deja una hoja para verlo.
- `gen_weather_icons.py`: crea `latiddo_weather_icons.c`, los 9 iconos del tiempo (44×44,
  RGB565A8). Es Python puro. Con `--png hoja.png` deja además una hoja para verlos.
  `python make_qr.py RUTA_A_LVGL_9.5`

## Modo viaje

- `gen_flight_icons.py`: crea `latiddo_flight_icons.c`, el avión del modo viaje (22 y 40 px,
  RGB565A8, cian #7DF0FF). Dibujo propio; Python puro.
  `python gen_flight_icons.py ../latiddo_flight_icons.c [--png hoja.png]`

## Vistas previas de las pantallas (`ui-preview/`)

- `modes_screens.cc`: Hábitos (pantallas de información, avisos de cada tipo, celebraciones, cuenta
  atrás) y el modo viaje (franja, despegue, avisos, respiración, anclarme, turbulencia, aterrizaje). `python gen_faces.py && python build.py LVGL FUENTES
  modes_screens.cc`

## Caras (`caras/`)

Las caras se dibujan en SVG/CSS y se capturan con Edge sin ventana. Salen GIF de 240×240, con
fotogramas de 80 ms, una paleta fija y sin tramado.

- **Requisitos:** `pip install playwright pillow` y Microsoft Edge instalado.
- **Uso:** cada script recibe una carpeta de salida (`OUT`). Deja ahí los GIF y una subcarpeta
  `frames/` con los PNG. Los GIF buenos se copian a mano a `../emoji/`.

Scripts:

- `render_caras11.py OUT [nombre ...]`: las 11 caras: `neutral`, `happy`, `laughing`, `loving`,
  `winking`, `sad`, `surprised`, `thinking`, `angry`, `embarrassed` y `sleepy`. Las demás caras
  reutilizan su geometría y su paleta.
- `render_reposo4.py OUT [escena ...]`:
  - Las cuatro escenas de reposo, de una sola pasada: `idle_run`, `idle_hum`, `idle_search` e
    `idle_sleep`.
  - Además, `neutral_paleta_fija`, que es el `neutral.gif` actual.
  - `idle_sleep` acaba en `../emoji/sleepy.gif`.
- `render_aviso.py OUT`: `aviso.gif`, la cara de los recordatorios.
  `render_aviso_v1_interrogante.py` es la primera versión, con un interrogante; no se usa.
- `render_focus.py OUT [nombre ...]`: `focus.gif`, `descanso.gif` y `bloque_hecho.gif`.
- `render_gif.py OUT.gif [colores] [método]` y `render_neutral.py OUT.png`: la cara «Reposo»
  original, sacada de la web. Son los primeros métodos de captura.

Para revisar los resultados:

- `preview.py DIR`: hoja con las 11 caras.
- `check_sheet.py DIR OUT.png`: 8 fotogramas por GIF.
- `time_sheet.py DIR OUT.png`: muestras por tiempo.
- `measure.py DIR`: medidas de prueba.

## Pantallas (`ui-preview/`)

Compila `../latiddo_ui.cc` y `../latiddo_info_ui.cc` con LVGL 9.5 en el PC, sin placa: son los
mismos archivos que usa el firmware. Así se ven las pantallas de arranque, configuración WiFi,
activación y las de información (Inicio, Recordatorio, Claude) tal como salen en los 240×240.

Requisitos:

- `pip install ziglang`.
- Las fuentes de LVGL 9.5.
- Los archivos `font_noto_sans_basic_{16,20,30}_4.c` del componente `78/xiaozhi-fonts`.

Uso:

```
python build.py RUTA_A_LVGL_9.5 CARPETA_DE_FUENTES                     # preview.cc: arranque, WiFi, activación
python build.py RUTA_A_LVGL_9.5 CARPETA_DE_FUENTES wifi_screens.cc
python sheet_wifi.py wifi.png                                          # paso 1, paso 2 y «¡Conectado!», ×1 y ×2
python build.py RUTA_A_LVGL_9.5 CARPETA_DE_FUENTES strips.cc           # redibujo en franjas = redibujo completo
python build.py RUTA_A_LVGL_9.5 CARPETA_DE_FUENTES info_screens.cc     # info_*.png: Inicio, Recordatorio, Claude
python gen_faces.py                                                    # fotogramas de las caras (Pillow), solo para la vista
python build.py RUTA_A_LVGL_9.5 CARPETA_DE_FUENTES claude_notices.cc   # claude_*.png: te necesita, guiño, trabajando, punto
```

Lo que se genera (`obj/`, `.exe`, `.raw`, `.png`) no va al repositorio.
