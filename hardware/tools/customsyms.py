"""Custom ST symbols that are not in the official KiCad 9 library.

Each symbol records where its pinout came from. See RULES.md section 2.
"""
import copy

from kigen import S, effects
from sexpr import find, findall


def _rename(sym, new):
    s = copy.deepcopy(sym)
    old = s[1]
    s[1] = new
    for sub in findall(s, "symbol"):
        sub[1] = new + sub[1][len(old):]
    return s


def _set_prop(sym, name, value, hide=None):
    for p in findall(sym, "property"):
        if p[1] == name:
            p[2] = value
            if hide is not None:
                eff = find(p, "effects")
                h = find(eff, "hide")
                if hide and not h:
                    eff.append([S("hide"), S("yes")])
            return
    sym.insert(_first_sub(sym), [S("property"), name, value, [S("at"), 0, 0, 0], effects(hide=True)])


def _first_sub(sym):
    for n, x in enumerate(sym):
        if isinstance(x, list) and x and x[0] == "symbol":
            return n
    return len(sym)


def _pin(ptype, x, y, ang, name, num, hide=False):
    p = [S("pin"), S(ptype), S("line"), [S("at"), x, y, ang], [S("length"), 2.54]]
    if hide:
        p.append([S("hide"), S("yes")])
    p.append([S("name"), name, effects()])
    p.append([S("number"), num, effects()])
    return p


def st3232(symlib):
    """ST3232: same SO-16 pinout as ST202E/MAX232 family (C1+ 1, VS+ 2, C1- 3,
    C2+ 4, C2- 5, VS- 6, T2OUT 7, R2IN 8, R2OUT 9, T2IN 10, T1IN 11, R1OUT 12,
    R1IN 13, T1OUT 14, GND 15, VCC 16). Graphic taken from the KiCad ST202ExD
    symbol. Verified against ST3232B/C datasheet DocID7454 Rev 12, Figure 1 / Table 2."""
    s = _rename(symlib.flatten("Interface_UART", "ST202ExD"), "ST3232")
    _set_prop(s, "Value", "ST3232")
    _set_prop(s, "Footprint", "Package_SO:SOIC-16_3.9x9.9mm_P1.27mm")
    _set_prop(s, "Datasheet", "https://www.st.com/resource/en/datasheet/st3232b.pdf")
    _set_prop(s, "Description", "3.0-5.5 V RS-232 dual driver/receiver, +/-15 kV ESD, 0.1 uF charge pump, SOIC-16. "
                                "Pinout per DocID7454 Rev 12 Table 2; application circuit Figure 2 / Table 9")
    _set_prop(s, "ki_keywords", "RS232 transceiver ST")
    return s


def tsb572(symlib):
    """TSB572: dual 36 V rail-to-rail op-amp, industry-standard dual SO-8
    pinout (OUT1 1, IN1- 2, IN1+ 3, VCC- 4, IN2+ 5, IN2- 6, OUT2 7, VCC+ 8)."""
    s = _rename(symlib.flatten("Amplifier_Operational", "LM2904"), "TSB572")
    _set_prop(s, "Value", "TSB572")
    _set_prop(s, "Footprint", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm")
    _set_prop(s, "Datasheet", "https://www.st.com/resource/en/datasheet/tsb572.pdf")
    _set_prop(s, "Description", "Dual 36 V, 2.5 MHz rail-to-rail input/output op-amp, SO-8. "
                                "Pinout per DS11248 Rev 9 Figure 2 / Table 2")
    return s


def ips4260l():
    """IPS4260L quad low-side intelligent power switch, HTSSOP-20.
    Pinout from ST DS12305 Rev 7, Table 1 (pin configuration)."""
    name = "IPS4260L"
    body = [S("symbol"), name + "_0_1",
            [S("rectangle"), [S("start"), -12.7, 15.24], [S("end"), 12.7, -15.24],
             [S("stroke"), [S("width"), 0.254], [S("type"), S("default")]], [S("fill"), [S("type"), S("background")]]]]
    pins = [
        _pin("bidirectional", -15.24, 10.16, 0, "IN1", "4"),
        _pin("bidirectional", -15.24, 7.62, 0, "IN2", "5"),
        _pin("bidirectional", -15.24, 5.08, 0, "IN3", "6"),
        _pin("bidirectional", -15.24, 2.54, 0, "IN4", "7"),
        _pin("open_collector", -15.24, -2.54, 0, "OL", "9"),
        _pin("open_collector", -15.24, -5.08, 0, "FLT", "10"),
        _pin("passive", -15.24, -10.16, 0, "ILIM", "12"),
        _pin("passive", -15.24, -12.7, 0, "CoD", "11"),
        _pin("passive", 15.24, 10.16, 180, "VZ", "3"),
        _pin("passive", 15.24, 10.16, 180, "VZ", "18", hide=True),
        _pin("open_collector", 15.24, 5.08, 180, "OUT1", "17"),
        _pin("open_collector", 15.24, 2.54, 180, "OUT2", "16"),
        _pin("open_collector", 15.24, 0, 180, "OUT3", "15"),
        _pin("open_collector", 15.24, -2.54, 180, "OUT4", "14"),
        _pin("power_in", 0, 17.78, 270, "VCC", "13"),
        _pin("power_in", -2.54, -17.78, 90, "PGND", "1"),
        _pin("passive", -2.54, -17.78, 90, "PGND", "2", hide=True),
        _pin("passive", -2.54, -17.78, 90, "PGND", "19", hide=True),
        _pin("passive", -2.54, -17.78, 90, "PGND", "20", hide=True),
        _pin("power_in", 2.54, -17.78, 90, "SGND", "8"),
        _pin("passive", 2.54, -17.78, 90, "SGND", "21", hide=True),
    ]
    units = [S("symbol"), name + "_1_1"] + pins
    return [S("symbol"), name, [S("exclude_from_sim"), S("no")], [S("in_bom"), S("yes")], [S("on_board"), S("yes")],
            [S("property"), "Reference", "U", [S("at"), -12.7, 16.51, 0], effects(justify="left bottom")],
            [S("property"), "Value", name, [S("at"), 2.54, 16.51, 0], effects(justify="left bottom")],
            [S("property"), "Footprint", "Package_SO:HTSSOP-20-1EP_4.4x6.5mm_P0.65mm_EP2.85x4mm",
             [S("at"), 0, -20.32, 0], effects(hide=True)],
            [S("property"), "Datasheet", "https://www.st.com/resource/en/datasheet/ips4260l.pdf",
             [S("at"), 0, -22.86, 0], effects(hide=True)],
            [S("property"), "Description", "Quad low-side intelligent power switch, 8-50 V, 0.5 A/ch, HTSSOP-20 "
                                           "(pinout DS12305 Rev 7 Table 1; EP = SGND)",
             [S("at"), 0, -25.4, 0], effects(hide=True)],
            [S("property"), "ki_keywords", "low side switch PLC output ST", [S("at"), 0, 0, 0], effects(hide=True)],
            body, units, [S("embedded_fonts"), S("no")]]


def std140n6f7(symlib):
    """STD140N6F7 60 V 3.8 mOhm N-MOSFET, DPAK (G 1, D 2/tab, S 3) - same ST DPAK
    pinout as the KiCad STD7NK40Z symbol. Used as the VNH5019A-E reverse-battery
    switch (DocID15701 Figure 4)."""
    s = _rename(symlib.flatten("Transistor_FET", "STD7NK40Z"), "STD140N6F7")
    _set_prop(s, "Value", "STD140N6F7")
    _set_prop(s, "Footprint", "Package_TO_SOT_SMD:TO-252-2")
    _set_prop(s, "Datasheet", "https://www.st.com/resource/en/datasheet/std140n6f7.pdf")
    _set_prop(s, "Description", "80 A Id, 60 V Vds, 3.8 mOhm max at Vgs 10 V, N-Channel STripFET F7 MOSFET, DPAK")
    return s


def l9616():
    """L9616 high-speed CAN transceiver, SO-8. Pinout from ST DocID7425 Rev 3,
    Table 2 (1 TXO, 2 GND, 3 VS, 4 RXO, 5 RX1, 6 C_L, 7 C_H, 8 ASC)."""
    name = "L9616"
    body = [S("symbol"), name + "_0_1",
            [S("rectangle"), [S("start"), -7.62, 7.62], [S("end"), 7.62, -7.62],
             [S("stroke"), [S("width"), 0.254], [S("type"), S("default")]], [S("fill"), [S("type"), S("background")]]]]
    pins = [
        _pin("input", -10.16, 5.08, 0, "TXO", "1"),
        _pin("output", -10.16, 2.54, 0, "RXO", "4"),
        _pin("input", -10.16, -2.54, 0, "ASC", "8"),
        _pin("output", -10.16, -5.08, 0, "RX1", "5"),
        _pin("bidirectional", 10.16, 2.54, 180, "C_H", "7"),
        _pin("bidirectional", 10.16, -2.54, 180, "C_L", "6"),
        _pin("power_in", 0, 10.16, 270, "VS", "3"),
        _pin("power_in", 0, -10.16, 90, "GND", "2"),
    ]
    return [S("symbol"), name, [S("exclude_from_sim"), S("no")], [S("in_bom"), S("yes")], [S("on_board"), S("yes")],
            [S("property"), "Reference", "U", [S("at"), -7.62, 8.89, 0], effects(justify="left bottom")],
            [S("property"), "Value", name, [S("at"), 1.27, 8.89, 0], effects(justify="left bottom")],
            [S("property"), "Footprint", "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm", [S("at"), 0, -12.7, 0],
             effects(hide=True)],
            [S("property"), "Datasheet", "https://www.st.com/resource/en/datasheet/l9616.pdf",
             [S("at"), 0, -15.24, 0], effects(hide=True)],
            [S("property"), "Description", "Automotive high-speed CAN transceiver, ISO 11898, 1 Mbaud, VS 4.5-5.5 V, "
                                           "SO-8 (pinout DocID7425 Rev 3 Table 2)", [S("at"), 0, -17.78, 0],
             effects(hide=True)],
            [S("property"), "ki_keywords", "CAN transceiver ST", [S("at"), 0, 0, 0], effects(hide=True)],
            body, [S("symbol"), name + "_1_1"] + pins, [S("embedded_fonts"), S("no")]]


def register(symlib):
    """Create custom symbols if they are not in ecu_st.kicad_sym yet."""
    if "ecu_st:ST3232" not in symlib.custom:
        symlib.add_custom("ST3232", st3232(symlib))
    if "ecu_st:TSB572" not in symlib.custom:
        symlib.add_custom("TSB572", tsb572(symlib))
    if "ecu_st:STD140N6F7" not in symlib.custom:
        symlib.add_custom("STD140N6F7", std140n6f7(symlib))
    if "ecu_st:L9616" not in symlib.custom:
        symlib.add_custom("L9616", l9616())
    if "ecu_st:IPS4260L" not in symlib.custom:
        symlib.add_custom("IPS4260L", ips4260l())
