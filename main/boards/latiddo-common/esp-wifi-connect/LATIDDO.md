# esp-wifi-connect en Latiddo

Copia local de [78/esp-wifi-connect](https://github.com/78/esp-wifi-connect) 3.3.3
(commit 77095063d77e7705f68e95005c43ed73582233ce), licencia MIT (ver `LICENSE`,
«Copyright (c) 2024 Terrence»). Se usa con `override_path` en `main/idf_component.yml`.

Cambios de Latiddo (0.6.30):

- La página de configuración es la de Latiddo (`../wifi_setup/index.html`), servida con gzip
  desde `wifi_setup_page.h`, que genera `../tools/gen_wifi_setup.py`. Fuera las páginas
  originales (`assets/`, unos 138 KB) y las imágenes de la documentación.
- `POST /submit` responde enseguida y la prueba de conexión va en su propia tarea; la página pregunta
  `GET /status` (estado, motivo y mensaje). Así aguanta que el móvil se salga un momento de la red
  de configuración (la mini-ventana de iOS se cierra) y lo vuelva a abrir.
- El motivo de la desconexión (`wifi_event_sta_disconnected_t::reason`) se traduce a un mensaje:
  contraseña incorrecta, red no encontrada, tiempo agotado u otro (`wifi_setup_rules.cc`, con
  pruebas en el PC: `../tests/wifi_setup_test.cc`).
- Los SSID van escapados en el JSON de `/scan` y `/saved/list`; `/scan` dice además la seguridad.
- Si la prueba sale bien y la página no llama a `/exit` en un minuto, la configuración termina sola.
- La prueba avisa por el bucle de eventos (`WIFI_SETUP_EVENT`, `include/wifi_setup_event.h`):
  empieza, sale bien o falla. La pantalla de Latiddo lo usa para decir «¡Conectado!» mientras
  termina la configuración (la prueba suelta la red sin pedir IP).
- Sin cambios: el portal cautivo, la validación de la URL del servidor (`ota_url.cc`) y el guardado
  de hasta 10 redes en NVS (`ssid_manager.cc`).
