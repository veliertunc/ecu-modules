"""IOM - IO Module: 16 digital inputs (12/24 V), 8 protected low-side outputs."""
import blocks as B
from kigen import Board

MCU = "MCU_ST_STM32G4:STM32G474RETx"
DI_PINS = ["PA0", "PA1", "PA2", "PA3", "PA4", "PA5", "PA6", "PA7",
           "PB0", "PB1", "PB2", "PB10", "PB11", "PB12", "PB13", "PB14"]
DO_PINS = ["PC6", "PC7", "PC8", "PC9", "PB15", "PA9", "PA10", "PA11"]


def build(symlib):
    b = Board("iom", "IO Module", symlib, comments=[
        "16x DI 12/24 V (sinking, PNP sensors), 8x DO low-side 0.5 A (IPS4260L)",
        "Supply 9-30 V from the CAN system bus connector; DO field supply VDO 8-30 V on its own terminal"])
    b.root_notes.append("IOM - IO Module\n"
                        "MCU STM32G474RET6. System bus: CAN1 (FDCAN3 PA8/PA15), VIN/GND/CAN_H/CAN_L daisy chain. VCP on USART1 PB6/PB7.\n"
                        "DI: 10k wetting + 47k/10k divider + BAT54S clamp (RULES.md 4.4).\n"
                        "DO: 2x IPS4260L, ILIM 1.0 A, cut-off 1 ms. Loads connect between DOx and VDO.\n"
                        "CAN: L9616 (5 V); FDCAN TX open-drain with 2.2k pull-up to 5 V; FDCAN pins are 5 V tolerant (FT).")

    B.power_supply(b.sheet("power", "Power supply"))
    B.can_port(b.sheet("can", "CAN system bus"), "CAN1", "CAN1_TXD", "CAN1_RXD", bus=("IN", "OUT"))

    m = b.sheet("mcu", "MCU")
    assign = {"PB6": ("VCP_TX", "USART1_TX"), "PB7": ("VCP_RX", "USART1_RX"),
              "PC10": ("DOA_OL", "GPIO_EXTI"), "PC11": ("DOA_FLT", "GPIO_EXTI"),
              "PC12": ("DOB_OL", "GPIO_EXTI"), "PD2": ("DOB_FLT", "GPIO_EXTI"),
              "PC0": ("ADDR0", "GPIO_Input"), "PC1": ("ADDR1", "GPIO_Input"),
              "PC2": ("ADDR2", "GPIO_Input"), "PC3": ("ADDR3", "GPIO_Input"),
              "PC4": ("LED_RUN", "GPIO_Output"), "PC5": ("LED_FAULT", "GPIO_Output"),
              "PA8": ("CAN1_RXD", "FDCAN3_RX"), "PA15": ("CAN1_TXD", "FDCAN3_TX")}
    for n, p in enumerate(DI_PINS, 1):
        assign[p] = ("DI%d_MCU" % n, "GPIO_Input")
    for n, p in enumerate(DO_PINS, 1):
        assign[p] = ("DO%d_CTL" % n, "GPIO_Output")
    B.mcu(m, b, MCU, "STM32G474RETx", assign, vcp=("VCP_TX", "VCP_RX"), leds={"LED_RUN": "green", "LED_FAULT": "red"},
          dip=["ADDR0", "ADDR1", "ADDR2", "ADDR3"])

    di = b.sheet("di", "Digital inputs")
    di.group("Terminals and sensor supply")
    B.conn(di, ["DI%d" % n for n in range(1, 9)], "DI1-8")
    B.conn(di, ["DI%d" % n for n in range(9, 17)], "DI9-16")
    B.conn(di, ["VSENS", "VSENS", "GND", "GND"], "SENSOR_PWR")
    B.sensor_supply(di)
    for n in range(1, 17):
        if n in (1, 9):
            di.group("Input conditioning DI%d-DI%d" % (n, n + 7))
        B.digital_input(di, n, "DI%d" % n, "DI%d_MCU" % n)

    do = b.sheet("do", "Digital outputs")
    do.group("Field supply VDO and terminals")
    B.conn(do, ["VDO", "VDO", "GND", "GND"], "VDO_IN")
    do.add("Diode:SM15T36A", "D", "SM15T36A", {"1": "VDO", "2": "GND"}, fields=B.st("SM15T36A"))
    do.add("Device:C_Polarized", "C", "47uF/63V", {"1": "VDO", "2": "GND"}, B.CP8x10)
    B.conn(do, ["DO%d" % n for n in range(1, 9)], "DO1-8")
    do.group("DO1-DO4 (IPS4260L)")
    B.ips4260l(do, "DOA", ["DO%d_CTL" % n for n in range(1, 5)], ["DO%d" % n for n in range(1, 5)],
               "DOA_OL", "DOA_FLT", "VDO")
    do.group("DO5-DO8 (IPS4260L)")
    B.ips4260l(do, "DOB", ["DO%d_CTL" % n for n in range(5, 9)], ["DO%d" % n for n in range(5, 9)],
               "DOB_OL", "DOB_FLT", "VDO")
    return b
