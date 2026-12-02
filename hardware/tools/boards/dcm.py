"""DCM - Digital Control Module: 2x H-bridge, 2x encoder (4 fast inputs), 4x low-side outputs."""
import blocks as B
from kigen import Board

MCU = "MCU_ST_STM32G4:STM32G474RETx"
MOT = "TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-4-5.08_1x04_P5.08mm_Horizontal"
MOT_IN = "TerminalBlock_Phoenix:TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal"


def build(symlib):
    b = Board("dcm", "Digital Control Module", symlib, comments=[
        "2x VNH5019A-E H-bridge (DC motor / proportional valve), 2x quadrature encoder",
        "4x DO low-side (IPS4260L). VMOT 8-24 V operating (VNH5019A-E limit)"])
    b.root_notes.append("DCM - Digital Control Module\n"
                        "MCU STM32G474RET6. H-bridge PWM on TIM1 CH1/CH2 (20 kHz), current sense on ADC1.\n"
                        "Encoders on TIM2 and TIM3 in encoder mode. System bus on USART1 (PC4/PC5), VCP on USART3.\n"
                        "CAN1: FDCAN2 PB5/PB6, L9616 (5 V); FDCAN TX open-drain with 2.2k pull-up to 5 V (FT pins).\n"
                        "VNH5019A-E wired per DocID15701 Figure 4 (option A): STD140N6F7 reverse-battery MOSFET\n"
                        "driven by CP. VMOT must still be externally fused.")

    B.power_supply(b.sheet("power", "Power supply"))
    bus = b.sheet("bus", "System bus and CAN")
    B.bus_node(bus)
    B.can_port(bus, "CAN1", "CAN1_TXD", "CAN1_RXD")

    m = b.sheet("mcu", "MCU")
    assign = {
        "PC4": ("BUS_TX", "USART1_TX"), "PC5": ("BUS_RX", "USART1_RX"), "PA12": ("BUS_DE", "USART1_DE"),
        "PB5": ("CAN1_RXD", "FDCAN2_RX"), "PB6": ("CAN1_TXD", "FDCAN2_TX"),
        "PB10": ("VCP_TX", "USART3_TX"), "PB11": ("VCP_RX", "USART3_RX"),
        "PA8": ("HB1_PWM", "TIM1_CH1"), "PA9": ("HB2_PWM", "TIM1_CH2"),
        "PC6": ("HB1_INA", "GPIO_Output"), "PC7": ("HB1_INB", "GPIO_Output"),
        "PC8": ("HB2_INA", "GPIO_Output"), "PC9": ("HB2_INB", "GPIO_Output"),
        "PC10": ("HB1_DIAGA", "GPIO_EXTI"), "PC11": ("HB1_DIAGB", "GPIO_EXTI"),
        "PC12": ("HB2_DIAGA", "GPIO_EXTI"), "PD2": ("HB2_DIAGB", "GPIO_EXTI"),
        "PA2": ("HB1_CS", "ADC1_IN3"), "PA3": ("HB2_CS", "ADC1_IN4"),
        "PA0": ("ENC1_A_MCU", "TIM2_CH1"), "PA1": ("ENC1_B_MCU", "TIM2_CH2"),
        "PA6": ("ENC2_A_MCU", "TIM3_CH1"), "PA7": ("ENC2_B_MCU", "TIM3_CH2"),
        "PB12": ("DO1_CTL", "GPIO_Output"), "PB13": ("DO2_CTL", "GPIO_Output"),
        "PB14": ("DO3_CTL", "GPIO_Output"), "PB15": ("DO4_CTL", "GPIO_Output"),
        "PB4": ("DO_OL", "GPIO_EXTI"), "PA10": ("DO_FLT", "GPIO_EXTI"),
        "PC0": ("ADDR0", "GPIO_Input"), "PC1": ("ADDR1", "GPIO_Input"),
        "PC2": ("ADDR2", "GPIO_Input"), "PC3": ("ADDR3", "GPIO_Input"),
        "PA4": ("LED_RUN", "GPIO_Output"), "PA5": ("LED_FAULT", "GPIO_Output")}
    B.mcu(m, b, MCU, "STM32G474RETx", assign, vcp=("VCP_TX", "VCP_RX"),
          leds={"LED_RUN": "green", "LED_FAULT": "red"}, dip=["ADDR0", "ADDR1", "ADDR2", "ADDR3"])

    hb = b.sheet("hbridge", "H-bridges")
    hb.group("Motor supply VMOT (battery side) and outputs")
    B.conn(hb, ["VMOT", "GND"], "VMOT_IN", MOT_IN)
    hb.add("Diode:SM15T36A", "D", "SM15T36A", {"1": "VMOT", "2": "GND"}, fields=B.st("SM15T36A"))
    B.conn(hb, ["HB1_OUTA", "HB1_OUTB", "HB2_OUTA", "HB2_OUTB"], "MOTORS", MOT)
    for n in (1, 2):
        p = "HB%d" % n
        # VNH5019A-E DocID15701 Figure 4 (option A): reverse-battery N-MOSFET
        # S = VBAT, D = VCC, G = CP; 1 k series on INA/INB/PWM/DIAG; 3.3 k
        # DIAG pull-ups to +5 V (MCU pins PC10/PC11/PC12/PD2 are FT);
        # CS: 1.5 k to GND, 10 k series, 33 nF at the MCU; blocking capacitor C
        # on VCC (note: about 500 uF per 10 A). CS_DIS via 10 k to GND (Table 1).
        hb.group("H-bridge %d (VNH5019A-E, DocID15701 Fig. 4)" % n)
        hb.add("Driver_Motor:VNH5019A-E", "U", "VNH5019A-E", {
            "INA": p + "_INA_R", "INB": p + "_INB_R", "PWM": p + "_PWM_R", "CS_DIS": p + "_CSDIS",
            "VBAT": "VMOT", "VCC": p + "_VCC", "GNDA": "GND", "GNDB": "GND", "CP": p + "_CP",
            "OUTA": p + "_OUTA", "OUTB": p + "_OUTB", "EN/DIAGA": p + "_DIAGA_R", "EN/DIAGB": p + "_DIAGB_R",
            "CS": p + "_ISNS"}, fields=B.st("VNH5019A-E"))
        hb.add("ecu_st:STD140N6F7", "Q", "STD140N6F7", {"G": p + "_CP", "S": "VMOT", "D": p + "_VCC"},
               fields=B.st("STD140N6F7"))
        hb.add("Device:C_Polarized", "C", "470uF/50V", {"1": p + "_VCC", "2": "GND"},
               "Capacitor_SMD:CP_Elec_10x10.5")
        for sig in ("INA", "INB", "PWM", "DIAGA", "DIAGB"):
            B.R(hb, "1k", "%s_%s" % (p, sig), "%s_%s_R" % (p, sig))
        B.R(hb, "3.3k", "+5V", p + "_DIAGA_R")
        B.R(hb, "3.3k", "+5V", p + "_DIAGB_R")
        B.R(hb, "10k", p + "_CSDIS", "GND")
        B.R(hb, "1.5k", p + "_ISNS", "GND")
        B.R(hb, "10k", p + "_ISNS", p + "_CS")
        B.C(hb, "33nF", p + "_CS")

    io = b.sheet("io", "Encoders and outputs")
    io.group("Encoder terminals and supply")
    B.conn(io, ["ENC1_A", "ENC1_B", "ENC2_A", "ENC2_B", "VSENS", "GND"], "ENCODERS")
    B.sensor_supply(io)
    io.group("Encoder input conditioning (fast)")
    for n, net in enumerate(["ENC1_A", "ENC1_B", "ENC2_A", "ENC2_B"], 1):
        B.digital_input(io, n, net, net + "_MCU", fast=True)
    io.group("DO1-DO4 (IPS4260L, supplied from VMOT)")
    B.conn(io, ["DO1", "DO2", "DO3", "DO4"], "DO1-4")
    B.ips4260l(io, "DOA", ["DO%d_CTL" % n for n in range(1, 5)], ["DO%d" % n for n in range(1, 5)],
               "DO_OL", "DO_FLT", "VMOT")
    return b
