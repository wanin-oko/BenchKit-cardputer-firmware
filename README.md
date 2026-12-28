# BenchKit

A from-scratch hardware debugging firmware for the M5Stack Cardputer ADV. It replaces Bruce. None of Bruce's offensive or security tooling is included.

## Build and flash

```
cd debugtool
pio run                  # build
pio run -t upload        # flash over USB
```

The full flash image is `../BenchKit-cardputer-adv.bin`. Write it at offset 0x0, for example with M5Burner or `esptool.py write_flash 0x0 BenchKit-cardputer-adv.bin`.

## Controls

The keys are the same in every tool:

- `;` `.` `,` `/` are up, down, left and right.
- `ok` (Enter) confirms or runs.
- `` ` `` goes back or exits.
- `h` opens the help page for the current tool.
- `fn` + `;` or `.` scrolls the log views.
- On the home screen, `1`-`8` jump straight to a category.
- `fn` + `-` / `=` turns the speaker volume down or up by 10% from any screen (a short beep confirms). Volume is also in System > Settings and is remembered after power-off.

## Home menu

| Category | Tools |
|---|---|
| Sniffers | Logic analyzer (4 channels, zoom, cursors, CSV export), UART sniffer (two lines, auto-baud), I2C, SPI (modes 0-3), 1-Wire, CAN (TWAI listen-only), IR, WS2812 decoder, pulse/PWM analyzer |
| Bus tools | Protocol hub (UART/I2C/SPI master, presets, sniff, logging), UART terminal, baud finder, I2C scanner, 1-Wire scanner with DS18B20 readout, USB-UART bridge, GPS/NMEA viewer, 74HC595 tester |
| Measure | Voltmeter, ohmmeter, capacitance meter, continuity tester, frequency counter, data logger |
| Scope/IO | Oscilloscope, header pin control with per-pin scope, pin monitor |
| Signals | Signal generator, servo tester, DC motor, stepper, IR NEC transmitter |
| Wireless | BLE advertisement scanner, Wi-Fi scanner, channel activity monitor, ESP-NOW sniffer |
| Utilities | Bench calculator (LED resistor, divider, RC, 555, colour bands, Ohm's law, E-series), log viewer, pinout |
| System | Settings (brightness, sound), system info |

Every feature of the original BruceJS scripts is included natively.

## Sniffer details

The sniffers use an edge-capture engine (`src/capture.cpp`). It records every level change with a CPU-cycle timestamp of about 4 ns. Each capture window runs with interrupts disabled and is capped at 120 ms. Practical limits are about 400 kHz for I2C and about 1 MHz for SPI SCK.

- UART and CAN sniffing use the hardware peripherals. CAN needs an external 3.3 V transceiver.
- Logs are saved to `/benchkit/` on the SD card.
- Custom protocol-hub presets go in `/benchkit/hub_commands.txt`, one per line (for example `uart:AT+RST` or `i2c:rr 68 75 1`).

## Layout

- `src/hal.*`: wraps M5Cardputer (display, keyboard, speaker, battery) plus SD and RGB LED
- `src/ui.*`: theme, widgets, dialogs, log view
- `src/capture.*`: capture engine and decoders
- `src/apps/*`: the individual tools
- `src/main.cpp`: home screen and menus
- `lib/`: bundled libraries (NimBLE, IRremoteESP8266, OneWire). Display, keyboard, speaker and battery use M5Cardputer/M5Unified, downloaded by PlatformIO on first build.
