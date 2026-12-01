"""Minimal S-expression reader/writer for KiCad files (no external deps)."""
import re

_TOKEN = re.compile(r'\s*(?:(\()|(\))|("(?:[^"\\]|\\.)*")|([^\s()"]+))')


class Sym(str):
    """Bare (unquoted) atom, e.g. yes / no / input / passive."""


def parse(text):
    stack, cur = [], []
    pos, n = 0, len(text)
    while pos < n:
        m = _TOKEN.match(text, pos)
        if not m:
            if text[pos:].strip() == "":
                break
            raise ValueError("parse error at offset %d" % pos)
        pos = m.end()
        if m.group(1):
            stack.append(cur)
            cur = []
        elif m.group(2):
            done = cur
            cur = stack.pop()
            cur.append(done)
        elif m.group(3) is not None:
            s = m.group(3)[1:-1]
            s = re.sub(r'\\(.)', lambda mm: {"n": "\n"}.get(mm.group(1), mm.group(1)), s)
            cur.append(s)
        else:
            cur.append(Sym(m.group(4)))
    return cur[0] if len(cur) == 1 else cur


def _q(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def _atom(x):
    if isinstance(x, Sym):
        return str(x)
    if isinstance(x, bool):
        return "yes" if x else "no"
    if isinstance(x, float):
        s = ("%.4f" % x).rstrip("0").rstrip(".")
        return "0" if s in ("-0", "") else s
    if isinstance(x, int):
        return str(x)
    return _q(str(x))


def dumps(node, indent=0):
    if not isinstance(node, list):
        return _atom(node)
    if not node:
        return "()"
    i = 0
    head = []
    while i < len(node) and not isinstance(node[i], list):
        head.append(_atom(node[i]))
        i += 1
    rest = node[i:]
    if not rest:
        return "(" + " ".join(head) + ")"
    # short, flat-ish children on one line
    if all(not any(isinstance(y, list) for y in x) for x in rest) and len(rest) <= 2 and \
            sum(len(dumps(x)) for x in rest) < 60:
        return "(" + " ".join(head + [dumps(x) for x in rest]) + ")"
    pad = "\t" * (indent + 1)
    out = "(" + " ".join(head)
    for x in rest:
        out += "\n" + pad + dumps(x, indent + 1)
    return out + "\n" + "\t" * indent + ")"


def find(node, key):
    for x in node:
        if isinstance(x, list) and x and x[0] == key:
            return x
    return None


def findall(node, key):
    return [x for x in node if isinstance(x, list) and x and x[0] == key]
