# Avisos de terceros

El firmware de Latiddo se basa en xiaozhi-esp32 y usa programas, fuentes y servicios de otros. Cada uno
conserva **su** licencia. La PolyForm Noncommercial de este repositorio no se les aplica (ver `LICENSE`).

## Dentro de este repositorio

| Componente | Licencia | Dónde | Qué se conserva |
|---|---|---|---|
| **xiaozhi-esp32** (https://github.com/78/xiaozhi-esp32, base `4de00ae`, v2.6.0). Copyright (c) 2025 Shenzhen Xinzhi Future Technology Co., Ltd. y Copyright (c) 2025 Project Contributors | MIT | Todo lo que no es de Latiddo: `main/` (salvo nuestras placas), `scripts/`, `partitions/`, `CMakeLists.txt`, `sdkconfig.defaults*`, `.clang-format`. Incluye los 24 archivos que Latiddo modificó; la lista está en `LICENSE` | Su licencia íntegra en `LICENSE.xiaozhi-esp32` y las cabeceras de cada archivo |
| **Placas derivadas de xiaozhi-esp32** | MIT (también los cambios de Latiddo) | `main/boards/latiddo-proto/latiddo-proto.cc` y `config.h` (de `wk-esp32s3-dev`), `main/boards/latiddo-waveshare-154/latiddo-waveshare-154.cc`, `config.h`, `power_manager.h` y `config.json` (de `waveshare/esp32-s3-touch-lcd-1.54`) | La cabecera MIT de cada archivo, con el copyright de xiaozhi-esp32 y el archivo de origen |
| **Código de Espressif dentro de xiaozhi-esp32** | Apache-2.0 | Los archivos de upstream con cabecera `SPDX-License-Identifier: Apache-2.0` | Sus cabeceras |
| **QR Code generator library** (Project Nayuki, https://www.nayuki.io/page/qr-code-generator-library) | MIT | `main/boards/latiddo-common/latiddo_qr.c` y `latiddo_qr.h` (para el QR de configuración de la Wi-Fi) | El aviso MIT de su cabecera |
| **esp-wifi-connect** 3.3.3 (https://github.com/78/esp-wifi-connect, commit `7709506`). Copyright (c) 2024 Terrence | MIT (también los cambios de Latiddo, salvo `wifi_setup_page.h`) | `main/boards/latiddo-common/esp-wifi-connect/` (la configuración del WiFi; los cambios, en su `LATIDDO.md`) | Su licencia íntegra en el `LICENSE` de esa carpeta |
| **Montserrat** (Copyright 2011 The Montserrat Project Authors, https://github.com/JulietaUla/Montserrat) | SIL OFL 1.1 | `latiddo_font_bold_17.c` y `latiddo_font_pct_26.c` (Montserrat Bold, subconjuntos de glifos en mapa de bits) | Este aviso y el texto OFL de abajo |
| **Noto Sans** (Copyright 2022 The Noto Project Authors, https://github.com/notofonts/latin-greek-cyrillic) | SIL OFL 1.1 | `latiddo_font_claude_bold_60.c` (Noto Sans Bold, subconjunto en mapa de bits) | Este aviso y el texto OFL de abajo |

Las fuentes se han convertido a mapas de bits de 4 bpp con solo los glifos que usa el firmware. Eso es una
«Modified Version» según la OFL: sigue bajo la OFL y no usa los nombres reservados de las fuentes como
nombre propio. `latiddo_font_segments_52.c` (reloj de 7 segmentos) es diseño propio de Latiddo.

Las caras GIF de `main/boards/latiddo-common/emoji/` y los sonidos `main/assets/common/latiddo_alarm.ogg` y
`latiddo_focus.ogg` son de creación propia de Latiddo y están bajo la PolyForm Noncommercial, como el resto
de lo que es de Latiddo (ver `LICENSE`). No llevan avisos de terceros. Los demás `.ogg` de
`main/assets/common/` vienen de xiaozhi-esp32 sin cambios.

`extras/home-assistant/custom_sentences/es/estado.yaml` (frases para preguntar el estado a Home Assistant)
es de Latiddo y está en el dominio público con
[CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/): ni la PolyForm ni ningún aviso
se le aplican, y cualquiera puede copiarlo.

## Se descargan al compilar (no están en el repositorio)

| Componente | Licencia | Dónde | Qué se conserva |
|---|---|---|---|
| **ESP-IDF** `v6.1.1-568-gc43d665a96c` (https://github.com/espressif/esp-idf) | Apache-2.0. Incluye código de terceros con sus licencias: FreeRTOS (MIT), lwIP (BSD), Mbed TLS (Apache-2.0), newlib (BSD), wpa_supplicant (BSD) y otros | Imagen Docker `espressif/idf` o instalación local | Sus avisos, que van en el `LICENSES.txt` de cada binario |
| **ESP-SR** 2.4.7 (reconocimiento de voz; modelo MultiNet `mn7_en` para la palabra «Latido») | «ESPRESSIF MIT License»: solo se puede usar con chips de Espressif | Componente gestionado | Su licencia, en el `LICENSES.txt` de cada binario |
| **LVGL** 9.5.0 (interfaz gráfica) | MIT (con bibliotecas de terceros que LVGL declara) | Componente gestionado | Ídem |
| Resto de componentes del ESP Component Registry (unos 75: `esp_lvgl_port`, `mdns`, `cjson`, `freetype`, `esp_codec_dev`, controladores de pantalla y táctil…) | Casi todos Apache-2.0 o MIT. Algunos de Espressif usan la «ESPRESSIF MIT» o la «Espressif Modified MIT» (solo con chips de Espressif): `esp_image_effects`, `esp_new_jpeg`, `esp_video`, `esp_audio_codec`, `esp_audio_effects`, `gmf_fft`. FreeType: licencia FreeType (FTL). heatshrink: ISC | Componentes gestionados. Las versiones exactas están en `main/boards/latiddo-common/tools/pinned-dependencies.lock` | Ídem |

Cada binario publicado lleva al lado un `LICENSES.txt` con la lista exacta de componentes y versiones de
esa compilación y sus licencias íntegras. Lo genera `main/boards/latiddo-common/tools/collect_licenses.py`.
Si compilas tú, ese script te genera el tuyo.

## Servicios en línea

Ninguno viene con cuenta ni clave dentro del firmware. Ver «Qué datos envía y a dónde» en el README.

- **Servidor de voz e IA**: por defecto, el servicio de xiaozhi.me, que no es de Latiddo. Se aplican sus
  condiciones. Desde el portal se puede elegir otro servidor.
- **Open-Meteo** (el tiempo, sin clave): datos con licencia CC BY 4.0, «Weather data by Open-Meteo.com»
  (https://open-meteo.com/). Su API gratuita es para uso no comercial.
- **Telegram, Tavily, Exa y Home Assistant**: solo si los activas en el portal, con tu propia cuenta o
  clave. Se aplican las condiciones de cada uno.

## Herramientas de desarrollo

- **gitleaks** (https://github.com/gitleaks/gitleaks): MIT. Lo usa el hook `.githooks/pre-commit`, con el
  binario instalado o con su imagen de Docker fijada por digest.

## SIL Open Font License 1.1 (Montserrat y Noto Sans)

```
Montserrat: Copyright 2011 The Montserrat Project Authors (https://github.com/JulietaUla/Montserrat)
Noto Sans: Copyright 2022 The Noto Project Authors (https://github.com/notofonts/latin-greek-cyrillic)
Used as bitmap fonts (subsets of their glyphs) inside the firmware.

This Font Software is licensed under the SIL Open Font License, Version 1.1.
This license is copied below, and is also available with a FAQ at:
https://openfontlicense.org


-----------------------------------------------------------
SIL OPEN FONT LICENSE Version 1.1 - 26 February 2007
-----------------------------------------------------------

PREAMBLE
The goals of the Open Font License (OFL) are to stimulate worldwide
development of collaborative font projects, to support the font creation
efforts of academic and linguistic communities, and to provide a free and
open framework in which fonts may be shared and improved in partnership
with others.

The OFL allows the licensed fonts to be used, studied, modified and
redistributed freely as long as they are not sold by themselves. The
fonts, including any derivative works, can be bundled, embedded, 
redistributed and/or sold with any software provided that any reserved
names are not used by derivative works. The fonts and derivatives,
however, cannot be released under any other type of license. The
requirement for fonts to remain under this license does not apply
to any document created using the fonts or their derivatives.

DEFINITIONS
"Font Software" refers to the set of files released by the Copyright
Holder(s) under this license and clearly marked as such. This may
include source files, build scripts and documentation.

"Reserved Font Name" refers to any names specified as such after the
copyright statement(s).

"Original Version" refers to the collection of Font Software components as
distributed by the Copyright Holder(s).

"Modified Version" refers to any derivative made by adding to, deleting,
or substituting -- in part or in whole -- any of the components of the
Original Version, by changing formats or by porting the Font Software to a
new environment.

"Author" refers to any designer, engineer, programmer, technical
writer or other person who contributed to the Font Software.

PERMISSION & CONDITIONS
Permission is hereby granted, free of charge, to any person obtaining
a copy of the Font Software, to use, study, copy, merge, embed, modify,
redistribute, and sell modified and unmodified copies of the Font
Software, subject to the following conditions:

1) Neither the Font Software nor any of its individual components,
in Original or Modified Versions, may be sold by itself.

2) Original or Modified Versions of the Font Software may be bundled,
redistributed and/or sold with any software, provided that each copy
contains the above copyright notice and this license. These can be
included either as stand-alone text files, human-readable headers or
in the appropriate machine-readable metadata fields within text or
binary files as long as those fields can be easily viewed by the user.

3) No Modified Version of the Font Software may use the Reserved Font
Name(s) unless explicit written permission is granted by the corresponding
Copyright Holder. This restriction only applies to the primary font name as
presented to the users.

4) The name(s) of the Copyright Holder(s) or the Author(s) of the Font
Software shall not be used to promote, endorse or advertise any
Modified Version, except to acknowledge the contribution(s) of the
Copyright Holder(s) and the Author(s) or with their explicit written
permission.

5) The Font Software, modified or unmodified, in part or in whole,
must be distributed entirely under this license, and must not be
distributed under any other license. The requirement for fonts to
remain under this license does not apply to any document created
using the Font Software.

TERMINATION
This license becomes null and void if any of the above conditions are
not met.

DISCLAIMER
THE FONT SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO ANY WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT
OF COPYRIGHT, PATENT, TRADEMARK, OR OTHER RIGHT. IN NO EVENT SHALL THE
COPYRIGHT HOLDER BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
INCLUDING ANY GENERAL, SPECIAL, INDIRECT, INCIDENTAL, OR CONSEQUENTIAL
DAMAGES, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
FROM, OUT OF THE USE OR INABILITY TO USE THE FONT SOFTWARE OR FROM
OTHER DEALINGS IN THE FONT SOFTWARE.
```
