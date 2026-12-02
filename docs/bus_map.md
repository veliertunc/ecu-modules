# System bus map (CAN, SDO, Modbus)

Single source of truth for master and slaves (RULES.md §5.6). Implemented in
`firmware/core/can_proto.c`, `firmware/core/modbus.c` and each
`firmware/boards/<code>/board.c`.

The **system bus is CAN**: port CAN1 of every module, daisy-chained with the
4-pin `VIN, GND, CAN1_H, CAN1_L` connectors. The MCM is the master (node 127)
with two segments, CAN1 and CAN2. Modbus RTU exists only on the MCM RS-232
service port, for a PC or HMI.

## Common to every board

Each board has an **input image** (words it produces) and an **output image**
(words it consumes). CAN, the CLI and Modbus all expose the same two arrays.

### Node id

`node.addr` (1–127), else the board default (MCM: 127), else the DIP switch
(1–15), else 126 (unconfigured). `canN.node` overrides it per port.

### CAN identifiers (11-bit, CANopen-style predefined connection set)

| Id | Direction | Content |
|---|---|---|
| 0x700 + node | TX, `canN.heartbeat_ms` (200) | 1 byte: 0x05 running, 0x7F safe state |
| 0x180 + 0x100·k + node | TX, `canN.tpdo_ms` (100) | input image words 4k…4k+3, little endian (k < `canN.tpdo_count`, max 4) |
| 0x200 + 0x100·k + node | RX if `canN.rpdo` | output image words 4k…4k+3, little endian; a shorter frame writes only the words it carries |
| 0x600 + node | RX | SDO request (expedited only) |
| 0x580 + node | TX | SDO response |

TPDOs carry input words 0–15. Words above 15 are read by SDO.

Bit rates (`canN.bitrate`): 20k, 50k, 100k, 125k, 250k, 500k (default), 1M.

### SDO objects

| Index | Sub | Access | Content |
|---|---|---|---|
| 0x2000 + id | 0 | rw, int32 | parameter `id` |
| 0x2F00 | 0 | w | command: 0xA55A save parameters, 0x5AA5 load defaults, 0xDEAD reboot |
| 0x2F00 | 0 | r | 1 = unsaved parameter changes |
| 0x2F01 | 0–7 | r | device info: 0 board id (1 MCM, 2 CCM, 3 ACM, 4 DCM, 5 IOM), 1 firmware version (major << 8 \| minor), 2 node, 3/4 uptime s (high, low), 5 fault bits, 6 safe state, 7 number of parameters |
| 0x6000 | n | r | input image word n |
| 0x6200 | n | rw | output image word n |

Requests: 0x40 read; 0x23/0x2B/0x2F write 4/2/1 bytes (short writes are
zero-extended: write negative values with 4 bytes). Responses: 0x43 read data, 0x60 write done, 0x80 abort
with code 0x06020000 (no object), 0x06090011 (no sub-index), 0x06090030
(out of range), 0x06010002 (read only), 0x08000020 (save failed),
0x05040001 (bad command).

Example: set `node.addr` (id 1) of node 3 to 5, then save:

```
603  23 01 20 00 05 00 00 00    -> 583  60 01 20 00 00 00 00 00
603  2B 00 2F 00 5A A5 00 00    -> 583  60 00 2F 00 00 00 00 00
```

### Bus supervision

A slave enters the safe state when, for `bus.timeout_ms` (default 500 ms), it
receives no RPDO or SDO request for its node id and no heartbeat from the
master node `bus.master` (default 127). Output modules also start in the safe
state until the first output command.

### Modbus RTU (MCM RS-232 service port)

| Function | Address | Meaning |
|---|---|---|
| FC02 discrete inputs | 0–15 | bits of input word 0 |
| FC01/05/15 coils | 0–15 | bits of output word 0 |
| FC04 input registers | 0x0000+ | input image |
| FC04 input registers | 0x0F00–0x0F07 | device info (same as SDO 0x2F01) |
| FC03/06/16 holding | 0x0000+ | output image |
| | 0x0F00 | command (same codes as SDO 0x2F00); read: 1 = unsaved changes |
| | 0x1000 + 2·id | parameter `id`, high word (write first) |
| | 0x1001 + 2·id | parameter `id`, low word (write commits) |

Serial settings: `bus.baud` (default 115200), `bus.parity` (default even),
`bus.stop`. The Modbus slave address is the node id (MCM: 127).

### Common parameters

| Id | Name | Default | Range |
|---|---|---|---|
| 1 | node.addr | 0 (board default / DIP) | 0–127 |
| 2 | bus.baud | 115200 | 1200–1000000 (Modbus service port) |
| 3 | bus.parity | 2 (even) | 0–2 |
| 4 | bus.stop | 1 | 1–2 |
| 5 | bus.timeout_ms | 500 | 0–60000 |
| 6 | wdg.enable | 1 | 0–1 |
| 7 | cli.baud | 115200 | 9600–1000000 |
| 8 | bus.master | 127 | 1–127 |
| 10+10n … 16+10n | canN.enable / bitrate / heartbeat_ms / tpdo_ms / tpdo_count / rpdo / node | 1 / 500000 / 200 / 100 / 4 / 1 / 0 | n = port 0..2 |

Use `list` on the CLI for the complete, board-specific table with help texts.

## IOM (board id 5)

| In | Meaning | Out | Meaning |
|---|---|---|---|
| 0 | DI1–16 state (bit n = DIn+1) | 0 | DO1–8 command |
| 1 | DO state driven | 1 | DI counter reset mask (self-clearing) |
| 2 | b0 DOA open load, b1 DOA fault, b2 DOB open load, b3 DOB fault, b4 safe | | |
| 3–18 | DI1–16 edge counters (words 16–18 by SDO only) | | |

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
| 0, 1 | ENC1 position low/high | 0 | DO1–4 command |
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

CAN1 is the CCM's system bus port (node id, TPDOs, SDOs as above). Gateway
ports: 1 RS232_1, 2 RS232_2, 3 P1, 4 P2, 5–7 CAN1–3. Routes that use CAN1 share
the system bus: give them extended (29-bit) ids.

| In | Meaning |
|---|---|
| 0 | port up bits (b0–3 serial, b4–6 CAN) |
| 1–8 | rx/tx byte counters RS232_1, RS232_2, P1, P2 |
| 9–14 | rx/tx frame counters CAN1–3 |
| 15 | UART errors · 16 dropped bytes/frames (SDO only) |

Parameters: per serial port p = 0..3 (`rs232_1`, `rs232_2`, `p1`, `p2`) ids
100+10p: `.baud`, `.parity`, `.stop`, `.mode` (P1/P2: 0 RS-485, 1 RS-422),
`.slow` (P1/P2), `.enable`, `.flow` (RS-232). Routes r = 0..7 ids 200+10r:
`routeN.src`, `.dst`, `.can_id`, `.can_ext`, `.filter`, `.mask`.

## MCM (board id 1)

Node 127. Segment 1 = CAN1, segment 2 = CAN2; CAN3 is a field port.

| In | Meaning |
|---|---|
| 0 | poll entry OK bits |
| 1 | write entry OK bits (frames sent and node heartbeat current) |
| 2, 3 | CAN1/CAN2 SDO timeouts |
| 4, 5 | CAN1/CAN2 errors (tx errors + bus-off + rx overruns) |
| 6, 7 | CAN1/CAN2 nodes online (heartbeat within `bus.node_timeout_ms`) |
| 8–127 | data area: `pollN` results at 8 + `pollN.img` |

Output words 0–63 are sent by the write entries (`writeN.img`). The RS-232
service port is a Modbus slave with this map; every open CAN port also sends the
MCM input image as TPDOs.

Parameters (ids 100–103 and 110–113, the former RS-485 segment settings, are retired):

| Id | Name | Default | Meaning |
|---|---|---|---|
| 120 | bus.response_ms | 50 | SDO response timeout |
| 121 | bus.node_timeout_ms | 1000 | node offline after this heartbeat silence |
| 200 + 8·(N−1) + 0…6 | pollN.seg / .node / .mode / .reg / .count / .period_ms / .img | 0 / 1 / 0 / 0 / 4 / 300 / 0 | N = 1..16 |
| 400 + 8·(N−1) + 0…5 | writeN.seg / .node / .reg / .count / .img / .period_ms | 0 / 1 / 0 / 1 / 0 / 100 | N = 1..8 |

* `pollN.mode` 0: the entry takes slave input words `reg … reg+count−1` from the
  slave's TPDOs (words 0–15); `period_ms` is the timeout after which the entry
  is not OK. Mode 1: the MCM reads the words by SDO (`0x6000`) every
  `period_ms`; any word, slower.
* `writeN`: output words `img … img+count−1` go to slave output words
  `reg … reg+count−1` as RPDOs every `period_ms`. `reg` must be 0, 4, 8 or 12
  and `reg + count ≤ 16`. Keep `period_ms` below the slave's `bus.timeout_ms`.

MCM CLI: `polls`, `nodes`, `sdo <seg> <node> <index> <sub>`.

### Example: MCM exchanges data with an IOM (node 3) on CAN1

```
set poll1.seg 1
set poll1.node 3
set poll1.mode 0
set poll1.reg 0
set poll1.count 3
set poll1.img 0        # IOM in[0..2] -> MCM in[8..10]
set write1.seg 1
set write1.node 3
set write1.reg 0
set write1.count 1
set write1.img 0       # MCM out[0] -> IOM DO command (RPDO 0x203)
save
```
