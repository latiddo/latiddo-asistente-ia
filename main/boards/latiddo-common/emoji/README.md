# Caras de Latiddo (latiddo-proto y latiddo-waveshare-154)

Paquete de emociones de las dos placas (`DEFAULT_EMOJI_COLLECTION` en `main/CMakeLists.txt`).
Ya no lleva emojis de Noto: todas las caras son propias de Latiddo.

- 11 GIF animados en bucle, 240×240, fondo negro, a 80 ms por fotograma: el mismo corazón con
  borde ámbar y los mismos ojos cian (#7df0ff) de la cara «Reposo», con cada expresión encima.
- `neutral.gif` (Reposo), `happy.gif`, `laughing.gif`, `loving.gif`, `winking.gif`, `sad.gif`,
  `surprised.gif`, `thinking.gif`, `angry.gif`, `embarrassed.gif`, `sleepy.gif`.
- `neutral.gif` lleva la paleta fija de las demás caras (relleno del corazón #0c0e1a), para que las
  escenas de reposo enlacen con él sin salto.
- `aviso.gif`: la cara de los recordatorios (no la envía el agente; la pone el firmware con el
  aviso). La expresión de «Te busca» (corazón ×1,08, ojos grandes con brillo, boca de punto) con
  un latido suave y una campanita ámbar arriba a la derecha, fuera del corazón, que se balancea
  ±14° (0,96 s por vaivén) con dos rayitas de sonido en el lado hacia el que se inclina.
  Bucle de 1,92 s, misma paleta fija que las demás caras. Generada con
  `render_aviso.py`, el mismo método que `render_caras11.py` / `render_reposo4.py`.
- Modo Focus (las pone `LatiddoDisplay` con el Focus en marcha; el agente no las envía): el
  corazón al 72 % y más arriba (centro en y≈104), con la franja y ≥ 180 vacía para la cuenta atrás.
  `focus.gif` (concentrado: pupilas abajo a la izquierda, parpadeo lento, bucle de 11,9 s),
  `descanso.gif` (ojos cerrados y sonrisa, respiración lenta, bucle de 4,8 s) y
  `bloque_hecho.gif` (contento, dos latidos, una sola pasada sin bloque NETSCAPE; si se vuelve a
  poner tras una conversación o un aviso, se queda quieto en su primer fotograma). Misma paleta
  fija; los fotogramas iguales van juntos en uno más largo. Generadas con
  `render_focus.py`.
- 4 escenas de reposo de una sola pasada (sin bloque de bucle NETSCAPE: se paran en su último
  fotograma): `idle_run.gif` (corretea), `idle_hum.gif` (tararea), `idle_search.gif` (te busca) e
  `idle_sleep.gif` (se duerme). Empiezan en el fotograma 0 de `neutral.gif` y acaban en él, salvo
  `idle_sleep.gif`, que acaba en el fotograma 0 de `sleepy.gif`. Las reproduce `LatiddoDisplay`
  cuando el aparato está en reposo (tiempos en `../latiddo_idle.h`); el agente no las envía.
- `aliases.json` dice qué archivo usa cada emoción que envía el agente (21 emociones), más las 4
  escenas con su propio nombre (`idle_run`, `idle_hum`, `idle_search`, `idle_sleep`), `aviso` y
  las tres del Focus (`focus`, `descanso`, `bloque_hecho`). Varias
  emociones pueden apuntar al mismo GIF; `scripts/build_default_assets.py` lo empaqueta una sola
  vez y crea una entrada por emoción en `index.json`. Sin `aliases.json`, cada archivo es una
  emoción con su mismo nombre (como en las demás placas).

Los generadores están en `../tools/caras/` (cómo se ejecutan: `../tools/README.md`).
