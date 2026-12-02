"""Reusable circuit blocks shared by all ecu_modules boards (see RULES.md section 4)."""

# ---------------------------------------------------------------- footprints
R0603 = "Resistor_SMD:R_0603_1608Metric"
R0805 = "Resistor_SMD:R_0805_2012Metric"
R1206 = "Resistor_SMD:R_1206_3216Metric"
C0603 = "Capacitor_SMD:C_0603_1608Metric"
C0805 = "Capacitor_SMD:C_0805_2012Metric"
C1206 = "Capacitor_SMD:C_1206_3216Metric"
C1210 = "Capacitor_SMD:C_1210_3225Metric"
CP8x10 = "Capacitor_SMD:CP_Elec_8x10"
FB0603 = "Inductor_SMD:L_0603_1608Metric"
L6045 = "Inductor_SMD:L_Bourns_SRN6045TA"
LED0603 = "LED_SMD:LED_0603_1608Metric"
SMB = "Diode_SMD:D_SMB"
SOT23 = "Package_TO_SOT_SMD:SOT-23"
FUSE1812 = "Fuse:Fuse_1812_4532Metric"
JUMPER = "Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical"
STDC14_FP = "Connector_PinHeader_1.27mm:PinHeader_2x07_P1.27mm_Vertical_SMD"
DIP4 = "Button_Switch_SMD:SW_DIP_SPSTx04_Slide_6.7x11.72mm_W8.61mm_P2.54mm_LowProfile"
XTAL = "Crystal:Crystal_SMD_3225-4Pin_3.2x2.5mm"


def phoenix(n):
    return "Connector_Phoenix_MC:PhoenixContact_MC_1,5_%d-G-3.81_1x%02d_P3.81mm_Horizontal" % (n, n)


ST = {"Manufacturer": "STMicroelectronics"}


def st(mpn):
    return {"Manufacturer": "STMicroelectronics", "MPN": mpn}


# ---------------------------------------------------------------- passives
def R(sh, value, a, b, fp=R0603):
    return sh.add("Device:R", "R", value, {"1": a, "2": b}, fp)


def C(sh, value, a, b="GND", fp=C0603):
    return sh.add("Device:C", "C", value, {"1": a, "2": b}, fp)


def jumper(sh, a, b, value="JUMPER"):
    return sh.add("Connector_Generic:Conn_01x02", "JP", value, {"1": a, "2": b}, JUMPER)


def conn(sh, nets, value=None, fp=None):
    n = len(nets)
    return sh.add("Connector_Generic:Conn_01x%02d" % n, "J", value or "Conn_%d" % n,
                  {str(i + 1): net for i, net in enumerate(nets)}, fp or phoenix(n))


# ---------------------------------------------------------------- power
def power_supply(sh, vin="VIN", fuse="1.1A", can_rail=False):
    """VIN -> polyfuse -> TVS -> reverse diode -> VIN_PROT -> L7983 5 V -> LD1117 3.3 V.
    can_rail: second L7983 for +5V_CAN (boards with three L9616, 3 x 80 mA)."""
    sh.group("Input protection")
    sh.add("Device:Polyfuse", "F", fuse, {"1": vin, "2": "VIN_F"}, FUSE1812)
    sh.add("Diode:SM15T36A", "D", "SM15T36A", {"1": "VIN_F", "2": "GND"}, fields=st("SM15T36A"))
    sh.add("Device:D_Schottky", "D", "STPS3L60U", {"1": "VIN_PROT", "2": "VIN_F"}, SMB, fields=st("STPS3L60U"))
    sh.add("Device:C_Polarized", "C", "47uF/63V", {"1": "VIN_PROT", "2": "GND"}, CP8x10)

    buck5v(sh, "+5V", "BUCK")

    # LD1117 DocID2572 Figure 4: CIN 100 nF, COUT 10 uF.
    sh.group("3.3 V LDO (LD1117S33TR, DocID2572 Fig. 4)")
    sh.add("Regulator_Linear:LD1117S33TR_SOT223", "U", "LD1117S33TR",
           {"VI": "+5V", "VO": "+3V3", "GND": "GND"}, fields=st("LD1117S33TR"))
    C(sh, "100nF", "+5V")
    C(sh, "10uF/10V", "+3V3", fp=C0805)

    # AN5093 Figure 8: VDDA from VDD through a bead, 1 uF + 100 nF.
    sh.group("Analog supply VDDA (AN5093 Fig. 8)")
    sh.add("Device:FerriteBead", "FB", "600R@100MHz", {"1": "+3V3", "2": "+3V3A"}, FB0603)
    C(sh, "1uF", "+3V3A")
    C(sh, "100nF", "+3V3A")
    if can_rail:
        buck5v(sh, "+5V_CAN", "BUCKC")


def buck5v(sh, out, tag):
    """L7983PU50R 5 V buck. DS13354 Figure 1 (typical application circuit):
    EN/UVLO tied to VIN, VBIAS tied to GND, CIN and COUT only. Values from
    Table 8 (5 V, 500 kHz): CIN 1 uF, CVCC 470 nF, L 100 uH, COUT 3.3 uF,
    RFSW 5.6 k to GND (Table 7). LNM/LCM high = low-noise mode (pin table)."""
    sh.group("%s buck (L7983PU50R, DS13354 Fig. 1, Table 7/8)" % out)
    sh.add("Regulator_Switching:L7983PU50R", "U", "L7983PU50R",
           {"8": "VIN_PROT", "7": "VIN_PROT", "3": tag + "_VCC", "5": tag + "_VCC", "4": tag + "_FSW",
            "10": "GND", "6": tag + "_PG", "9": tag + "_LX", "1": out, "2": "GND"}, fields=st("L7983PU50R"))
    C(sh, "1uF/100V", "VIN_PROT", fp=C1206)
    C(sh, "470nF", tag + "_VCC")
    R(sh, "5.6k", tag + "_FSW", "GND")
    R(sh, "100k", out, tag + "_PG")
    sh.add("Device:L", "L", "100uH", {"1": tag + "_LX", "2": out}, L6045)
    C(sh, "3.3uF/16V", out, fp=C0805)


def avdd_supply(sh):
    """Op-amp supply from VIN_PROT, clamped below the TSB572 rating."""
    sh.group("Analog output supply AVDD (clamped VIN_PROT)")
    R(sh, "47R", "VIN_PROT", "AVDD", fp=R1206)
    sh.add("Diode:SM6T33A", "D", "SM6T33A", {"1": "AVDD", "2": "GND"}, fields=st("SM6T33A"))
    C(sh, "10uF/50V", "AVDD", fp=C1210)
    C(sh, "100nF/50V", "AVDD")


# ---------------------------------------------------------------- MCU core
SWD_PINS = {"PA13": ("SWDIO", "SYS_JTMS-SWDIO"), "PA14": ("SWCLK", "SYS_JTCK-SWCLK"),
            "PB3": ("SWO", "SYS_JTDO-SWO"), "PG10": ("NRST", "NRST"), "PB8": ("BOOT0", "BOOT0"),
            "PF0": ("HSE_IN", "RCC_OSC_IN"), "PF1": ("HSE_OUT", "RCC_OSC_OUT")}


def mcu(sh, board, lib_id, value, assign, lse=False, vcp=None, leds=None, dip=None):
    """Place the STM32G474 with supply, reset, boot, clock and debug parts.

    assign: {"PA9": ("NET", "USART1_TX"), ...}; unassigned GPIOs become no-connect.
    vcp:    (tx_net, rx_net) routed to the STDC14 virtual COM port, or None.
    leds:   {"LED_RUN": "green", ...} active-low LEDs on the named nets.
    dip:    list of 4 nets for the address DIP switch (internal pull-ups).
    """
    sh.group("MCU %s" % value)
    conns = {"VDD": "+3V3", "VBAT": "+3V3", "VDDA": "+3V3A", "VREF+": "+3V3A", "VSS": "GND", "VSSA": "GND"}
    pins = dict(SWD_PINS)
    if lse:
        pins["PC14"] = ("LSE_IN", "RCC_OSC32_IN")
        pins["PC15"] = ("LSE_OUT", "RCC_OSC32_OUT")
    for p, v in assign.items():
        if p in pins:
            raise ValueError("%s is reserved (%s)" % (p, pins[p][0]))
        pins[p] = v
    info = board.info(lib_id)
    for p in info.pins(1):
        n = p["name"]
        if n.startswith("P") and n[1] in "ABCDEFG" and n not in pins:
            pins[n] = "NC"
    conns.update(pins)
    ref = sh.add(lib_id, "U", value, conns, afcheck=True, fields=st(value.replace("x", "6")))
    nvdd = len([p for p in info.pins(1) if p["name"] == "VDD"])

    # AN5093 Figure 8 reference design: 100 nF per VDD pin + 10 uF, VBAT tied
    # to VDD (no own capacitor), VREF+ tied to VDDA with 1 uF + 100 nF.
    sh.group("MCU decoupling (AN5093 Fig. 8)")
    for _ in range(nvdd):
        C(sh, "100nF", "+3V3")
    C(sh, "10uF", "+3V3", fp=C0805)
    C(sh, "1uF", "+3V3A")           # VREF+
    C(sh, "100nF", "+3V3A")

    # AN5093 Figure 8: NRST 100 nF + reset button; BOOT0 10 k to a VDD/GND
    # selector; HSE 24 MHz, 20 pF load caps, 390 R in series with OSC_OUT.
    sh.group("Reset, boot, clock (AN5093 Fig. 8)")
    C(sh, "100nF", "NRST")
    sh.add("Switch:SW_Push", "SW", "RESET", {"1": "NRST", "2": "GND"}, "Button_Switch_SMD:SW_SPST_TL3342")
    R(sh, "10k", "BOOT0", "BOOT0_SEL")
    sh.add("Connector_Generic:Conn_01x03", "JP", "BOOT0 (2-3 = flash)", {"1": "+3V3", "2": "BOOT0_SEL", "3": "GND"},
           "Connector_PinHeader_2.54mm:PinHeader_1x03_P2.54mm_Vertical")
    sh.add("Device:Crystal_GND24", "Y", "24MHz", {"1": "HSE_IN", "3": "HSE_XO", "2": "GND"}, XTAL)
    R(sh, "390R", "HSE_OUT", "HSE_XO")
    C(sh, "20pF", "HSE_IN")
    C(sh, "20pF", "HSE_XO")
    if lse:
        sh.add("Device:Crystal", "Y", "32.768kHz", {"1": "LSE_IN", "2": "LSE_OUT"},
               "Crystal:Crystal_SMD_3215-2Pin_3.2x1.5mm")
        C(sh, "6.8pF", "LSE_IN")
        C(sh, "6.8pF", "LSE_OUT")

    sh.group("Debug: ST STDC14 (STLINK-V3)")
    sh.add("Connector:Conn_ST_STDC14", "J", "STDC14",
           {"3": "+3V3", "5": "GND", "11": "GND", "12": "NRST", "6": "SWCLK", "4": "SWDIO", "8": "SWO",
            "10": "NC", "9": "NC", "13": vcp[0] if vcp else "NC", "14": vcp[1] if vcp else "NC"}, STDC14_FP)

    if leds or dip:
        sh.group("Status LEDs and node address")
    for net, color in (leds or {}).items():
        R(sh, "1k", "+3V3", net + "_A")
        sh.add("Device:LED", "D", color, {"1": net, "2": net + "_A"}, LED0603)
    if dip:
        sh.add("Switch:SW_DIP_x04", "SW", "ADDR", {"1": "GND", "2": "GND", "3": "GND", "4": "GND",
                                                   "8": dip[0], "7": dip[1], "6": dip[2], "5": dip[3]}, DIP4)
    return ref


# ---------------------------------------------------------------- RS-485
def str485(sh, a, b, ro, di, de, re, slr, value="STR485"):
    ref = sh.add("Interface_UART:STR485", "U", value,
                 {"VCC": "+3V3", "VL": "+3V3", "GND": "GND", "R": ro, "D": di, "DE": de, "~{RE}": re,
                  "SLR": slr, "A": a, "B": b}, fields=st("STR485"))
    # DS12713 section 3: 0.1 uF at each supply pin (VCC, VL) + >= 1 uF nearby.
    C(sh, "100nF", "+3V3")
    C(sh, "100nF", "+3V3")
    C(sh, "1uF", "+3V3")
    return ref


def termination(sh, a, b, tag):
    R(sh, "120R", a, tag, fp=R0805)
    jumper(sh, tag, b, "TERM")


# ---------------------------------------------------------------- IO stages
def digital_input(sh, n, field, mcu_net, fast=False):
    """RULES.md 4.4 digital input. fast=True: encoder/frequency input."""
    if fast:
        R(sh, "4.7k", field, mcu_net)
        R(sh, "10k", mcu_net, "GND")
        C(sh, "100pF", mcu_net)
    else:
        R(sh, "10k", field, "GND", fp=R1206)
        R(sh, "47k", field, mcu_net)
        R(sh, "10k", mcu_net, "GND")
        C(sh, "10nF", mcu_net)
    sh.add("Diode:BAT54S", "D", "BAT54SFILM", {"A": "GND", "K": "+3V3", "COM": mcu_net}, SOT23,
           fields=st("BAT54SFILM"))


def ips4260l(sh, prefix, ins, outs, ol, flt, vdd):
    """IPS4260L quad low-side switch, RULES.md 4.4."""
    ref = sh.add("ecu_st:IPS4260L", "U", "IPS4260L",
                 {"IN1": prefix + "1_IN", "IN2": prefix + "2_IN", "IN3": prefix + "3_IN", "IN4": prefix + "4_IN",
                  "OL": ol, "FLT": flt, "ILIM": prefix + "_ILIM", "CoD": prefix + "_COD",
                  "VZ": vdd, "VCC": vdd, "OUT1": outs[0], "OUT2": outs[1], "OUT3": outs[2], "OUT4": outs[3],
                  "PGND": "GND", "SGND": "GND"}, fields=st("IPS4260L"))
    for k in range(4):
        R(sh, "2.2k", ins[k], "%s%d_IN" % (prefix, k + 1))
    R(sh, "60.4k", prefix + "_ILIM", "GND")
    R(sh, "120k", prefix + "_COD", "GND")
    # DS12305 Fig. 7 / section 2: VZ to supply rail, RILIM and RCoD to SGND,
    # INx through a series resistor; OL/FLT are open drain (pull-up needed).
    R(sh, "10k", "+3V3", ol)
    R(sh, "10k", "+3V3", flt)
    C(sh, "100nF/100V", vdd, fp=C0805)    # RULES.md 4.0 decoupling exception (VCC, 50 V max)
    return ref


def sensor_supply(sh, fuse="500mA"):
    """Fused field-sensor supply VSENS from VIN_PROT."""
    sh.add("Device:Polyfuse", "F", fuse, {"1": "VIN_PROT", "2": "VSENS"}, FUSE1812)
    C(sh, "100nF/100V", "VSENS", fp=C0805)


# ---------------------------------------------------------------- RS-232
DB9 = "Connector_Dsub:DSUB-9_Pins_Horizontal_P2.77x2.84mm_EdgePinOffset9.90mm_Housed_MountingHolesOffset11.32mm"


def rs232_port(sh, p):
    """ST3232 + DE-9 male (DTE): TXD 3, RXD 2, RTS 7, CTS 8, GND 5. Nets prefixed p."""
    sh.group("RS-232 port %s (ST3232)" % p)
    sh.add("ecu_st:ST3232", "U", "ST3232", {
        "VCC": "+3V3", "GND": "GND",
        "C1+": p + "_C1P", "C1-": p + "_C1N", "C2+": p + "_C2P", "C2-": p + "_C2N",
        "VS+": p + "_VP", "VS-": p + "_VN",
        "T1IN": p + "_TX", "T1OUT": p + "_TXD", "R1IN": p + "_RXD", "R1OUT": p + "_RX",
        "T2IN": p + "_RTS", "T2OUT": p + "_RTSO", "R2IN": p + "_CTSI", "R2OUT": p + "_CTS"},
        fields=st("ST3232BDR"))
    C(sh, "100nF", p + "_C1P", p + "_C1N")
    C(sh, "100nF", p + "_C2P", p + "_C2N")
    C(sh, "100nF", p + "_VP")
    C(sh, "100nF", p + "_VN")
    C(sh, "100nF", "+3V3")
    sh.add("Connector:DE9_Pins", "J", p, {"1": "NC", "2": p + "_RXD", "3": p + "_TXD", "4": "NC", "5": "GND",
                                           "6": "NC", "7": p + "_RTSO", "8": p + "_CTSI", "9": "NC"}, DB9)


# ---------------------------------------------------------------- CAN
def can_port(sh, name, tx, rx, vs="+5V", bus=None):
    """L9616 high-speed CAN port (DocID7425 Rev 3).

    Figure 3: controller TXO/RXO direct, RA = 120 ohm at each bus end (jumper).
    ASC tied to GND for <= 1 Mbaud (section 4). RX1 (reference output) unused.
    Table 4: TXO high level >= 0.7 x VS, so the 3.3 V MCU drives TXO with the
    FDCAN TX pin in open-drain mode and a 2.2 k pull-up to VS. RXO swings to VS:
    both MCU pins must be 5 V tolerant (FT), which the board pin maps ensure.

    bus: None for a field port (3-pin H/L/GND), or a tuple of connector tags,
    e.g. ("IN", "OUT"), for a system-bus port (4-pin VIN/GND/H/L daisy chain).
    """
    sh.group("%s (L9616, DocID7425 Fig. 3)%s" % (name, " - system bus" if bus else ""))
    if bus:
        # System bus (RULES.md 4.3): daisy chain VIN, GND, CAN_H, CAN_L. The
        # module is supplied from VIN of the bus; the 120R jumper is fitted only
        # on the two physical ends of the segment.
        for c in bus:
            conn(sh, ["VIN", "GND", name + "_H", name + "_L"], "%s_%s" % (name, c))
    else:
        conn(sh, [name + "_H", name + "_L", "GND"], name)
    sh.add("ecu_st:L9616", "U", "L9616", {"TXO": tx, "RXO": rx, "ASC": "GND", "RX1": "NC",
                                         "C_H": name + "_H", "C_L": name + "_L", "VS": vs, "GND": "GND"},
           fields=st("L9616"))
    R(sh, "2.2k", vs, tx)
    C(sh, "100nF", vs)                    # RULES.md 4.0 decoupling exception (VS)
    termination(sh, name + "_H", name + "_L", name + "_TERM")
