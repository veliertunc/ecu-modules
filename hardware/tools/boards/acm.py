"""ACM - Analog Control Module: 8x AI (0-10 V / 4-20 mA), 2x AO 0-10 V, 2x AO 4-20 mA."""
import blocks as B
from kigen import Board

MCU = "MCU_ST_STM32G4:STM32G474RETx"
TSV = "Amplifier_Operational:TSV912IDT"
TSB = "ecu_st:TSB572"
AI_PINS = [("PA0", "ADC1_IN1"), ("PA1", "ADC1_IN2"), ("PA2", "ADC1_IN3"), ("PA3", "ADC1_IN4"),
           ("PC0", "ADC1_IN6"), ("PC1", "ADC1_IN7"), ("PC2", "ADC1_IN8"), ("PC3", "ADC1_IN9")]


def build(symlib):
    b = Board("acm", "Analog Control Module", symlib, comments=[
        "8x AI 0-10 V / 4-20 mA (jumper), 2x AO 0-10 V, 2x AO 4-20 mA source",
        "AO 0-10 V full scale needs VIN >= 12 V"])
    b.root_notes.append("ACM - Analog Control Module\n"
                        "MCU STM32G474RET6, ADC1 IN1-4/IN6-9, DAC1 OUT1/OUT2, DAC2 OUT1, OPAMP3 follower on PB1.\n"
                        "TODO(verify RM0440): AOI2 uses DAC3_CH2 routed internally to OPAMP3_VINP, output PB1.\n"
                        "AI: 150R burden by jumper (4-20 mA), 22k/10k divider (0-10 V), TSV912 buffers.\n"
                        "AO V: TSB572 gain 3.2. AO I: TSB572 + BD139/BD140, 8.05 mA/V (RULES.md 4.4).\n"
                        "CAN1: FDCAN3 PA8/PA15. CAN: L9616 (5 V); FDCAN TX open-drain with 2.2k pull-up to 5 V; FDCAN pins are 5 V tolerant (FT).")

    pw = b.sheet("power", "Power supply")
    B.power_supply(pw)
    B.avdd_supply(pw)
    bus = b.sheet("bus", "System bus and CAN")
    B.bus_node(bus)
    B.can_port(bus, "CAN1", "CAN1_TXD", "CAN1_RXD")

    m = b.sheet("mcu", "MCU")
    assign = {"PB6": ("BUS_TX", "USART1_TX"), "PB7": ("BUS_RX", "USART1_RX"), "PA12": ("BUS_DE", "USART1_DE"),
              "PB10": ("VCP_TX", "USART3_TX"), "PB11": ("VCP_RX", "USART3_RX"),
              "PA4": ("AOV1_SET", "DAC1_OUT1"), "PA5": ("AOV2_SET", "DAC1_OUT2"),
              "PA6": ("AOI1_SET", "DAC2_OUT1"), "PB1": ("AOI2_SET", "OPAMP3_VOUT"),
              "PC6": ("ADDR0", "GPIO_Input"), "PC7": ("ADDR1", "GPIO_Input"),
              "PC8": ("ADDR2", "GPIO_Input"), "PC9": ("ADDR3", "GPIO_Input"),
              "PC12": ("LED_RUN", "GPIO_Output"), "PD2": ("LED_FAULT", "GPIO_Output"),
              "PA8": ("CAN1_RXD", "FDCAN3_RX"), "PA15": ("CAN1_TXD", "FDCAN3_TX")}
    for n, (p, f) in enumerate(AI_PINS, 1):
        assign[p] = ("AI%d_ADC" % n, f)
    B.mcu(m, b, MCU, "STM32G474RETx", assign, vcp=("VCP_TX", "VCP_RX"),
          leds={"LED_RUN": "green", "LED_FAULT": "red"}, dip=["ADDR0", "ADDR1", "ADDR2", "ADDR3"])

    ai = b.sheet("ai", "Analog inputs")
    for grp in (0, 4):
        chans = range(grp + 1, grp + 5)
        ai.group("AI%d-AI%d terminals and ESD" % (grp + 1, grp + 4))
        nets = []
        for n in chans:
            nets += ["AI%d" % n, "GND"]
        B.conn(ai, nets, "AI%d-%d" % (grp + 1, grp + 4))
        ai.add("Power_Protection:ESDA14V2SC5", "D", "ESDA14V2SC5",
               {"1": "AI%d" % chans[0], "3": "AI%d" % chans[1], "4": "AI%d" % chans[2], "5": "AI%d" % chans[3],
                "2": "GND"}, fields=B.st("ESDA14V2SC5"))
        ai.group("AI%d-AI%d conditioning (jumper fitted = 4-20 mA)" % (grp + 1, grp + 4))
        for n in chans:
            B.jumper(ai, "AI%d" % n, "AI%d_SH" % n, "mA")
            B.R(ai, "150R", "AI%d_SH" % n, "GND", fp=B.R1206)
            B.R(ai, "22k", "AI%d" % n, "AI%d_DIV" % n)
            B.R(ai, "10k", "AI%d_DIV" % n, "GND")
            B.R(ai, "1k", "AI%d_DIV" % n, "AI%d_F" % n)
            B.C(ai, "100nF", "AI%d_F" % n)
            ai.add("Diode:BAT54S", "D", "BAT54SFILM", {"A": "GND", "K": "+3V3", "COM": "AI%d_F" % n}, B.SOT23,
                   fields=B.st("BAT54SFILM"))
        ai.group("AI%d-AI%d buffers (TSV912)" % (grp + 1, grp + 4))
        for k in (0, 2):
            a, c = chans[k], chans[k + 1]
            ref = ai.add(TSV, "U", "TSV912IDT", {"+": "AI%d_F" % a, "-": "AI%d_ADC" % a, "~": "AI%d_ADC" % a},
                         unit=1, fields=B.st("TSV912IDT"), footprint="Package_SO:SOIC-8_3.9x4.9mm_P1.27mm")
            ai.add(TSV, "U", "TSV912IDT", {"+": "AI%d_F" % c, "-": "AI%d_ADC" % c, "~": "AI%d_ADC" % c},
                   unit=2, ref=ref, fields=B.st("TSV912IDT"), footprint="Package_SO:SOIC-8_3.9x4.9mm_P1.27mm")
            ai.add(TSV, "U", "TSV912IDT", {"V+": "+3V3A", "V-": "GND"}, unit=3, ref=ref,
                   fields=B.st("TSV912IDT"), footprint="Package_SO:SOIC-8_3.9x4.9mm_P1.27mm")
            B.C(ai, "100nF", "+3V3A")

    ao = b.sheet("ao", "Analog outputs")
    ao.group("AO terminals and protection")
    B.conn(ao, ["AOV1", "GND", "AOV2", "GND", "AOI1", "GND", "AOI2", "GND"], "AO1-4")
    ao.add("Power_Protection:ESDA14V2SC5", "D", "ESDA14V2SC5",
           {"1": "AOV1", "3": "AOV2", "4": "NC", "5": "NC", "2": "GND"}, fields=B.st("ESDA14V2SC5"))
    for n in (1, 2):
        ao.add("Diode:SM6T33A", "D", "SM6T33A", {"1": "AOI%d" % n, "2": "GND"}, fields=B.st("SM6T33A"))

    ao.group("AO 0-10 V (TSB572, gain 3.2)")
    ref = None
    for n in (1, 2):
        p = "AOV%d" % n
        ref = ao.add(TSB, "U", "TSB572", {"+": p + "_SET", "-": p + "_FB", "~": p + "_AMP"}, unit=n, ref=ref,
                     fields=B.st("TSB572IDT"))
        B.R(ao, "22k", p + "_AMP", p + "_FB")
        B.R(ao, "10k", p + "_FB", "GND")
        B.R(ao, "100R", p + "_AMP", p)
    ao.add(TSB, "U", "TSB572", {"V+": "AVDD", "V-": "GND"}, unit=3, ref=ref, fields=B.st("TSB572IDT"))
    B.C(ao, "100nF/50V", "AVDD")

    for n in (1, 2):
        p = "AOI%d" % n
        ao.group("AO 4-20 mA source %d (TSB572 + BD139/BD140)" % n)
        ref = ao.add(TSB, "U", "TSB572", {"+": p + "_SET", "-": p + "_E1", "~": p + "_B1"}, unit=1,
                     fields=B.st("TSB572IDT"))
        ao.add(TSB, "U", "TSB572", {"+": p + "_C1", "-": p + "_E2", "~": p + "_B2"}, unit=2, ref=ref,
               fields=B.st("TSB572IDT"))
        ao.add(TSB, "U", "TSB572", {"V+": "AVDD", "V-": "GND"}, unit=3, ref=ref, fields=B.st("TSB572IDT"))
        B.C(ao, "100nF/50V", "AVDD")
        B.R(ao, "1k", p + "_B1", p + "_B1R")
        ao.add("Transistor_BJT:BD139", "Q", "BD139", {"B": p + "_B1R", "C": p + "_C1", "E": p + "_E1"},
               fields=B.st("BD139"))
        B.R(ao, "2.49k 0.1%", p + "_E1", "GND")
        B.R(ao, "1k 0.1%", "AVDD", p + "_C1")
        B.R(ao, "1k", p + "_B2", p + "_B2R")
        ao.add("Transistor_BJT:BD140", "Q", "BD140", {"B": p + "_B2R", "C": p, "E": p + "_E2"},
               fields=B.st("BD140"))
        B.R(ao, "49.9R 0.1%", "AVDD", p + "_E2", fp=B.R0805)
    return b
