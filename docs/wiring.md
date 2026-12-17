# Wiring

Both nodes are built on half-size breadboards. The ESP32 DevKit V1 sits in rows 1 to 15 with its USB port at row 1. That puts VIN in row 1 and EN (at the antenna end) in row 15. Every wire goes on the VIN side, so the other side can stay covered.

From the USB end the VIN side reads: VIN, GND, D13, D12, D14, D27, D26, D25, D33, D32, D35, D34, VN, VP, EN. The holes from row 16 down hold the other parts. If your board sits differently, put each ESP32 jumper in the free hole next to the pin whose printed label matches.

Rails: VIN goes to the red + rail (5 V) and GND to the blue − rail. No part uses the 3V3 pin.

Pictures: [node 1](wiring/node1.svg) and [node 2](wiring/node2.svg).

## Node 1 (outdoor): GP2Y1014AUVF dust sensor and DHT22

| Part | Holes | Notes |
| --- | --- | --- |
| ESP32 VIN | j1 to + rail | 5 V for the dust sensor |
| ESP32 GND | j2 to − rail | |
| 220 Ω resistor | + rail to j18 | dust sensor LED supply (the datasheet uses 150 Ω; 220 Ω reads slightly lower, corrected by DUST_VOC) |
| 220 µF capacitor | long leg h18, striped leg h19 | |
| Jumper | j19 to − rail | |
| Dust pin 1 (V-LED) | f18 | |
| Dust pin 2 (LED-GND) | − rail | |
| Dust pin 3 (LED) | j8 (D25) | |
| Dust pin 4 (S-GND) | − rail | |
| Dust pin 5 (Vo) | f23 | |
| 10 kΩ resistor | j23 to j25 | divider top |
| 10 kΩ resistor | h25 to h27 | divider bottom, first half |
| 10 kΩ resistor | g27 to g29 | divider bottom, second half (two 10 kΩ = 20 kΩ) |
| Jumper | j29 to − rail | |
| Jumper | f25 to j12 (D34) | divider output, about 2/3 of Vo |
| Dust pin 6 (Vcc) | + rail | |
| DHT22 + | j10 (D32) | the firmware drives D32 high to power the sensor (3.3 V) |
| DHT22 out | j6 (D27) | 3-pin module has its own pull-up; a bare sensor needs 10 kΩ from out to + |
| DHT22 − | − rail (row 30) | |

## Node 2 (indoor): MQ-135, fan and alert LED

| Part | Holes | Notes |
| --- | --- | --- |
| ESP32 VIN | j1 to + rail | |
| ESP32 GND | j2 to − rail | |
| MQ-135 VCC | + rail | heater needs 5 V |
| MQ-135 GND | − rail | |
| MQ-135 DO | not connected | |
| MQ-135 AO | f18 | |
| 10 kΩ resistor | j18 to j20 | divider top |
| 10 kΩ resistor | h20 to h22 | divider bottom, first half |
| 10 kΩ resistor | g22 to g24 | divider bottom, second half (two 10 kΩ = 20 kΩ) |
| Jumper | j24 to − rail | |
| Jumper | f20 to j11 (D35) | divider output |
| 1 kΩ resistor | i23 to i26 | transistor base resistor |
| Jumper | f23 to j7 (D26) | |
| 9013 NPN transistor | h25 C, h26 B, h27 E | facing the flat printed side, legs down, the order is E, B, C left to right, so turn it so C lands on h25 |
| 10 kΩ resistor | j26 to − rail | base pull-down, holds the 9013 off while the ESP32 starts |
| Jumper | j27 to − rail | emitter to ground |
| Fan black (−) | f26 | collector |
| Fan red (+) | + rail | |
| Jumper | j5 (D14) to f28 | |
| 220 Ω resistor | h28 to h30 | LED current limit |
| LED | long leg j30, short leg − rail | alert LED, switched with the fan |

The first build used a TIP122, but the fan would not run through it, so it was replaced with a 9013 (gain grade H, marked H331). The flyback diode was left out after the fan ran reliably without it in testing. Any small NPN (2N2222, S8050, BC547) works in its place with its own leg order. A 5 V relay module also works; set `FAN_ACTIVE_LOW` in `node2_indoor.ino` if it switches on when IN is low.

## Resistor colour codes

| Value | Qty | 4-band (beige) | 5-band (blue) |
| --- | --- | --- | --- |
| 220 Ω | 2 | red red brown gold | red red black black brown |
| 1 kΩ | 1 | brown black red gold | brown black black brown brown |
| 10 kΩ | 6 (7 with a bare 4-pin DHT22) | brown black orange gold | brown black black red brown |

Each divider uses three 10 kΩ: one on top and two in a row on the bottom, which together make 20 kΩ. A single 20 kΩ (red black orange gold) works in place of each bottom pair.
