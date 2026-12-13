# Seguridad · Security

## Cómo avisar de una vulnerabilidad

Escríbenos a **hola@latiddo.com**. **No abras una incidencia pública** ni publiques los detalles hasta que
haya una versión corregida.

Cuéntanos:
- la placa y la versión del firmware (aparecen en el portal);
- qué has encontrado y cómo reproducirlo;
- qué puede hacer alguien con ello (en tu red local o desde Internet).

Te contestaremos en cuanto podamos y te diremos si lo corregimos y cuándo. Si quieres, te citaremos en las
notas de la versión que lo corrija.

## Versiones con soporte

Solo la última versión publicada en `https://releases.latiddo.com/robot/`. Latiddo se actualiza solo desde
ahí, así que las correcciones llegan por actualización.

## Fuera de este repositorio

- Las vulnerabilidades del servidor de voz de xiaozhi.me o del código de upstream que Latiddo no ha
  modificado se avisan también a sus autores (https://github.com/78/xiaozhi-esp32).
- El portal y la API de Latiddo están pensados para tu red local, sin contraseña. Exponerlos a Internet
  no está soportado.

---

## Reporting a vulnerability

Write to **hola@latiddo.com**. **Do not open a public issue** or publish details until a fixed version is
out. Tell us the board and firmware version (shown in the portal), what you found and how
to reproduce it, and what someone could do with it (on your local network or from the Internet). We will
answer as soon as we can and tell you whether and when we fix it.

Only the latest version published at `https://releases.latiddo.com/robot/` is supported; Latiddo updates
itself from there. Issues in the xiaozhi.me voice server or in unmodified upstream code should also be
reported to their authors. The Latiddo portal and API are meant for your local network, with no
password; exposing them to the Internet is not supported.
