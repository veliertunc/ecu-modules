# Register and CAN map

Single source of truth for master and slaves (RULES.md §5.6). Implemented in
`firmware/core/modbus.c`, `firmware/core/can_proto.c` and each
`firmware/boards/<code>/board.c`.

## Common to every board

Each board has an **input image** (words it produces) and an **output image**
(words it consumes). Modbus, CAN and the CLI all expose the same two arrays.

### Modbus RTU

| Function | Address | Meaning |
|---|---|---|
| FC02 discrete inputs | 0–15 | bits of input word 0 |
| FC01/05/15 coils | 0–15 | bits of output word 0 |
| FC04 input registers | 0x0000+ | input image |
| FC04 input registers | 0x0F00 | board id (1 MCM, 2 CCM, 3 ACM, 4 DCM, 5 IOM) |
| | 0x0F01 | firmware version (major << 8 \| minor) |
| | 0x0F02 | node address |
| | 0x0F03/04 | uptime s (high, low) |
| | 0x0F05 | fault bits (board specific) |
| | 0x0F06 | 1 = safe state |
| | 0x0F07 | number of parameters |
| FC03/06/16 holding | 0x0000+ | output image |
| | 0x0F00 | write 0xA55A save parameters, 0x5AA5 load defaults, 0xDEAD reboot; read: 1 = unsaved changes |
| | 0x1000 + 2·id | parameter `id`, high word (write first) |
| | 0x1001 + 2·id | parameter `id`, low word (write commits) |

Serial settings: `bus.baud` (default 115200), `bus.parity` (default even),
`bus.stop`. Node address = `node.addr`, or the DIP switch if 0, or 247 if both
are 0. Slaves enter the safe state when no frame addressed to them (or RPDO)
arrives for `bus.timeout_ms` (default 500 ms).

### CAN (11-bit, CANopen-style predefined connection set)

| Id | Direction | Content |
|---|---|---|
| 0x700 + node | TX, `canN.heartbeat_ms` | 1 byte: 0x05 running, 0x7F safe state |
| 0x180 + 0x100·k + node | TX, `canN.tpdo_ms` | input image words 4k…4k+3, little endian (k < `canN.tpdo_count`) |
| 0x200 + 0x100·k + node | RX if `canN.rpdo` | output image words 4k…4k+3, little endian |

Bit rates (`canN.bitrate`): 20k, 50k, 100k, 125k, 250k, 500k (default), 1M.
Node id = `canN.node` or the node address.

### Common parameters

| Id | Name | Default | Range |
|---|---|---|---|
| 1 | node.addr | 0 (DIP) | 0–247 |
| 2 | bus.baud | 115200 | 1200–1000000 |
| 3 | bus.parity | 2 (even) | 0–2 |
| 4 | bus.stop | 1 | 1–2 |
| 5 | bus.timeout_ms | 500 | 0–60000 |
| 6 | wdg.enable | 1 | 0–1 |
| 7 | cli.baud | 115200 | 9600–1000000 |
| 10+10n … 16+10n | canN.enable / bitrate / heartbeat_ms / tpdo_ms / tpdo_count / rpdo / node | 1 / 500000 / 1000 / 100 / 4 / 1 / 0 | n = port 0..2 |

Use `list` on the CLI for the complete, board-specific table with help texts.

## IOM (board id 5)

| In | Meaning | Out | Meaning |
|---|---|---|---|
| 0 | DI1–16 state (bit n = DIn+1) | 0 | DO1–8 command (coils) |
| 1 | DO state driven | 1 | DI counter reset mask (self-clearing) |
| 2 | b0 DOA open load, b1 DOA fault, b2 DOB open load, b3 DOB fault, b4 safe | | |
| 3–18 | DI1–16 edge counters | | |

Parameters: `di.debounce_ms` (100), `di.invert` (101), `di.count_edge` (102),
`do.safe` (103), `do.enable` (104).

## ACM (board id 3)

| In | Meaning | Out | Meaning |
|---|---|---|---|
| 0–7 | AI1–8: mV (mode 1) or µA (mode 2) | 0, 1 | AOV1/2 setpoint, mV 0–10000 |
| 8 | b0–7 under range (< 3.6 mA), b8–15 over range | 2, 3 | AOI1/2 setpoint, µA 0–20000 |
| 9 | raw ADC of `ai.raw_select` | | |

Parameters per input n = 0..7: `aiN.mode` (100+n: 0 off, 1 0–10 V, 2 4–20 mA),
`aiN.filter` (110+n), `aiN.gain_ppm` (120+n), `aiN.offset` (130+n).
Per output n = 0..3 (aov1, aov2, aoi1, aoi2): `.safe` (140+n), `.gain_ppm` (150+n),
`.offset` (160+n). `ai.raw_select` (170). Outputs stay at their safe values until
the first master write.

## DCM (board id 4)

| In | Meaning | Out | Meaning |
|---|---|---|---|
| 0, 1 | ENC1 position low/high | 0 | DO1–4 command (coils) |
| 2, 3 | ENC2 position low/high | 1 | HB1 duty, ‰, signed −1000…1000 |
| 4, 5 | ENC1/2 speed, counts/s | 2 | HB2 duty |
| 6, 7 | HB1/2 current, mA | 3 | b0 HB1 brake, b1 HB2 brake, b7 clear trips |
| 8, 9 | HB1/2 applied duty | | |
| 10 | b0–3 DIAG faults, b4/b5 trips, b6 DO open load, b7 DO fault, b8 safe | | |
| 11 | DO state | | |

Parameters: `hb.pwm_hz` (100), `hb.ramp` (101), `hb1.ilimit_ma` (102),
`hb2.ilimit_ma` (103), `hb.cs_ratio` (104), `hb.cs_res` (105), `hb.safe_mode`
(106), `enc1.invert` (107), `enc2.invert` (108), `do.safe` (109), `hb.trip_ms` (110).

## CCM (board id 2)

Ports: 1 RS232_1, 2 RS232_2, 3 P1, 4 P2, 5–7 CAN1–3.

| In | Meaning |
|---|---|
| 0 | port up bits (b0–3 serial, b4–6 CAN) |
| 1–8 | rx/tx byte counters RS232_1, RS232_2, P1, P2 |
| 9–14 | rx/tx frame counters CAN1–3 |
| 15 | UART errors · 16 dropped bytes/frames |

Parameters: per serial port p = 0..3 (`rs232_1`, `rs232_2`, `p1`, `p2`) ids
100+10p: `.baud`, `.parity`, `.stop`, `.mode` (P1/P2: 0 RS-485, 1 RS-422),
`.slow` (P1/P2), `.enable`, `.flow` (RS-232). Routes r = 0..7 ids 200+10r:
`routeN.src`, `.dst`, `.can_id`, `.can_ext`, `.filter`, `.mask`.

## MCM (board id 1)

| In | Meaning |
|---|---|
| 0 | poll entry OK bits |
| 1 | write entry OK bits |
| 2, 3 | BUS1/BUS2 timeouts · 4, 5 errors |
| 8–127 | data area: `pollN` results at 8 + `pollN.img` |

Output words 0–63 are sent by the write entries (`writeN.img`). The RS-232
service port is a Modbus slave with this map; the CAN ports send the input image
as TPDOs.

Parameters: `bus1.*` (100–103), `bus2.*` (110–113), `bus.response_ms` (120),
`pollN.seg/.node/.fc/.reg/.count/.period_ms/.img` (200 + 8·(N−1) + 0…6, N = 1..16),
`writeN.seg/.node/.reg/.count/.img/.period_ms` (400 + 8·(N−1) + 0…5, N = 1..8).

### Example: MCM polls an IOM (node 3) on BUS1

```
set poll1.seg 1
set poll1.node 3
set poll1.fc 4
set poll1.reg 0
set poll1.count 3
set poll1.img 0        # IOM in[0..2] -> MCM in[8..10]
set write1.seg 1
set write1.node 3
set write1.reg 0
set write1.count 1
set write1.img 0       # MCM out[0] -> IOM DO command
save
```
