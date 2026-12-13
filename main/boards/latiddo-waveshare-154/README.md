# Latiddo Waveshare 1.54

Copy of `waveshare/esp32-s3-touch-lcd-1.54` for the Waveshare ESP32-S3-LCD-1.54 (no touch; the code
starts from the xiaozhi-esp32 Touch variant), with its own board name, so it can be customised later without touching the official board. Same pins,
hardware code and sdkconfig as the official one (`config.h` unchanged, `power_manager.h` with Latiddo changes; the
`.cc` only renames the class and the log tag).

Product: https://www.waveshare.net/shop/ESP32-S3-LCD-1.54.htm

Build: `python scripts/build.py latiddo-waveshare-154 --language es-ES`

## Latiddo screen and faces

The display is `LatiddoDisplay` (`../latiddo-common/`), as on `latiddo-proto`: Latiddo boot,
Wi-Fi QR and activation screens, amber bars (white battery, Wi-Fi and mute icons), the Latiddo
faces and the idle scenes. Pins, panel, inversion, offsets and rotation stay as in `config.h`.
`GetSsidPrefix()` returns "Latiddo": setup network and DHCP hostname `Latiddo-XXXX`.
The power save is `latiddo_power` (`../latiddo-common/`, shared with the portable
latiddo-proto): on battery it puts the "sleepy" face on and dims the screen after 60 s idle;
while that face is on there are no idle scenes. It never powers off by itself (Latiddo decision,
so no reminder is lost): `PowerSaveTimer(-1, 60, -1)` and no shutdown callback, so a shutdown
time saved from the web config does nothing either. Power off: long press of the power button
only. On battery = the charge pin (GPIO 3) is not "charging", read at boot and on every battery
update; while charging it is off. Back in standby after a conversation (also one closed by
itself after an order) the normal face comes back and the 60 s count starts from there.

Battery hold pin (`BATTERY_EN_PIN`, GPIO 2; on battery the board stays on only while it is
high): `power_manager.h` sets it high before it becomes an output, first thing in the board
constructor, and holds it (`gpio_hold_en`), so it stays high through a restart that is not a power
cut (firmware restart, crash, watchdog), where it used to drop while the chip booted again;
`PowerOff()` (long press) releases the hold first; not in travel mode (Latiddo 0.6.0), where the
power button held 3 s leaves the travel mode instead (`LatiddoButton`, `latiddo_hold_button.h`).
In travel mode its 3 clicks are «Turbulencia» (not the Wi-Fi setup) and 4 clicks the take-off; 5
clicks ask «¿Modo viaje?». Vol+ (PLUS) held 2 s takes off, its click adds 10 min and a double click
takes 10 min off; outside the travel mode Vol+ turns the volume up at once on the press. No light sleep on this board: ESP-IDF isolates
every GPIO in light sleep on the ESP32-S3, which released this pin and the board powered off
(Latiddo 0.5.0); buttons and backlight are upstream's again (polled, `PwmBacklight`).

Power source: this board only has the charger's "charging" pin (GPIO 3), which goes off when the
battery is full with the cable still in. `latiddo_battery_level::Source` tells "on cable,
charged" (the pin goes off with a full battery's voltage, >= 4.08 V, that does not fall; at
start-up a full battery's voltage counts as the cable) from "on battery" (the voltage falls 50 mV
for 30 s, or it drops at once when the cable is pulled out while charging). On cable, charged: it
always listens for "Latido", never dims, never warns about the battery, and the portal says
"con cable · cargada".

Battery level: `power_manager.h` gives the voltage (16 ADC readings averaged, times 3 for the
divider); the percentage, the smoothing and everything shown with it (number in the top bar below
20 %, cable notices, low battery warnings, chat, portal, `self.get_device_status`) are common:
`latiddo_battery_level` and `latiddo_power` in `../latiddo-common/`. It used to be a step of 20
from one reading.

## Clock, voice timers and reminders

As on `latiddo-proto` (`../latiddo-common/`): `latiddo_clock::Init()` first in the constructor
(Spanish time zone, the clock holds UTC), SNTP on the first network connection
(`latiddo_clock::WithSntp`), and the `self.timer.*` and `self.reminder.*` tools registered from
`InitializeTools()`. A click on the power button (GPIO 5) during an alert, or while a reminder
waits on screen, dismisses it (reminder seen) instead of starting a chat; its long press (power
off) and triple click (Wi-Fi setup) are unchanged. When a timer or reminder ends the power save
wakes up (`latiddo_power::WakeUp()`: normal face and brightness, idle countdown back to 0) before
the Alert. The countdown only stops while the device is not idle, so on battery a device left alone
still dims after 60 s (the "sleepy" face covers a reminder waiting on screen); it stays on.

Focus mode (`../latiddo-common/latiddo_focus.*`), as on `latiddo-proto`: `self.focus.*` from
`InitializeTools()`, a click with "¿Descanso?" / "¿Otro bloque?" on screen accepts it,
`CONFIG_LV_FONT_MONTSERRAT_40` for the countdown. The long press keeps powering off; a double
press of the power button stops the Focus in any phase (block, break or its questions), and
outside a Focus it does nothing for now (it used to turn the screen off and on). Single, double
and triple press (Wi-Fi setup) never mix: the button component fires one of them at the end of
the series. While a Focus is on, `latiddo_power::WakeUp()` runs every second: no dimming and no
"sleepy" face until the Focus ends (stopped, or 5 min without an answer to its question).

Silence mode (`../latiddo-common/latiddo_silence.*`): a long press of Vol- turns it on for 60 min,
or off (a notification says which). That long press used to set the volume to 0 ("Silenciado");
Vol- clicks still go down to 0. The other buttons are unchanged.
