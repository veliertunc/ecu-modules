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
                        "Encoders on TIM2 and TIM3 in encoder mode. System bus on USART1, debug VCP on USART3.\n"
                        "TODO(verify): VNH5019A-E reverse-battery MOSFET (CP pin) is not fitted; VMOT must be\n"
                        "externally fused and polarity protected.")

    B.power_supply(b.sheet("power", "Power supply"))
    B.bus_node(b.sheet("bus", "System bus"))

    m = b.sheet("mcu", "MCU")
    assign = {
        "PB6": ("BUS_TX", "USART1_TX"), "PB7": ("BUS_RX", "USART1_RX"), "PA12": ("BUS_DE", "USART1_DE"),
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
        "PB4": ("DO_OL", "GPIO_EXTI"), "PB5": ("DO_FLT", "GPIO_EXTI"),
        "PC0": ("ADDR0", "GPIO_Input"), "PC1": ("ADDR1", "GPIO_Input"),
        "PC2": ("ADDR2", "GPIO_Input"), "PC3": ("ADDR3", "GPIO_Input"),
        "PC4": ("LED_RUN", "GPIO_Output"), "PC5": ("LED_FAULT", "GPIO_Output")}
    B.mcu(m, b, MCU, "STM32G474RETx", assign, vcp=("VCP_TX", "VCP_RX"),
          leds={"LED_RUN": "green", "LED_FAULT": "red"}, dip=["ADDR0", "ADDR1", "ADDR2", "ADDR3"])

    hb = b.sheet("hbridge", "H-bridges")
    hb.group("Motor supply VMOT and outputs")
    B.conn(hb, ["VMOT", "GND"], "VMOT_IN", MOT_IN)
    hb.add("Diode:SM15T36A", "D", "SM15T36A", {"1": "VMOT", "2": "GND"}, fields=B.st("SM15T36A"))
    hb.add("Device:C_Polarized", "C", "470uF/50V", {"1": "VMOT", "2": "GND"}, "Capacitor_SMD:CP_Elec_10x10.5")
    B.conn(hb, ["HB1_OUTA", "HB1_OUTB", "HB2_OUTA", "HB2_OUTB"], "MOTORS", MOT)
    for n in (1, 2):
        p = "HB%d" % n
        hb.group("H-bridge %d (VNH5019A-E)" % n)
        hb.add("Driver_Motor:VNH5019A-E", "U", "VNH5019A-E", {
            "INA": p + "_INA", "INB": p + "_INB", "PWM": p + "_PWM", "CS_DIS": "GND",
            "VBAT": "VMOT", "VCC": "VMOT", "GNDA": "GND", "GNDB": "GND", "CP": "NC",
            "OUTA": p + "_OUTA", "OUTB": p + "_OUTB", "EN/DIAGA": p + "_DIAGA", "EN/DIAGB": p + "_DIAGB",
            "CS": p + "_CS"}, fields=B.st("VNH5019A-E"))
        B.R(hb, "4.7k", "+3V3", p + "_DIAGA")
        B.R(hb, "4.7k", "+3V3", p + "_DIAGB")
        B.R(hb, "1.5k", p + "_CS", "GND")
        B.C(hb, "10nF", p + "_CS")
        B.C(hb, "100nF/50V", "VMOT", fp=B.C0805)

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
