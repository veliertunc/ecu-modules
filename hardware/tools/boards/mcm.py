"""MCM - Master Controller Module: system bus master (2 segments), RS-232 service port, USB."""
import blocks as B
from kigen import Board

MCU = "MCU_ST_STM32G4:STM32G474VETx"


def build(symlib):
    b = Board("mcm", "Master Controller Module", symlib, comments=[
        "STM32G474VET6, 2 system bus segments (STR485), 3x CAN (L9616), RS-232 service (ST3232), USB",
        "Configuration EEPROM M24C02, 32.768 kHz RTC crystal"])
    b.root_notes.append("MCM - Master Controller Module\n"
                        "MCU STM32G474VET6 (LQFP-100).\n"
                        "BUS1: USART2 PA2/PA3, DE PA1.  BUS2: USART3 PB10/PB11, DE PB14.  SLR on PE8/PE9.\n"
                        "Service RS-232: UART4 PC10/PC11, RTS PA15, CTS PB7.  VCP: LPUART1 PC1/PC0.\n"
                        "USB FS device PA11/PA12 (USBLC6-2SC6).  EEPROM M24C02 on I2C3 PC8/PC9.\n"
                        "CAN1: FDCAN1 PD0/PD1, CAN2: FDCAN2 PB5/PB6, CAN3: FDCAN3 PA8/PB4. L9616 on own +5V_CAN buck;\n"
                        "FDCAN TX open-drain with 2.2k pull-up to 5 V (FT pins).\n"
                        "VIN from J_PWR is passed to both bus connectors to supply the slave modules:\n"
                        "the upstream supply must be fused for the whole system.")

    pw = b.sheet("power", "Power supply")
    pw.group("Power input")
    B.conn(pw, ["VIN", "GND"], "PWR_IN")
    B.power_supply(pw, fuse="1.1A", can_rail=True)

    m = b.sheet("mcu", "MCU")
    assign = {
        "PA2": ("BUS1_TX", "USART2_TX"), "PA3": ("BUS1_RX", "USART2_RX"), "PA1": ("BUS1_DE", "USART2_DE"),
        "PB10": ("BUS2_TX", "USART3_TX"), "PB11": ("BUS2_RX", "USART3_RX"), "PB14": ("BUS2_DE", "USART3_DE"),
        "PE8": ("BUS1_SLR", "GPIO_Output"), "PE9": ("BUS2_SLR", "GPIO_Output"),
        "PC10": ("RS232_TX", "UART4_TX"), "PC11": ("RS232_RX", "UART4_RX"),
        "PA15": ("RS232_RTS", "UART4_RTS"), "PB7": ("RS232_CTS", "UART4_CTS"),
        "PC1": ("VCP_TX", "LPUART1_TX"), "PC0": ("VCP_RX", "LPUART1_RX"),
        "PA11": ("USB_DM", "USB_DM"), "PA12": ("USB_DP", "USB_DP"),
        "PC8": ("I2C_SCL", "I2C3_SCL"), "PC9": ("I2C_SDA", "I2C3_SDA"),
        "PE0": ("LED_RUN", "GPIO_Output"), "PE1": ("LED_FAULT", "GPIO_Output"),
        "PE2": ("LED_BUS1", "GPIO_Output"), "PE3": ("LED_BUS2", "GPIO_Output"),
        "PE4": ("MODE0", "GPIO_Input"), "PE5": ("MODE1", "GPIO_Input"),
        "PE6": ("MODE2", "GPIO_Input"), "PE7": ("MODE3", "GPIO_Input"),
        "PD0": ("CAN1_RXD", "FDCAN1_RX"), "PD1": ("CAN1_TXD", "FDCAN1_TX"),
        "PB5": ("CAN2_RXD", "FDCAN2_RX"), "PB6": ("CAN2_TXD", "FDCAN2_TX"),
        "PA8": ("CAN3_RXD", "FDCAN3_RX"), "PB4": ("CAN3_TXD", "FDCAN3_TX")}
    B.mcu(m, b, MCU, "STM32G474VETx", assign, lse=True, vcp=("VCP_TX", "VCP_RX"),
          leds={"LED_RUN": "green", "LED_FAULT": "red", "LED_BUS1": "yellow", "LED_BUS2": "yellow"},
          dip=["MODE0", "MODE1", "MODE2", "MODE3"])

    bus = b.sheet("bus", "System bus segments")
    B.bus_node(bus, "BUS1", ("OUT",), slr="BUS1_SLR")
    B.bus_node(bus, "BUS2", ("OUT",), slr="BUS2_SLR")

    cn = b.sheet("can", "CAN ports")
    for n in (1, 2, 3):
        B.can_port(cn, "CAN%d" % n, "CAN%d_TXD" % n, "CAN%d_RXD" % n, vs="+5V_CAN")

    sv = b.sheet("service", "Service interfaces")
    B.rs232_port(sv, "RS232")
    sv.group("USB FS device")
    sv.add("Connector:USB_B_Micro", "J", "USB", {"VBUS": "USB_VBUS", "D+": "USB_DP", "D-": "USB_DM", "ID": "NC",
                                                 "GND": "GND", "Shield": "GND"},
           "Connector_USB:USB_Micro-B_Molex_47346-0001")
    sv.add("Power_Protection:USBLC6-2SC6", "U", "USBLC6-2SC6", {"I/O1": "USB_DP", "I/O2": "USB_DM",
                                                                 "VBUS": "USB_VBUS", "GND": "GND"},
           fields=B.st("USBLC6-2SC6"))
    B.C(sv, "100nF", "USB_VBUS")    # DS4260 Figure 13: VBUS capacitor, device side
    sv.group("Configuration EEPROM (M24C02)")
    sv.add("Memory_EEPROM:M24C02-WMN", "U", "M24C02-WMN6TP", {"E0": "GND", "E1": "GND", "E2": "GND",
                                                               "VSS": "GND", "VCC": "+3V3", "SDA": "I2C_SDA",
                                                               "SCL": "I2C_SCL", "~{WC}": "GND"},
           fields=B.st("M24C02-WMN6TP"))
    B.R(sv, "4.7k", "+3V3", "I2C_SCL")
    B.R(sv, "4.7k", "+3V3", "I2C_SDA")
    B.C(sv, "100nF", "+3V3")
    return b
