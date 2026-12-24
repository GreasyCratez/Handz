// GreasyCratez Handz: the twenty-four grooves. SPDX-License-Identifier: MIT. Copyright (c) 2026 GreasyCratez
//
// One cycle each, one string a seat. L O S G = low, open, slap, ghost, accented; small letters the same, soft; . = rest.
// (Slow Rain writes o for a soft open tone.) Common pedagogy patterns written from their outlines; "Style" marks the ones we are unsure of.
// Written from the research notes: timing 0 straight, 1 samba, 2 ternary as played in Mali, 3 swung pair,
// 4 Arabic eighths (52 %), 5 Afro-Cuban.
#pragma once
namespace hz {
struct Pattern { const char* name; int steps, beats, timing; const char* seat[4]; };
constexpr Pattern patterns[24] = {
    {"Tumbao", 8, 4, 5, {"OggSOgOg", "ggSgggOO", ".......L", "oloooloo"}},
    {"Martillo", 8, 4, 5, {"OggSOgLg", "..S...OO", "L...L..L", "OloOOloO"}},
    {"Kuku Style", 8, 4, 2, {"S..SL.OO", "..OO..OO", "L.OLL.O.", "oOoOoOoO"}},
    {"Djole Style", 12, 4, 2, {"L.sOOsL.sOOs", "..OO.S..OO.S", "L..L.LL..L..", "o.oo.oo.oo.o"}},
    {"Teental", 16, 8, 0, {"OSSOOSSOOSSOOSSO", "LLLLLLLLL....LLL", "................", "................"}},
    {"Keherwa", 8, 4, 0, {"O.OGO.SO", "LL...SL.", "........", "ooOoooOo"}},
    {"Maqsum", 8, 4, 4, {"LO.OL.O.", "..g...gg", "L...L...", "olololol"}},
    {"Baladi", 8, 4, 4, {"LL.OL.O.", "..g..g.g", "L...L...", "oloOoloO"}},
    {"Saidi", 8, 4, 4, {"LO.LL.O.", "..g...gg", "L..LL...", "olololol"}},
    {"Samba Pandeiro", 16, 4, 1, {"lgggOgggLgggOggg", "S..S..S...S.S...", "g...L...g...L...", "oLoOoLoOoLoOoLoO"}},
    {"Cajon Pop", 8, 4, 3, {"LgSgLLSg", "..g...gg", "........", "oOoOoOoO"}},
    {"Rumba Cajon", 16, 4, 0, {"LggSggSgLggSLgSg", "O..O...O..O.O...", "................", "lolololOlolololO"}},
    {"Bossa Shaker", 16, 4, 3, {"O..O..O...O..O..", "g.OOg.OOg.OOg.OO", "L..lL..lL..lL..l", "olOlolOlolOlolOl"}},
    {"Six Eight", 12, 4, 2, {"O.ggS.O.ggS.", "L..S..L..SOO", "L.....L..L..", "OoOOoOOoOOoO"}},
    {"Rumba Clave", 16, 4, 5, {"O..O...O..O.O...", "gg.Sgg.OgS.ggOOg", "....L..L....L..L", "olollolOolollolO"}},
    {"Son Clave", 16, 4, 5, {"O..O..O...O.O...", "ggSgggOOggSgggOO", "...L...L...L...L", "oloOoloOoloOoloO"}},
    {"Cascara", 16, 4, 5, {"O.OO.OO.O.OO.O.O", "..S...OO..S...O.", "....L.......L..L", "o.o.o.o.o.o.o.o."}},
    {"Bembe Style", 12, 4, 2, {"O.O.OO.O.O.O", "g.SgO.g.SgOO", "L..L..L..LL.", "o.oo.oo.oo.o"}},
    {"Ayoub", 8, 4, 4, {"L..gL.O.", "..OO..OO", "L...L...", "OoOoOoOo"}},
    {"Frame Walk", 16, 8, 4, {"L..gO.g.L.L.O..g", "....S.......S.g.", "L.......l.......", "..o...o...o...o."}},
    {"Cumbia Style", 8, 4, 3, {"..O...O.", "g.SOg.OO", "L...L...", "OlSlOlSl"}},
    {"Funk Hands", 16, 4, 3, {"L..gS..gL.L.S..g", "..g...g...g..gg.", "....S.......S...", "oooOoooOoooOoooO"}},
    {"Heartbeat", 8, 4, 0, {"Ll......", "........", "L.......", "....l..."}},
    {"Slow Rain", 16, 8, 0, {"..o.....g...o...", ".....g.....o....", "l...............", "l...g...l.....g."}},
};
}
