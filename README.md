# Alpine M-Bus AUX and Bluetooth adapter (ATtiny85)

*[Versão em português](README.pt-BR.md)*

[![Alpine TDM-7531 in CD mode, showing disc 1, track 01, with the ATtiny85 acting as the changer](docs/images/display.jpg)](https://youtu.be/n1nK0zFKLmA)

*Click the photo to watch the demo video (in Portuguese).*

Adds an auxiliary input to old Alpine cassette and radio head units that have an M-Bus CD changer connector (8-pin round DIN). An ATtiny85 pretends to be the CD changer, so the radio switches to CD and opens its audio input. An optional firmware also turns the radio's own buttons into next, previous and play/pause for a Bluetooth audio board.

No changes are made inside the radio. All parts are through-hole.

## Status

| Feature | Status on the Alpine TDM-7531 |
|---|---|
| Radio detects the "changer"; display shows disc and track, and the time while fast forward or rewind is held | Working |
| Stereo audio through the changer input | Working, no audible noise |
| Next, previous, pause, play, source change, disc buttons 1 to 6 | Working |
| Repeat and M.I.X. indicators on the display | Working |
| Fast forward and rewind | Radio commands are acknowledged, but there is no Bluetooth output for them |
| Repeat and M.I.X. confirmation, next and previous in M.I.X. mode | Working. The radio sends each mode command twice, which is harmless |
| Bluetooth control outputs | Working with LEDs; not yet tested with a Bluetooth board |
| Car power supply section | Not yet tested in a car |

If you try another head unit, please open an issue with the model and a log from the [bus monitor](#bus-monitor).

**Ai-NET head units are not supported.** They use a different protocol.

## How it works

The radio only un-mutes the changer input if something on the bus answers like a changer. The ATtiny85 answers the radio's ping, acknowledges its commands and reports "playing" every 500 ms. Audio does not pass through the ATtiny85: it goes straight to the DIN connector.

## Schematic

![Schematic](hardware/schematic.png)

| DIN pin | Function |
|---|---|
| 1 | BUS |
| 2 | Audio GND |
| 3 | BUS GND |
| 4 | Right |
| 5 | Left |
| 6 | +12 V battery |
| 7 | ACC |
| 8 | GND |

This pinout was checked against the TDM-7531R service manual and works on the TDM-7531. Check yours with a meter before connecting anything.

### Breadboard prototype

![Breadboard with the ATtiny85, two transistors and three test LEDs](docs/images/breadboard.jpg)

Bluetooth firmware version, with three LEDs in place of the optocouplers.

### Notes

- **The bus idles at about 12 V.** Never connect it directly to a microcontroller pin.
- **Keep Audio GND (pin 2) apart from GND** on the adapter. The radio's input is differential and uses pin 2 as its reference.
- The two 10k resistors on the audio lines keep the input quiet when nothing is plugged in.
- A 0.6 Vpp, 1 kHz sine sounds about as loud as the tuner on the TDM-7531 (judged by ear).
- The 78L05 is only for the ATtiny85. A Bluetooth board needs its own regulator.

### Parts

| Qty | Part | Used for |
|---|---|---|
| 1 | ATtiny85 (DIP-8) | Controller |
| 2 | BC337 | Q1, Q2 |
| 1 | 150k resistor | Q2 base |
| 1 | 4k7 resistor | Q1 base |
| 5 | 10k resistor | Q1 base, Q2 collector, RESET, audio (2) |
| 2 | 100 nF capacitor | ATtiny85, 78L05 output |
| 1 | 78L05 | 5 V supply |
| 1 | 1N4007 | Reverse polarity protection |
| 1 | 47 ohm 1 W resistor | Surge protection |
| 1 | 24 V 1 W Zener diode | Surge protection |
| 1 | 100 uF 35 V capacitor | Supply filter |
| 3 | PC817 and 1k resistor | Bluetooth firmware only |

## Firmware

| Folder | Use |
|---|---|
| `firmware/alpine_aux_attiny85` | AUX input only. PB4 drives a "CD playing" LED (1k in series). |
| `firmware/alpine_bt_attiny85` | AUX input plus Bluetooth button outputs. |

Code comments are in Portuguese.

1. Install [ATTinyCore](https://github.com/SpenceKonde/ATTinyCore) in the Arduino IDE.
2. Open the `.ino` and select an ATtiny85 without bootloader, 8 MHz internal clock.
3. Upload with an ISP programmer, or use *Sketch > Export compiled Binary* and write the `.hex` with a programmer such as the TL866 (file type Intel HEX).

Factory fuses are fine: low `0x62`, high `0xDF`, extended `0xFF`. The code switches the clock to 8 MHz by itself. Disconnect the M-Bus before programming in circuit.

If a bit on the bus is not close to 3.0 ms, adjust `OSCCAL_TRIM` in the code.

### Bluetooth outputs

Each output gives a 100 ms high pulse, meant for a PC817 wired across the matching button of the Bluetooth board.

| On the radio | Output |
|---|---|
| Next | NEXT |
| Previous, one press | PREV (restarts the song on most phones) |
| Previous, two presses | PREV twice (previous song) |
| Pause or play | PLAY |
| Leave CD mode or turn off | PLAY (pauses the phone) |
| Return to CD mode | PLAY (resumes) |

PLAY is a toggle and the ATtiny85 cannot see what the phone is doing. If they get out of step, press play or pause on the phone.

## Bus monitor

`tools/mbus_monitor_uno` turns an Arduino Uno into a listen-only M-Bus monitor. It decodes both sides of the conversation and checks every checksum. Connect digital pin 2 to the RX node in the schematic (Q2 collector) and join the grounds. Open the Serial Monitor at 115200 baud, and send `p` to also list pulse widths.

```
76474.9 ms  RADIO    18A               OK  ping
76513.4 ms  CHANGER  982               OK  resposta ao ping
77968.9 ms  RADIO    111819            OK  retomar
78045.2 ms  CHANGER  9B910100001B      OK  trocando disco ou faixa
78191.0 ms  RADIO    111011            OK  play
78267.3 ms  CHANGER  9F000018          OK  confirmacao
78366.0 ms  CHANGER  9940101000000016  OK  tocando faixa 01 00:00
```

![Test bench with the radio, the Arduino Uno monitor, the breadboard and a test speaker](docs/images/bench.jpg)

A longer capture is in [`docs/tdm-7531-log.txt`](docs/tdm-7531-log.txt).

## Protocol summary

One wire, pulled up by the radio to the battery voltage. Either side pulls it low. Each bit lasts 3 ms.

| Bit | Low time (nominal) | Measured on the TDM-7531 |
|---|---|---|
| 0 | 0.6 ms | 0.624 to 0.632 ms |
| 1 | 1.8 ms | 1.824 to 1.836 ms |

Frames are made of 4-bit digits, most significant bit first. The first digit is the sender (1 = radio, 9 = changer). The last one is the checksum: XOR of all previous digits, plus 1, keeping the low 4 bits.

| Frame (without checksum) | Meaning |
|---|---|
| `18` / `98` | Ping / reply. Without a reply, the radio repeats the ping every 2 s |
| `19` | Status request |
| `11101` / `11102` | Play / pause |
| `11140` | Stop (source change or power off) |
| `11181` | Resume |
| `113dttff` | Select disc `d` (0 = current), track `tt` |
| `11109` / `11105` | Fast forward / rewind (button held). `11101` is sent on release |
| `114rm000` | Modes: `r` = 0 off, 4 repeat, 8 repeat all; `m` = 0 off, 2 M.I.X., 8 scan |
| `1130A314` / `1130B314` | Next / previous in M.I.X. mode (from the original project) |
| `9F.....` | Acknowledge |
| `9B9dtt.....` | Changing disc or track |
| `994` / `993` / `992` + `tt01mmssrm0.` | Playing / paused / stopped, with track, time and modes. The radio repeats `114` until it sees the modes here. The TDM-7531 shows the time only during fast forward and rewind |

## Credits

- **Harald W. Leschner (DK6YF)**: [atmega128_alpine-mbus-emulator](https://github.com/picohari/atmega128_alpine-mbus-emulator). The protocol, the response sequences and the two-transistor interface come from his work.
- [hohensohn.info/mbus](http://www.hohensohn.info/mbus/), the protocol reference cited in that project.
- **Guilherme Paolozzi Hernandes (GH)**: ATtiny85 adaptation, hardware, measurements and testing on the TDM-7531.
- Firmware and documentation written with the help of Claude (Anthropic).

### Changes from the original project

- Runs on an ATtiny85 with its internal oscillator instead of an ATmega128 with a crystal.
- LCD, UART and EEPROM removed.
- Receive and transmit share one 100 µs timer, with collision detection and retry.
- Added outputs for Bluetooth control.
- Added the Arduino Uno bus monitor.

## License

GPL-3.0. See [LICENSE](LICENSE). Provided without warranty: you connect it to your radio and car at your own risk.

Alpine is a trademark of its owner. This project is not affiliated with Alpine.
