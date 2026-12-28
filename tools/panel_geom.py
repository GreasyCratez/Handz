"""panel_geom.py - where everything sits on Handz's eight pages, in final screen pixels (1280 x 628).

The print painter (panel_paint.py), the Blender bakes (render_plates.py), the engine's touch map (panel.py) and the skin
(make_skin.py) all read this one file, so the art, the hardware and the touch areas cannot drift apart.

The bake's camera is orthographic and tilted TILT degrees, so a rectangle on the panel stays a rectangle on the screen
and a point of the panel's top lands exactly where it is written here. Only things that stand up shift upwards, by
height * sin(TILT) * PPU pixels.

The instrument: a warm clay (terracotta) satin panel with dark brown print, rope and leather on the cheeks, black knobs with
bronze collars, dark glass read-outs. PLAY has the four drums seen from above, two rows of two, each ringed in its seat's colour.
"""
import math
import os

import panel

W, H = 1280, 628
PPU = 100.0
TILT = 15.0
CT = math.cos(math.radians(TILT))
PANEL_Z = 0.42
CHEEK = 36
KNOB = (0.33, 0.37)
CAP = 0.56
SWEEP = 270.0

HEADER_Y = 32
RULE_Y = 57
COL_TOP, COL_BOT = 64, 620
TAB_H = 26
ROW0, PITCH, CELL_H = 98, 129, 124
WIN_H = 42

# ---- the colours every tool shares (RGB) -----------------------------------------------------------------------------
CREAM = (212, 156, 118)           # the panel as painted: warm clay (called CREAM for the shared tools' sake)
INK = (42, 22, 14)                # dark brown print
SOFT = (80, 46, 32)               # notes, the page's description
RULE = (146, 96, 70)              # thin lines
TAB = (84, 44, 28)                # a column's title tab
TAB_TEXT = (250, 234, 212)
BRONZE = (176, 128, 72)
ACCENT = (250, 236, 206)          # the focus outline; the zero of a knob that goes both ways
WARM = (250, 236, 214)            # live text on dark glass
# the seats' colours, on every page: indigo, saffron, leaf green, brick red
SEAT_COL = [(62, 56, 132), (222, 150, 24), (58, 118, 58), (158, 46, 34)]
SEAT_TEXT = [(246, 240, 255), (44, 24, 4), (238, 250, 232), (255, 236, 228)]


def columns_x(page):
    """(x of the first column, column width, gap)."""
    return (724, 254, 8) if page == "PLAY" else (44, 292, 8)


def cell_rect(page, c, r):
    x0, w, gap = columns_x(page)
    x = x0 + (w + gap) * c
    return (x + 5, ROW0 + PITCH * r, x + w - 5, ROW0 + PITCH * r + CELL_H)


def parts(cell):
    """Where a cell's parts are: knob centre on the panel, the name's left-middle point, the read-out's glass."""
    x0, y0, x1, y1 = cell
    return dict(knob=(x0 + 50, y0 + 66), name=(x0 + 101, y0 + 36), window=(x0 + 93, y0 + 56, x1 - 6, y0 + 56 + WIN_H))


# ---- PLAY's left side: the four drums -------------------------------------------------------------------------------
LIVE_FRAME = (44, COL_TOP, 716, COL_BOT)
PAD = (48, 94, 664, 524)          # the touch pad: x0, y0, width, height
CELL_W, CELL_HH = PAD[2] // 2, PAD[3] // 2
PIC = 224                         # a drum's picture
RADIUS = 108.0                    # its touch circle
GHOST_R = 36.0


def seat_centres():
    return [(PAD[0] + CELL_W * (k % 2) + CELL_W // 2 - 14, PAD[1] + CELL_HH * (k // 2) + PIC // 2 + 4) for k in range(4)]


def ghost_spots():
    return [(cx + 138, cy + 84) for cx, cy in seat_centres()]


def name_box(k):
    cx, cy = seat_centres()[k]
    return (cx - 90, cy + PIC // 2 + 2, 180, 26)


# ---- what is on each page -------------------------------------------------------------------------------------------
PAGES = [t[0] for t in panel.TABS]
SUBTITLE = {
    "PLAY": "middle low, edge open, rim slap",
    "SEATS": "tune, ring, level and place of the four",
    "SKIN": "how each skin and body answers",
    "PRESS": "pressure, rolls, hands and keys",
    "CIRCLE": "the circle plays along",
    "TABLE": "the table and the microphones",
    "COLOUR": "drive and an old tape",
    "SPACE": "room, echo and output",
    "PADS": "tap a sound, then hit the pad you want for it",
}
NOTES = {
    "TABLE": [(2, "THE PADS", ["Sixteen pads are the whole table. Column = seat A B C D.",
                               "Rows from the bottom: Low, Open, Slap, Ghost.",
                               "Press a pad and lean: the skin bends up."]),
              (3, "THE CIRCLE", ["Key start: B0 or A#0 starts and stops the groove.",
                                 "Keys from E2 up play the Keys Seat in tune; C3 is its own pitch."])],
    "SPACE": [(3, "NOTES", ["Room is the same knob as on PLAY.", "Stereo at 0 % is mono."])],
    "COLOUR": [(2, "SKINS", ["Tabla High on A and Tabla Low on B make a pair.",
                             "Udu: press to open the hole and the air note slides up."]),
               (3, "SHAKERS", ["Low is the pull back, Open the push.",
                               "Hold a pad with Roll on Hold to keep it going."])],
}
NOTE_SIZE, NOTE_PITCH, NOTE_GAP = 23, 30, 17

PREFIX = ("Roll ", "Press ", "Echo ", "Room ", "Keys ", "Mod ")
NAMES = {"insta": "SEAT A", "instb": "SEAT B", "instc": "SEAT C", "instd": "SEAT D", "pdepth": "PRESS", "room": "ROOM", "skin": "SKIN",
         "rrate": "SPEED", "rloose": "LOOSE", "pglide": "GLIDE", "wheel": "MOD WHEEL", "kseat": "SEAT", "kstroke": "STROKE",
         "gsync": "SYNC", "gtempo": "OWN TEMPO", "glevel": "LEVEL", "gpress": "LEAN", "ghuman": "LOOSE", "spread": "WIDTH",
         "close": "CLOSE MIC", "rmic": "ROOM MICS", "mdist": "DISTANCE", "prox": "WEIGHT", "width": "STEREO", "roll": "MODE",
         "rsize": "SIZE", "rdamp": "DAMP", "air": "AIR", "emix": "AMOUNT", "etime": "TIME", "efb": "REPEAT", "etone": "TONE",
         "hmatch": "HAND MATCH", "atouch": "AFTERTOUCH", "curve": "TOUCH", "wood": "TABLE TONE", "mutea": "SEAT A", "muteb": "SEAT B",
         "mutec": "SEAT C", "muted": "SEAT D"}
OWN = {"Tape": "AMOUNT", "Drive": "AMOUNT"}
BRASS_TABS = set()
SEAT_TABS = {"SEAT A": 0, "SEAT B": 1, "SEAT C": 2, "SEAT D": 3, "SKIN A": 0, "SKIN B": 1, "SKIN C": 2, "SKIN D": 3}


def short(i, caption=""):
    pid, name = panel.params[i][:2]
    if name.upper() == caption and name in OWN:
        return OWN[name]
    if pid in NAMES:
        return NAMES[pid]
    if caption in SEAT_TABS:
        return name[2:].upper()            # "A Tune" -> TUNE
    for pre in PREFIX:
        if name.startswith(pre) and len(name) > len(pre):
            name = name[len(pre):]
            break
    return name.upper()


def columns(page):
    """[(caption, frame rectangle, [(parameter index, cell rectangle)])] for a page's Q-Link columns."""
    x0, w, gap = columns_x(page)
    out = []
    for c, (caption, ids) in enumerate([] if page == "PADS" else panel.pages[page]):      # PADS: tiles(), no knobs
        x = x0 + (w + gap) * c
        out.append((caption, (x, COL_TOP, x + w, COL_BOT), [(i, cell_rect(page, c, r)) for r, i in enumerate(ids)]))
    return out


def tiles():
    """PADS: the sixteen pads as they lie (column = seat, Low at the bottom), then Reset All. [(tile, glass)], by sound."""
    out = []
    for n in range(17):
        c, r = (n % 4, 3 - n // 4) if n < 16 else (4, 3)
        x, y = 46 + 239 * c, 68 + 139 * r
        out.append(((x, y, x + 232, y + 132), (x + 26, y + 66, x + 206, y + 122)))
    return out


def cells(page):
    return [(i, q, short(i, caption)) for caption, _, col in columns(page) for i, q in col]


def notes(page):
    x0, w, gap = columns_x(page)
    out = []
    for c, title, paragraphs in NOTES.get(page, []):
        assert c >= len(panel.pages[page]), "notes go in a spare column"
        x = x0 + (w + gap) * c
        out.append(((x, COL_TOP, x + w, COL_BOT), title, x + 18, COL_TOP + 62, w - 34, paragraphs))
    return out


def plate(page, kind="plate"):
    return "%s_%s.png" % (kind, page.lower().replace("-", ""))


CHASSIS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "chassis")
