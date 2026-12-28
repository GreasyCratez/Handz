"""One ordered contract for Handz: the parameter list (order and ids are permanent once released), the page and Q-Link
column of each parameter, and src/hz_params.h for the engine. tools/make_skin.py imports it to draw the skin.

    python tools/panel.py        writes src/hz_params.h and refreshes plugin.json
"""
import json, pathlib

VERSION = "0.2.0"
UID = "Hndz"
DESCRIPTION = ("Modelled hand percussion: four seats at the table, twenty-five instruments from conga, djembe and tabla to "
               "udu, cajon, shakers, bells and hand claps, each with four strokes worked out from how the hand meets it. "
               "Sixteen pads are the whole table. Touch the skins on the screen, press them to bend them, roll, flam, and "
               "let the circle play along in any of twenty-four grooves.")
root = pathlib.Path(__file__).resolve().parents[1]

INSTR = ["Quinto", "Conga", "Tumba", "Bongo High", "Bongo Low", "Djembe", "Dunun", "Tabla High", "Tabla Low", "Cajon", "Udu",
         "Frame Drum", "Pandeiro", "Darbuka", "Talking Drum", "Shaker", "Maracas", "Cabasa", "Tambourine", "Sleigh Bells",
         "Claves", "Cowbell", "Guiro", "Triangle", "Hands"]
PATTERNS = ["Tumbao", "Martillo", "Kuku Style", "Djole Style", "Teental", "Keherwa", "Maqsum", "Baladi", "Saidi", "Samba Pandeiro",
            "Cajon Pop", "Rumba Cajon", "Bossa Shaker", "Six Eight", "Rumba Clave", "Son Clave", "Cascara", "Bembe Style",
            "Ayoub", "Frame Walk", "Cumbia Style", "Funk Hands", "Heartbeat", "Slow Rain"]
STARTS = ["Off", "Key", "With Song"]
SYNCS = ["Song", "Own"]
FILLS = ["Off", "Every 8", "Every 4", "Every 2"]
MUTE = ["Play", "Mute"]
WHEELS = ["Press", "Roll", "Off"]
ATOUCH = ["Press", "Off"]
ROLLS = ["Off", "Press", "Hold"]
SEATS = ["A", "B", "C", "D"]
KSTROKE = ["Open", "Low", "Slap", "Ghost", "By Touch"]
ETIMES = ["1/16", "1/8 T", "1/8", "1/8 D", "1/4", "1/4 D", "1/2", "Slap", "Tape"]
NSEATS = 4

pages = {}      # page -> list of columns, each (caption, [parameter indices])
params = []     # (id, name, default, lo, hi, unit, kind, choices, decimals)
slots = []


def page(label):
    global cols
    cols = pages.setdefault(label, [])


def col(caption):
    global slots
    slots = []
    cols.append((caption, slots))


def add(id, name, val, lo=0, hi=100, unit="%", kind="float", choices=None, dec=0):
    slots.append(len(params))
    params.append((id, name, val, lo, hi, unit, kind, choices, dec))


def again(*ids):
    """parameters shown in a second place"""
    for id in ids:
        slots.append(("ref", id))


def both(id, name, val=0):
    add(id, name, val, -100, 100, "")


def choice(id, name, opts, index=0):
    add(id, name, index, 0, len(opts) - 1, "", "choice", opts)


def whole(id, name, val, lo, hi, unit=""):
    add(id, name, val, lo, hi, unit, "int")


# Parameter 0 is the master volume: the MPC nudges parameter 0 on every load. It is drawn on SPACE (OUT).
add("volume", "Volume", -8, -40, 6, "dB", dec=1)

page("PLAY")
col("SEATS")
for _s, _d in zip(SEATS, ["Conga", "Bongo High", "Dunun", "Shaker"]):
    choice("inst" + _s.lower(), "Seat %s" % _s, INSTR, INSTR.index(_d))
col("HANDS")
both("skin", "Skin")                                 # softer or harder skins and hands, all four seats
both("ring", "Ring")                                 # everything rings shorter or longer
add("pdepth", "Press Depth", 70)                     # how far pressing bends the skins
add("room", "Room", 20)

page("SEATS")
for _s in SEATS:
    col("SEAT " + _s)
    l = _s.lower()
    whole("tune" + l, _s + " Tune", 0, -24, 24, "st")
    both("ring" + l, _s + " Ring")
    add("level" + l, _s + " Level", 0, -18, 6, "dB", dec=1)
    both("pan" + l, _s + " Pan", {"A": -30, "B": 28, "C": -12, "D": 46}[_s])

page("SKIN")
for _s in SEATS:
    col("SKIN " + _s)
    l = _s.lower()
    both("tone" + l, _s + " Skin")                   # this seat's skin: soft and dark or hard and bright
    both("spot" + l, _s + " Spot")                   # the hand lands nearer the middle (-) or the edge (+)
    add("damp" + l, _s + " Damp", 0)                 # a cloth on the skin
    add("body" + l, _s + " Body", 50)                # the air and shell of this instrument

page("PRESS")
col("PRESSURE")
again("pdepth")
add("pglide", "Press Glide", 70, 5, 500, "ms", "log")
choice("wheel", "Mod Wheel", WHEELS, 0)
choice("atouch", "Aftertouch", ATOUCH, 0)
col("ROLL")
choice("roll", "Roll", ROLLS, 0)                     # Press: leaning on a held pad rolls it; Hold: every held pad rolls
add("rrate", "Roll Speed", 13, 8, 20, "Hz", "log", dec=1)
add("rloose", "Roll Loose", 30)
add("flam", "Flam", 0, 0, 60, "ms")
col("HANDS")
add("hmatch", "Hand Match", 60)                      # left and right hand alike
add("human", "Human", 40)                            # no two strokes alike
add("dyn", "Dynamics", 75)
both("curve", "Touch Curve")
col("KEYS")
choice("kseat", "Keys Seat", SEATS, 0)               # notes from C3 up play this seat in tune
choice("kstroke", "Keys Stroke", KSTROKE, 0)
whole("trans", "Transpose", 0, -24, 24, "st")
add("tune", "Fine Tune", 0, -100, 100, "ct")

page("CIRCLE")
col("GROOVE")
choice("pattern", "Pattern", PATTERNS, 0)
choice("start", "Start", STARTS, 0)
choice("gsync", "Tempo Sync", SYNCS, 0)
add("gtempo", "Own Tempo", 100, 40, 220, "BPM")
col("SHAPE")
add("density", "Density", 50)                        # below 50 leaves notes out, above it adds ghosts
add("swing", "Swing", 0)
add("feel", "Feel", 80)                              # how much of the pattern's own timing
choice("fill", "Fill", FILLS, 2)
col("PLAYERS")
add("ghuman", "Loose", 35)
add("glevel", "Groove Level", 0, -18, 6, "dB", dec=1)
add("accent", "Accent", 55)
add("gpress", "Lean", 30)                            # the low hand presses its skin now and then
col("MUTES")
for _s in SEATS:
    choice("mute" + _s.lower(), "Mute %s" % _s, MUTE, 0)

page("TABLE")
col("TABLE")
add("symp", "Sympathy", 25)                          # the drums excite each other
add("thump", "Thump", 18)                            # the wooden table
add("wood", "Table Tone", 45)
add("spread", "Width", 70, 0, 150)                   # how far apart the four seats sit
col("MICS")
add("close", "Close Mic", 85)
add("rmic", "Room Mics", 20)
add("mdist", "Distance", 40)
add("prox", "Weight", 30)                            # bass of a mic held near

page("COLOUR")
col("DRIVE")
add("drive", "Drive", 0)
add("bass", "Bass", 0, -12, 12, "dB", dec=1)
add("treble", "Treble", 0, -12, 12, "dB", dec=1)
add("squeeze", "Squeeze", 15)
col("TAPE")
add("tape", "Tape", 0)                               # how much of the old machine
add("wow", "Wow", 30)
add("hiss", "Hiss", 20)
add("hcut", "High Cut", 7000, 900, 18000, "Hz", "log")

page("SPACE")
col("ROOM")
again("room")
add("rsize", "Room Size", 40)
add("rdamp", "Room Damp", 50)
add("air", "Room Air", 30)
col("ECHO")
add("emix", "Echo", 0)
choice("etime", "Echo Time", ETIMES, 3)
add("efb", "Echo Repeat", 30, 0, 90)
add("etone", "Echo Tone", 45)
col("OUT")
again("volume")
add("width", "Stereo", 100, 0, 200)

# Screen parameters, after the sound. Not on a Q-Link, not automatable, no text. The finger sets the first two; the engine
# sets the four ripples.
LEVELS = 4                                           # pictures of a ripple: none, and three rings
page("LIVE")
col("LIVE")
add("padx", "Finger X", 0.5, 0, 1, "", dec=4)
add("pady", "Finger Y", 0, 0, 1, "", dec=4)
for _s in SEATS:
    add("rip" + _s.lower(), "Ripple " + _s, 0, 0, 1, "")

# Remap (the PADS page), after everything before it. "learn": 0 nothing, 1..16 waiting for a pad for that sound, 17 reset all.
# "pad..": only shows which pad plays a sound; the map itself is in the plugin's state (and pads.dat beside the plugin).
# Sound n is what note 36+n plays as built: column = seat, rows from the bottom = Low, Open, Slap, Ghost.
ART_NAMES = [s + " " + k for k in ["Low", "Open", "Slap", "Ghost"] for s in SEATS]
NO_PAD = 128
page("PADS")
col("PADS")
choice("learn", "Learn", ["Off"] + ART_NAMES + ["Reset All"], 0)
for _k, _n in enumerate(ART_NAMES):
    add("pad" + str(_k), "Pad " + _n, 36 + _k, 0, NO_PAD, "", "int")

ID = {p[0]: i for i, p in enumerate(params)}
assert len(ID) == len(params)
for _cols in pages.values():
    for _, s in _cols:
        s[:] = [ID[x[1]] if isinstance(x, tuple) else x for x in s]
SOUND = ID["padx"]
TABS = [("PLAY", 0, 0), ("SEATS", 0, 1), ("SKIN", 1, 0), ("PRESS", 1, 1), ("CIRCLE", 2, 0), ("TABLE", 3, 0), ("COLOUR", 4, 0), ("SPACE", 4, 1), ("PADS", 5, 0)]


def generate():
    import panel_geom as G
    p = {"name": "Handz", "manufacturer": "GreasyCratez", "author": "GreasyCratez", "version": VERSION, "sdk-version": "1.2", "format": "vst2",
         "kind": "instrument", "uid": UID, "numInputs": 0, "numOutputs": 2, "category": "Drums",
         "file32": "VST/handz-arm32.so", "file64": "VST/handz-arm64.so", "description": DESCRIPTION,
         "url": "https://greasy.wtf/cratez", "license": "MIT"}
    (root / "plugin.json").write_text(json.dumps(p, indent=2) + "\n", newline="\n")
    px, py, pw, ph = G.PAD
    seats = ["{%.1ff, %.1ff, %.1ff, %.1ff, %.1ff, %.1ff}" % (cx - px, cy - py, G.RADIUS, gx - px, gy - py, G.GHOST_R)
             for (cx, cy), (gx, gy) in zip(G.seat_centres(), G.ghost_spots())]
    src = ["// Written by tools/panel.py: do not edit. The order and the ids are permanent.", "#pragma once",
           '#include "mpc_plugin.h"', "namespace hz {", "enum Param { " + ", ".join("k" + a[0] for a in params) + ", Count };",
           "constexpr int kSound = k%s, kLevels = %d, kInstruments = %d, kPatterns = %d;" % (params[SOUND][0], LEVELS, len(INSTR), len(PATTERNS)),
           "// the four drums on the screen, in pixels of the touch pad (y down): centre, radius, the ghost button and its radius",
           "constexpr float kPadW = %.1ff, kPadH = %.1ff;" % (pw, ph),
           "struct ScreenSeat { float x, y, r, gx, gy, gr; };",
           "constexpr ScreenSeat screenSeat[4] = {" + ", ".join(seats) + "};",
           "inline mpc::Param descriptor(int i) {", "    switch (i) {"]
    for i, (id, name, v, lo, hi, u, k, c, dec) in enumerate(params):
        a = '%s,%s,%s,""' % (lo, hi, v)              # the unit is part of the value's text, so no host shows it twice
        if k in ("float", "log"):
            a += ",%d" % dec
        if k == "choice":
            a = "{" + ",".join(json.dumps(t) for t in c) + "}," + str(v)
        src.append('    case %d: return mpc::%sParam("%s","%s",%s);' % (i, k, id, name, a))
    (root / "src/hz_params.h").write_text("\n".join(src + ["    default: return {};", "    }", "}",
        "constexpr const char* unitOf[] = {" + ",".join('"%s"' % p[5] for p in params) + "};", "}"]) + "\n", newline="\n")
    print("panel: %d parameters (%d sound), %d pages" % (len(params), SOUND, len(TABS)))


if __name__ == "__main__":
    generate()
