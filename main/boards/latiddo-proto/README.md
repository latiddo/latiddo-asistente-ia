# Latiddo proto

ESP32-S3 N16R8 (16 MB flash, 8 MB PSRAM OPI). Based on `wk-esp32s3-dev`
(no motor control, simplex I2S) with a fixed 7-pin ST7789 240x240 display.

| Function | GPIO |
|---|---|
| INMP441 SCK / WS / SD (L/R to GND) | 42 / 40 / 41 |
| MAX98357A DIN / BCLK / LRC | 21 / 47 / 48 |
| ST7789 MOSI / CLK / DC / RST / BLK (no CS, SPI mode 3) | 8 / 9 / 12 / 13 / 10 |
| Vol+ / Vol- (to GND) | 38 / 39 |
| LED | 14 |
| BOOT | 0 |

Build: `python scripts/build.py latiddo-proto --language es-ES`

## Latiddo screens, idle scenes and faces

Shared with `latiddo-waveshare-154`, in `../latiddo-common/`: `LatiddoDisplay`
(boot, Wi-Fi QR and activation screens, amber bars, idle scenes) and the faces (`emoji/`).
This folder only has the board itself.

- `GetSsidPrefix()` returns "Latiddo": setup network and DHCP hostname `Latiddo-XXXX`.
- Clock, voice timers and reminders (`../latiddo-common/latiddo_clock.*`, `latiddo_reminders.*`):
  TZ first in the constructor, SNTP on the first connection (`latiddo_clock::WithSntp`),
  `self.timer.*` and
  `self.reminder.*` registered in `InitializeTools()`. A BOOT click during an alert, or while a
  reminder waits on screen, dismisses it (reminder seen) instead of starting a chat. No voice
  for reminders (`kReminderVoice` off): beeps and text on screen.
- Focus mode (`../latiddo-common/latiddo_focus.*`): `self.focus.*` registered in
  `InitializeTools()`. A BOOT click with "¿Descanso?" / "¿Otro bloque?" on screen accepts it (after
  the alert check above); a BOOT long press or double press (both unused before) stops the Focus,
  a BOOT press held 3 s leaves the travel mode (`LatiddoButton`, `latiddo_hold_button.h`), BOOT 3
  clicks are «Turbulencia» and 4 clicks the take-off in travel mode, 5 clicks ask «¿Modo viaje?»,
  Vol+ (PLUS, GPIO 38) held 2 s takes off, its click adds 10 min and a double click takes 10 min
  off (the duration before the take-off, the countdown in flight); outside the travel mode Vol+
  turns the volume up at once on the press, as before,
  in any phase, and does nothing outside one (the double press is the same as on
  latiddo-waveshare-154). `CONFIG_LV_FONT_MONTSERRAT_40` for the countdown.
- `self.conversation.end`, `self.idle.play` (`latiddo_conversation.*`) and `self.silence.*`
  (`latiddo_silence.*`) from `InitializeTools()`. Silence mode is voice only here (the buttons are
  unchanged).

## Portable version (battery), off by default

`LATIDDO_BATTERY` in `config.h`: 0 (default) = cable only, exactly as before (no battery
reading, no battery icon, no power save). 1 = battery: `LatiddoBattery` reads it and
`latiddo_power` (`../latiddo-common/`) does the power save on battery, the same as on
latiddo-waveshare-154 (dimmed screen and "sleepy" face after 60 s idle, never powers off by
itself, never dimmed during the Focus), with the same percentage, top bar number, cable and low
battery notices as there (`latiddo_battery_level`, `latiddo_power`). The code is always
compiled; with 0 it does not run, and the chat answers "No puedo saber mi batería".

| Function | GPIO | Wiring |
|---|---|---|
| Battery voltage (ADC1_CH0) | 1 | battery + -- 100 kOhm -- GPIO1 -- 100 kOhm -- GND, 100 nF GPIO1 to GND (`LATIDDO_BATTERY_DIVIDER` 2.0) |
| On cable (optional) | 2 | USB 5 V -- 68 kOhm -- GPIO2 -- 100 kOhm -- GND (about 3.0 V = cable); `GPIO_NUM_NC` = always battery |

Battery pins must be ADC1 (GPIO1-10): ADC2 does not work with Wi-Fi. GPIO3 is a strapping pin.
4.2 V full charge -> 2.1 V on the pin, well inside the 12 dB range. The divider takes about
21 uA from the battery.
