# Latiddo · firmware del compañero de escritorio con IA

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/banner-oscuro.png">
  <img alt="Latiddo · Un compañero que late." src="docs/banner-claro.png" width="100%">
</picture>

[![versión 0.6.32](https://img.shields.io/badge/versi%C3%B3n-v0.6.32-FFB000?labelColor=0c0e1a)](https://releases.latiddo.com/robot/latiddo-waveshare-154/latest.json)
[![licencia PolyForm NC 1.0.0](https://img.shields.io/badge/licencia-PolyForm%20NC%201.0.0-E69500?labelColor=0c0e1a)](LICENSE)
[![placas: Waveshare 1.54 · DIY ESP32-S3](https://img.shields.io/badge/placas-Waveshare%201.54%20%C2%B7%20DIY%20ESP32--S3-7df0ff?labelColor=0c0e1a)](#placas)
[![secretos: gitleaks](https://img.shields.io/badge/secretos-gitleaks-a59b88?labelColor=0c0e1a)](.github/workflows/gitleaks.yml)

[English](README.en.md)

**Compañero de escritorio con IA · en beta.** Latiddo te escucha, te contesta en español y reacciona con
su corazón. Ya está en beta: móntalo tú con una guía gratis o usa una placa Waveshare, e instala el
firmware desde el navegador.

**Índice:** [Qué hace](#qué-hace) · [Cómo instalarlo](#cómo-instalarlo) · [Placas](#placas) ·
[Qué datos envía](#qué-datos-envía-y-a-dónde) · [Primera configuración](#primera-configuración) ·
[Home Assistant](#home-assistant-preguntar-el-estado) · [Compilar](#compilar) · [Grabar](#grabar) ·
[Licencia](#licencia) · [Relacionados](#relacionados)

## Qué hace

<img src="docs/cara.gif" width="108" height="108" align="right" alt="Una de las caras de Latiddo, contenta">

- 💛 **Te acompaña.** 11 caras y vida propia, charla y voz en español, y se despierta con «Latido» o «Hey Gigi».
- 🎯 **Te ayuda a concentrarte.** Focus con música, recordatorios y hábitos, alarmas y respiración guiada.
- 📋 **Tu día, a mano.** Lista de la compra, el tiempo, avisos en Telegram, chat escrito con la IA, pantallas de
  información y el estado de Claude Code.
- 🔎 **Sabe y busca.** Búsqueda en internet: pregúntale lo que sea y te dice de dónde sale.
- ✏️ **Explica dibujando.** Cuando te explica algo visual (geometría, fracciones, datos, pasos o fechas), lo
  dibuja en la pantalla mientras habla.
- 🏠 **Controla tu casa.** Home Assistant por voz: luces, enchufes y más.
- 🔒 **Tuyo y privado.** Tu propio servidor, funciona sin apps, se instala desde el navegador, se actualiza
  por WiFi, y batería y ahorro de energía.

## Cómo instalarlo

La forma fácil es el **instalador web de latiddo.com**: se instala desde el navegador, en la placa DIY o en
la Waveshare.

**→ [latiddo.com/portal-center/#robot](https://latiddo.com/portal-center/#robot)**

La guía para montar la DIY está en [latiddo.com/arma/](https://latiddo.com/arma/). Si prefieres compilarlo
tú, sigue en [Compilar](#compilar).

## Este repositorio

Este repositorio es el código del firmware de la versión **0.6.32**: el mismo de los binarios publicados,
con **cambios solo cosméticos**. Se han quitado nombres y datos de prueba personales (MAC, IP, BSSID,
rutas) y se han cambiado las cabeceras de copyright; la lógica no se ha tocado. Por eso **los binarios
que compiles no serán idénticos byte a byte a los publicados**. Además, la compilación incrusta la fecha,
la hora y el commit, así que tampoco sale el mismo binario dos veces.

> [!NOTE]
> De momento **no aceptamos contribuciones** (pull requests). Si encuentras un fallo, escríbenos a
> hola@latiddo.com.

## Placas

| Placa | Carpeta | Hardware |
|---|---|---|
| Waveshare ESP32-S3-LCD-1.54 (sin táctil; el código parte de la variante Touch de xiaozhi-esp32) | `main/boards/latiddo-waveshare-154/` | ESP32-S3, 16 MB de flash, pantalla de 1,54″ 240×240, micrófono y altavoz. Batería opcional, con conector MX1.25. Es copia de la placa `waveshare/esp32-s3-touch-lcd-1.54` de xiaozhi-esp32 con su propio nombre; Latiddo no usa el táctil |
| Latiddo DIY (`latiddo-proto`) | `main/boards/latiddo-proto/` | ESP32-S3 N16R8 (16 MB de flash, 8 MB de PSRAM OPI), pantalla ST7789 240×240 de 7 pines, micrófono INMP441 y amplificador MAX98357A. Pines en su `README.md` |

Lo común a las dos placas (pantallas, caras, portal web, Focus, alarmas…) está en
`main/boards/latiddo-common/`.

## Qué datos envía y a dónde

Criterio: ☁️ si el aparato se conecta a un servidor de internet; 🏠 si la conexión no sale de tu red
local; ☁️/🏠 si depende del servidor que configures.

| A dónde | Cuándo | Qué |
|---|---|---|
| ☁️/🏠 Servidor de voz e IA: por defecto el de xiaozhi.me (activación por `api.tenclass.net`, el valor de serie de xiaozhi-esp32). Puedes poner tu propio servidor en el portal | Al arrancar (comprobación de activación) y cada vez que hablas con él | Lo de serie de xiaozhi-esp32. Al arrancar, un POST con la MAC, un UUID del aparato y datos del sistema: chip, memoria, particiones, versión, placa, **nombre de tu red WiFi (SSID)**, señal, canal e **IP local**. Cada vez que detecta «Latido», hasta **2 segundos de audio del micrófono anteriores a la detección, con la propia palabra** (en Opus); después, el audio de la conversación hasta que acaba, y las herramientas (MCP) que el servidor le pide usar |
| ☁️ `releases.latiddo.com` | Al comprobar si hay actualizaciones | Una petición GET de `latest.json` (y del binario si actualizas), sin identificadores del aparato |
| 🏠 El DNS de tu red (consulta por `releases.latiddo.com`) | Solo si usas tu propio servidor y su nombre no se resuelve, una vez por intento de conexión | Una consulta DNS, para saber si falla el nombre de tu servidor o si la red no tiene internet («No encuentro mi servidor»). No se conecta a latiddo.com ni le envía nada |
| ☁️ `latiddo.com/api/fallo` | Solo si mandas «Contar un fallo» desde el portal | Tu texto, la placa, la versión, la versión exacta del código (commit) y un identificador derivado de la MAC (16 hex de un SHA-256): seudónimo, no anónimo. Se puede reconstruir la MAC por fuerza bruta, porque las MAC de Espressif empiezan por un prefijo conocido; la MAC en sí no se envía. Con «datos técnicos», además el motivo del último arranque, el tiempo encendido, la memoria libre, la señal WiFi en dBm y los códigos de los últimos eventos. Nunca la red, la IP, contraseñas ni tus textos |
| ☁️ `api.open-meteo.com` y `geocoding-api.open-meteo.com` | Para el tiempo | La ciudad o las coordenadas que configures |
| ☁️ `pool.ntp.org` | Al conectarse | Una petición de hora (SNTP) |
| ☁️ `api.telegram.org` | Solo si configuras Telegram | Los mensajes de tu bot, con tu token |
| ☁️ `api.tavily.com` o `api.exa.ai` | Solo si activas la búsqueda web con tu clave | Lo que pides buscar |
| ☁️/🏠 Home Assistant, en tu red, o por internet si usas una dirección https externa (por ejemplo, Nabu Casa) | Solo si lo configuras | Las órdenes y consultas que le hagas |
| ☁️ La emisora que elijas | Solo si pones música en Focus | Una petición de la emisión |

> [!WARNING]
> El portal (`http://latiddo-xxxx.local`) y la API que usan el puente y el Pulse están **en tu red local**.
> No los expongas a Internet.

## Seguridad

> [!IMPORTANT]
> Si encuentras una vulnerabilidad, escríbenos a **hola@latiddo.com** y no abras una incidencia pública.
> Más detalles en [SECURITY.md](SECURITY.md).

## Primera configuración

Sin WiFi configurada, Latiddo crea una red abierta `Latiddo-XXXX` (XXXX son los dos últimos bytes de su
MAC) y enseña en la pantalla un QR para unirte a ella. Desde esa red, la página para elegir tu WiFi está
en `http://192.168.4.1`: prueba la red antes de guardarla y, si no conecta, dice por qué (contraseña
incorrecta, red no encontrada o sin respuesta). Ya en la red de casa, el portal está en `http://latiddo-xxxx.local` (el mismo
sufijo, en minúsculas), en `http://latiddo.local` si ningún otro aparato usa ese nombre, y en su IP, que
Latiddo enseña en la pantalla con un QR si le pides su página.

Los binarios oficiales de cada versión están en `https://releases.latiddo.com/robot/<placa>/`, con su
`LICENSES.txt`. Desde ahí se actualiza Latiddo él solo. Si una versión nueva no llega a arrancar bien (audio y
pantalla en marcha durante un minuto), en el siguiente reinicio vuelve sola a la anterior.

Latiddo dibuja por su cuenta cuando ayuda. Si ves que no lo hace con tu IA, añade esta frase al rol (en la
consola de xiaozhi.me o en la configuración de tu servidor):

> «Cuando expliques algo visual (geometría, fracciones, comparar datos, pasos o fechas), usa self.screen.draw mientras hablas.»

## Home Assistant: preguntar el estado

Con las frases de serie, Assist (el asistente de Home Assistant) no entendía preguntas como «¿está
encendida la luz del arbolito?», y Latiddo contestaba que no lo sabía. Para que las entienda, copia
`extras/home-assistant/custom_sentences/es/estado.yaml` a `/homeassistant/custom_sentences/es/estado.yaml`
(crea las carpetas si no existen) y reinicia Home Assistant. Por ejemplo:

- «¿Está encendida la luz del salón?» → «Sí» o «No».
- «Estado del enchufe X» → «X está encendido».

Solo funciona con dispositivos expuestos a Assist, y el nombre que digas tiene que coincidir con el del
dispositivo (o con uno de sus alias).

## Compilar

Versiones exactas de la 0.6.32:

| Pieza | Versión |
|---|---|
| ESP-IDF | `v6.1.1-568-gc43d665a96c` (rama `release/v6.1`) |
| Imagen Docker con esa versión | `espressif/idf:release-v6.1@sha256:4d57a2457abd207dfe10f98bf092f21634d3e87d9395d3209e3696a188590892` |
| Componentes (ESP-SR 2.4.7, LVGL 9.5.0 y el resto) | `main/boards/latiddo-common/tools/pinned-dependencies.lock` |
| Idioma y palabra de activación | `es-ES`, palabra propia «Latido» (MultiNet `mn7_en`, frases en el `config.json` de cada placa) o «Hey Gigi» (WakeNet `wn9l_heygigi`, el mismo programa con otro paquete de recursos) |

Con Docker (Linux, macOS o Windows con WSL), desde la raíz del repositorio:

```sh
cp main/boards/latiddo-common/tools/pinned-dependencies.lock dependencies.lock
docker run --rm -v "$PWD":/project -w /project \
  espressif/idf:release-v6.1@sha256:4d57a2457abd207dfe10f98bf092f21634d3e87d9395d3209e3696a188590892 \
  bash -c '. "$IDF_PATH/export.sh" && python scripts/build.py latiddo-waveshare-154 --language es-ES --wake-word custom'
```

Para la DIY, cambia `latiddo-waveshare-154` por `latiddo-proto`. Salen dos archivos en `build/`:
`merged-binary.bin` (toda la flash) y `xiaozhi.bin` (solo la aplicación). El paquete de recursos con
«Hey Gigi» lo hace `main/boards/latiddo-common/tools/make_wake_assets.py` a partir de los de «Latido»
(`build_local.ps1` y el workflow ya lo hacen: `assets-heygigi.bin`, para `0xaa0000`).

En Windows sin Docker, `main/boards/latiddo-common/tools/build_local.ps1` hace lo mismo que la CI:
pasa las pruebas del PC, usa el lock de componentes, regenera el portal y compila. Las rutas se le pasan
con `-IdfPath`, `-WorkDir`, `-OutDir` y `-Python`, o con las variables `LATIDDO_IDF`, `LATIDDO_WORK`,
`LATIDDO_OUT` y `LATIDDO_PYTHON`. Las instrucciones están al principio del script.

El workflow `.github/workflows/latiddo.yml` compila las dos placas en GitHub Actions. Solo se lanza a mano
(`workflow_dispatch`).

## Grabar

Con [esptool](https://github.com/espressif/esptool) y la placa por USB (`PUERTO` es el puerto serie,
`COM5` o `/dev/ttyACM0`, por ejemplo):

```sh
# Primera vez: toda la flash. Borra la configuración guardada (WiFi, recordatorios, hábitos).
esptool --chip esp32s3 -p PUERTO -b 460800 write-flash 0x0 build/merged-binary.bin

# Solo la aplicación: conserva la configuración, pero no actualiza la partición de recursos.
esptool --chip esp32s3 -p PUERTO -b 460800 write-flash 0x20000 build/xiaozhi.bin
```

Es la sintaxis de esptool 5 (`esptool` sin `.py` y `write-flash` con guion). La tabla de particiones
está en `main/boards/latiddo-common/partitions_16m.csv`.

> [!TIP]
> Si la Waveshare no responde a esptool, prueba a añadir `--no-stub`.

## Pruebas en el PC

La lógica que no depende del hardware (intérprete de textos, Focus, batería, hábitos, alarmas, Telegram,
Home Assistant, WiFi…) tiene 29 baterías de pruebas en `main/boards/latiddo-common/tests/`. Solo
necesitan un compilador de C++20:

```sh
cd main/boards/latiddo-common/tests
g++ -std=c++20 -Wall -Wextra -I.. text_test.cc ../latiddo_text.cc ../latiddo_end_mark.cc -o text_test
./text_test
```

Las órdenes de las 29 están en el job `text-tests` de `.github/workflows/latiddo.yml`. `info_test` se
ejecuta con `TZ=UTC0`. En Windows, `build_local.ps1` las compila con `python -m ziglang c++`.

<details>
<summary><b>Estructura del repositorio</b></summary>

```
LICENSE                        PolyForm Noncommercial 1.0.0 y sus excepciones
LICENSE.xiaozhi-esp32          licencia MIT de xiaozhi-esp32
AVISOS_TERCEROS.md             licencias de terceros (y el texto OFL de las fuentes)
main/
  boards/latiddo-common/       todo lo de Latiddo: pantallas, caras, portal, Focus, alarmas…
    portal/index.html          el portal web (tools/gen_portal.py lo empaqueta en latiddo_portal_page.h)
    wifi_setup/index.html      la página para elegir el WiFi (tools/gen_wifi_setup.py)
    esp-wifi-connect/          copia de esp-wifi-connect 3.3.3 (MIT) con los cambios de Latiddo
    tests/                     pruebas del PC
    tools/                     compilación, generadores de imágenes, fuentes y sonidos, licencias
  boards/latiddo-proto/        placa DIY
  boards/latiddo-waveshare-154/  placa Waveshare
  boards/…                     las demás placas de xiaozhi-esp32, sin tocar
  …                            el resto de xiaozhi-esp32 (audio, protocolos, MCP, OTA…)
extras/home-assistant/         frases para preguntar el estado a Home Assistant (CC0)
scripts/                       compilación de xiaozhi-esp32 (build.py y los recursos)
partitions/  sdkconfig.defaults*  CMakeLists.txt
```

</details>

## Licencia

El código de Latiddo está bajo la **PolyForm Noncommercial License 1.0.0**
(`Required Notice: Latiddo (hola@latiddo.com)`). Permite usarlo, estudiarlo, cambiarlo y compartirlo
**sin fines comerciales**. No es una licencia de código abierto.

Excepciones (detalle en `LICENSE`):
- Todo lo que viene de xiaozhi-esp32, incluidos los 24 archivos que Latiddo modificó, sigue bajo **MIT**.
- `latiddo-proto/latiddo-proto.cc` y `config.h`, y `latiddo-waveshare-154/latiddo-waveshare-154.cc`,
  `config.h`, `power_manager.h` y `config.json` son **MIT**.
- Las caras GIF (`main/boards/latiddo-common/emoji/`) y los sonidos `latiddo_alarm.ogg` y
  `latiddo_focus.ogg` son de Latiddo, bajo la PolyForm Noncommercial.
- `latiddo_qr.*` (Project Nayuki) es **MIT**.
- `main/boards/latiddo-common/esp-wifi-connect/` es una copia de esp-wifi-connect 3.3.3 (Terrence),
  **MIT**, también con los cambios de Latiddo, salvo `wifi_setup_page.h` (la página de Latiddo
  empaquetada, bajo la PolyForm Noncommercial).
- Las fuentes Montserrat y Noto Sans están bajo la **SIL OFL 1.1**.
- `extras/home-assistant/custom_sentences/es/estado.yaml` es de dominio público
  ([CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/)): cópialo como quieras.
- Los componentes que se descargan al compilar conservan sus licencias: ver
  [AVISOS_TERCEROS.md](AVISOS_TERCEROS.md).

## Relación con xiaozhi-esp32

Latiddo es un fork de [xiaozhi-esp32](https://github.com/78/xiaozhi-esp32), con base en el commit
`4de00ae` (v2.6.0). De xiaozhi-esp32 vienen el audio, la palabra de activación, los protocolos con el
servidor, MCP, OTA y el resto de placas. Latiddo añade sus placas, su interfaz y sus funciones en
`main/boards/latiddo-*`, con cambios pequeños en 24 archivos de upstream. Las demás placas de
xiaozhi-esp32 siguen en el árbol para no tocar su sistema de compilación, pero aquí no se prueban.
xiaozhi-esp32 y sus autores no tienen relación con Latiddo ni lo respaldan.

## Nombre y logotipo

El nombre «Latiddo» y su logotipo no están incluidos en esta licencia: no tienes derecho a usarlos para
identificar productos o servicios tuyos.

## Relacionados

- [latiddo-puente](https://github.com/latiddo/latiddo-puente): el puente del PC (Claude Code, Pulse y
  Latiddo).
- [latiddo-firmware-pulse](https://github.com/latiddo/latiddo-firmware-pulse): el firmware de Latiddo
  Pulse.
