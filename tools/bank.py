"""Handz factory programs: the source of truth. Writes src/hz_bank.h.

    python tools/bank.py            write the header (uses tools/bank_levels.json when it is there)
    python tools/bank.py --level    read build/levels0..3.txt (written by the probe) and store a Volume for every program
                                    so they all play at about the same loudness, then write the header

A program is a name plus the parameters that differ from the defaults (ids from tools/panel.py; a choice may be given
by its name). Names are moods, places and uses, never brands or artists.
"""
import json, math, sys, pathlib
import panel

root = pathlib.Path(__file__).resolve().parents[1]
TARGET_DB = -19.5       # RMS of the probe's groove over three seconds (every program should end up within -24 .. -17)
HOT_MAX = 2.4           # ... but never asking the peak catcher (it holds 0.82) for more than about 9 dB on the hardest hit
BASE_DB = -0.9          # the Volume at which one stroke peaks 0.36 .. 0.52 (tools/trim.py measures through program 0)
BOOST_MAX = 3.0         # how far a program's Volume may go above that, so a single pad never nears the catcher

def prog(name, seats=None, pat=None, **kw):
    v = {}
    if seats:
        for s, inst in zip("abcd", seats):
            v["inst" + s] = panel.INSTR.index(inst)
    if pat:
        v["pattern"] = panel.PATTERNS.index(pat)
        v.setdefault("start", 1)
    for k, x in kw.items():
        assert k in panel.ID, (name, k)
        p = panel.params[panel.ID[k]]
        if isinstance(x, str):
            assert p[6] == "choice" and x in p[7], (name, k, x)
            x = p[7].index(x)
        v[k] = x
    return name, v


S = "Shaker"
PROGRAMS = [
    # ---- around the table: pads first, the circle waits for a key ----
    prog("Warm Circle", pat="Tumbao"),                                             # the defaults
    prog("Afternoon Tumbao", ["Quinto", "Conga", "Tumba", S], "Tumbao", gtempo=96, rmic=28, symp=35),
    prog("Three Congas Low", ["Conga", "Tumba", "Tumba", S], "Tumbao", tunec=-5, tunea=-1, bodya=60, prox=55, mutea="Play", gtempo=88),
    prog("Small Bongo Talk", ["Bongo High", "Bongo Low", "Conga", "Maracas"], "Martillo", levelc=-4, mdist=25, rsize=28),
    prog("Porch Bongos", ["Bongo High", "Bongo Low", "Claves", "Guiro"], "Martillo", gtempo=92, room=14, tape=35, hcut=5200),
    prog("Village Djembe", ["Djembe", "Djembe", "Dunun", "Shaker"], "Kuku Style", tuneb=-3, rmic=34, room=28, rsize=55, gtempo=108),
    prog("Deep Dunun Walk", ["Djembe", "Talking Drum", "Dunun", "Cowbell"], "Djole Style", gtempo=104, bodyc=65, prox=50, leveld=-5),
    prog("Night Teental", ["Tabla High", "Tabla Low", "Shaker", "Triangle"], "Teental", gtempo=72, symp=55, room=30, rsize=62, mutec="Mute", muted="Mute", pana=-25, panb=25),
    prog("Keherwa Evening", ["Tabla High", "Tabla Low", "Tambourine", "Shaker"], "Keherwa", gtempo=92, mutec="Mute", leveld=-6, room=24, rsize=50, pglide=110),
    prog("Desert Maqsum", ["Darbuka", "Frame Drum", "Frame Drum", "Shaker"], "Maqsum", tunec=-4, levelb=-4, gtempo=104, room=18),
    prog("Courtyard Baladi", ["Darbuka", "Frame Drum", "Dunun", "Tambourine"], "Baladi", gtempo=100, leveld=-5, rmic=30, room=26),
    prog("Saidi Procession", ["Darbuka", "Frame Drum", "Dunun", "Tambourine"], "Saidi", gtempo=108, tunec=3, accent=75, squeeze=28),
    prog("Ayoub Turning", ["Darbuka", "Frame Drum", "Frame Drum", "Sleigh Bells"], "Ayoub", gtempo=118, tunec=-5, leveld=-9, room=30, rsize=60),
    prog("Frame Drum Walk", ["Frame Drum", "Frame Drum", "Udu", "Shaker"], "Frame Walk", tunea=2, tuneb=-6, gtempo=92, room=36, rsize=68, rmic=34, symp=45, leveld=-6),
    prog("Carnival Sidewalk", ["Pandeiro", "Cowbell", "Dunun", "Shaker"], "Samba Pandeiro", gtempo=104, tuneb=5, levelb=-7, feel=100, squeeze=26),
    prog("Little Samba", ["Pandeiro", "Triangle", "Tumba", "Cabasa"], "Samba Pandeiro", gtempo=96, levelb=-9, tunec=-7, ghuman=45),
    prog("Cajon At The Bar", ["Cajon", "Claves", "Shaker", S], "Cajon Pop", gtempo=96, mutec="Mute", levelb=-10, close=95, prox=55, squeeze=30, thump=10),
    prog("Rumba On The Box", ["Cajon", "Conga", "Claves", "Maracas"], "Rumba Cajon", gtempo=112, levelc=-8, mutec="Mute", drive=8),
    prog("Balcony Bossa", ["Claves", "Bongo Low", "Tumba", "Shaker"], "Bossa Shaker", gtempo=128, levela=-9, tunec=-4, room=22, hcut=6500, tape=20),
    prog("Six Eight Drift", ["Conga", "Djembe", "Dunun", "Maracas"], "Six Eight", gtempo=100, rsize=58, room=28, ghuman=40),
    prog("Rumba Street", ["Quinto", "Conga", "Tumba", "Claves"], "Rumba Clave", gtempo=108, leveld=-7, accent=70),
    prog("Son In The Shade", ["Bongo High", "Conga", "Tumba", "Claves"], "Son Clave", gtempo=96, leveld=-8, tape=25),
    prog("Bell And Barrel", ["Conga", "Bongo Low", "Dunun", "Cowbell"], "Cascara", gtempo=104, leveld=-5, squeeze=24),
    prog("Bembe Fire", ["Cowbell", "Quinto", "Dunun", "Cabasa"], "Bembe Style", gtempo=116, levela=-7, drive=12),
    prog("Riverbank Cumbia", ["Conga", "Guiro", "Dunun", "Maracas"], "Cumbia Style", gtempo=92, levelb=-4, tunec=4, room=20),
    prog("Pocket Claps", ["Cajon", "Hands", "Dunun", "Shaker"], "Funk Hands", gtempo=98, swing=28, squeeze=35, drive=10, mutec="Mute"),
    prog("Slow Heartbeat", ["Frame Drum", "Udu", "Dunun", "Shaker"], "Heartbeat", gtempo=62, room=40, rsize=72, rmic=36, symp=50, tunec=-5, leveld=-4, bodyc=60),
    prog("Rain On The Lid", ["Udu", "Triangle", "Frame Drum", "Cabasa"], "Slow Rain", gtempo=70, room=45, rsize=80, air=55, emix=22, efb=42, density=40),
    # ---- solo seats to play by hand: the circle is off ----
    prog("Tabla Under Fingers", ["Tabla High", "Tabla Low", "Tabla High", "Tabla Low"], tunec=5, tuned=5, mutec="Play", pdepth=100, pglide=90, symp=45, room=22),
    prog("Sliding Bass Skin", ["Tabla High", "Tabla Low", "Udu", "Talking Drum"], pdepth=100, pglide=160, ringb=30, room=20),
    prog("Talking Drum Chat", ["Talking Drum", "Talking Drum", "Dunun", "Cowbell"], tuneb=7, tunec=2, pdepth=100, pglide=45, curve=-15),
    prog("Clay Pot Evening", ["Udu", "Udu", "Frame Drum", "Shaker"], tuneb=5, pdepth=100, pglide=120, room=26, bodya=70, bodyb=70, prox=45),
    prog("Three Heads Ringing", ["Frame Drum", "Dunun", "Djembe", "Tambourine"], ring=25, symp=60, rmic=38, room=30, rsize=60),
    prog("Sleigh Night", ["Frame Drum", "Sleigh Bells", "Triangle", "Tambourine"], tunea=-3, room=34, rsize=70, air=60),
    prog("Metal Drawer", ["Cowbell", "Triangle", "Claves", "Cabasa"], tunea=3, room=18, levelb=-6, rsize=36),
    prog("Wood Drawer", ["Claves", "Guiro", "Cajon", "Maracas"], wood=65, thump=38, room=16),
    prog("Everyone Clap", ["Hands", "Hands", "Cajon", "Tambourine"], tuneb=-5, ringb=15, pana=-55, panb=55, room=30, rsize=48, squeeze=28),
    prog("Snap And Box", ["Hands", "Cajon", "Shaker", "Claves"], swing=20, levela=-2, squeeze=32, drive=8),
    prog("Shaker Drawer", ["Shaker", "Maracas", "Cabasa", "Sleigh Bells"], roll="Hold", rrate=9, rloose=18, room=16),
    prog("Morning Table", ["Udu", "Darbuka", "Frame Drum", "Shaker"], room=22, rsize=46),
    prog("Little Parade", ["Pandeiro", "Cowbell", "Dunun", "Tambourine"], "Cumbia Style", gtempo=116, leveld=-7),
    # ---- tuned: the keys from C3 up play one seat ----
    prog("Tuned Tabla Keys", ["Tabla High", "Tabla Low", "Tabla High", "Triangle"], kseat="A", symp=40, room=26, tunec=7),
    prog("Conga Melody", ["Conga", "Quinto", "Tumba", "Shaker"], kseat="A", ringa=35, room=24),
    prog("Pot Bass Keys", ["Udu", "Tabla Low", "Dunun", "Shaker"], kseat="A", trans=-5, ringa=20, prox=60),
    prog("Dunun Bass Line", ["Dunun", "Conga", "Bongo Low", "Cabasa"], kseat="A", ringa=20, bodya=75, prox=60, squeeze=30),
    prog("Claves Melody", ["Claves", "Cowbell", "Triangle", "Shaker"], kseat="A", trans=-12, ringa=55, emix=26, room=30, rsize=60),
    prog("Bell Tree Keys", ["Cowbell", "Claves", "Triangle", "Sleigh Bells"], kseat="A", trans=7, ringa=40, emix=30, etime="1/4", air=55, room=34),
    # ---- rolls and leaning ----
    prog("Press To Thunder", ["Djembe", "Dunun", "Frame Drum", "Shaker"], roll="Press", rrate=11, room=28, squeeze=20),
    prog("Hold And Tremble", ["Darbuka", "Frame Drum", "Tambourine", "Triangle"], roll="Hold", rrate=15, rloose=26, flam=0, room=24),
    prog("Flam Parade", ["Quinto", "Conga", "Dunun", "Cowbell"], "Cumbia Style", flam=26, gtempo=100, accent=80, start=1),
    prog("Lazy Grace Notes", ["Bongo High", "Conga", "Cajon", "Maracas"], "Funk Hands", flam=38, swing=38, gtempo=84, ghuman=55, tape=25),
    # ---- the circle with the song ----
    prog("Follow The Song", ["Conga", "Bongo High", "Tumba", "Shaker"], "Tumbao", start="With Song", density=45),
    prog("Under Your Beat", ["Cajon", "Bongo Low", "Shaker", "Tambourine"], "Bossa Shaker", start="With Song", gsync="Song", density=38, mutea="Mute", levelc=-4, leveld=-8),
    prog("Shakers With Song", ["Shaker", "Cabasa", "Maracas", "Tambourine"], "Samba Pandeiro", start="With Song", density=55, leveld=-6, room=14),
    prog("Busy Circle", ["Quinto", "Djembe", "Dunun", "Cowbell"], "Kuku Style", density=88, fill="Every 2", gtempo=112, leveld=-7, squeeze=30),
    prog("Sparse And Wide", ["Udu", "Frame Drum", "Dunun", "Triangle"], "Frame Walk", density=25, fill="Off", gtempo=80, spread=120, width=140, room=42, rsize=76, emix=18),
    # ---- old machines and odd rooms ----
    prog("Dusty Loft Congas", ["Quinto", "Conga", "Tumba", "Shaker"], "Tumbao", tape=80, wow=55, hcut=3800, hiss=40, gtempo=88, swing=15),
    prog("Cellar Tape Cajon", ["Cajon", "Hands", "Dunun", "Tambourine"], "Cajon Pop", tape=70, drive=30, hcut=4500, squeeze=45, bass=3, gtempo=86, mutec="Mute"),
    prog("Driven Skins", ["Djembe", "Conga", "Dunun", "Cowbell"], "Kuku Style", drive=62, squeeze=50, treble=2, gtempo=124, room=12),
    prog("Stairwell", ["Darbuka", "Frame Drum", "Claves", "Triangle"], "Maqsum", room=68, rsize=90, rdamp=25, air=75, rmic=45, mdist=80, gtempo=84),
    prog("Echo Hands", ["Hands", "Bongo High", "Claves", "Shaker"], "Maqsum", emix=55, etime="1/8 D", efb=55, etone=30, room=24, gtempo=92),
    prog("Cloth On The Heads", ["Conga", "Tumba", "Dunun", "Shaker"], "Tumbao", dampa=55, dampb=55, dampc=60, prox=60, room=8, close=100, gtempo=80),
    prog("Hard Hands Bright", ["Bongo High", "Darbuka", "Cajon", "Cabasa"], "Funk Hands", skin=55, treble=3, mdist=15, gtempo=108),
    prog("Soft Felt Night", ["Frame Drum", "Conga", "Udu", "Shaker"], "Heartbeat", skin=-65, hcut=4200, tape=30, room=36, rsize=55, gtempo=68, leveld=-6),
]


def main():
    levels_file = root / "tools/bank_levels.json"
    levels = json.loads(levels_file.read_text()) if levels_file.exists() else {}
    names0 = PROGRAMS[0][0]
    if "--level" in sys.argv:
        for line in [l for f in sorted((root / "build").glob("levels[0-3].txt")) for l in f.read_text().splitlines()]:
            parts = line.split("\t")
            if len(parts) < 5 or parts[0] != "LEVEL":
                continue
            name, rms, hot = parts[1], float(parts[2]), float(parts[3])
            got = levels.setdefault(name, {})
            vol = got.get("volume", BASE_DB)
            need, room = TARGET_DB - rms, 20 * math.log10(HOT_MAX / max(hot, 1e-6))
            # program 0 keeps its Volume (single strokes are measured through it)
            step = 0.0 if name == names0 else min(need, room, BASE_DB + BOOST_MAX - vol)
            got["volume"] = round(max(-30.0, vol + step), 1)
            if need - step > 1.0 and rms < -21.5:          # still quiet: louder circle first, then more squeeze
                own = dict(PROGRAMS)[name]
                g = got.get("glevel", own.get("glevel", 0))
                if own.get("start", 1) and g < 6 and room > 0:
                    got["glevel"] = round(min(6.0, g + min(need - step, 3.0)), 1)
                elif name != names0:        # program 0 is what one pad is judged by: it stays nearly open
                    got["squeeze"] = min(55, got.get("squeeze", own.get("squeeze", 28)) + 10)
        levels_file.write_text(json.dumps(levels, indent=1) + "\n", newline="\n")
    names = [n for n, _ in PROGRAMS]
    assert len(set(names)) == len(names)
    out = ["// Written by tools/bank.py: do not edit.", "#pragma once", '#include "hz_params.h"', "namespace hz {",
           "struct BankValue { int id; float value; };", "struct BankProgram { const char* name; int count; BankValue values[64]; };",
           "static const BankProgram factoryBank[] = {"]
    for name, v in PROGRAMS:
        v = dict(v)
        v["volume"] = BASE_DB
        v.update(levels.get(name, {}))
        for k, x in v.items():
            _, _, _, lo, hi, _, _, _, _ = panel.params[panel.ID[k]]
            assert lo <= x <= hi, (name, k, x)
        assert 0 < len(name) <= 24, name
        if not v:
            v = {"volume": panel.params[0][2]}
        items = ", ".join("{k%s, %gf}" % (k, x) if isinstance(x, float) and x != int(x) else "{k%s, %d}" % (k, x)
                          for k, x in v.items())
        out.append('    {"%s", %d, {%s}},' % (name, len(v), items))
    out += ["};", "}"]
    (root / "src/hz_bank.h").write_text("\n".join(out) + "\n", newline="\n")
    print("bank: %d programs%s" % (len(PROGRAMS), "" if levels else " (not levelled yet)"))


if __name__ == "__main__":
    main()
