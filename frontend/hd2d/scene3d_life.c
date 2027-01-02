/* SPDX-FileCopyrightText: 2026 avatario
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * scene3d_life.h. Which kinds a place has is the module's to say
 * (ct_scene.life). Most have a home: a tile that suits them, picked by its
 * number, so that the same spider is there whenever one comes back. What
 * flies over comes at times of its own. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "scene3d_life.h"

/* ---- pictures: 16 x 16 cells, 8 a row ---- */
enum { C_GULL_WING, C_GULL, C_DARK_WING, C_DARK, C_BAT_WING, C_BAT, C_MOTH_WING, C_MOTH,
       C_MOUSE, C_MOUSE2, C_BIRD, C_BIRD_PECK, C_SPIDER, C_SPIDER2, C_WEB, C_THREAD,
       C_FISH, C_FISH2, C_LEAPER, C_PTERO_WING, C_PTERO, C_CRAWL, C_CRAWL2, C_WHALE_TAIL, C_WHALE,
       C_LONG_TAIL, C_LONG, C_LONG_TAIL2, C_LONG2, C_HORNED, C_HORNED2, C_RUNNER, C_RUNNER2, C_SWIMMER,
       C_TUFT, C_TUFT2, C_TALL, C_FERN, C_BLOOM, C_BLOOM2, C_PEBBLE, C_PEBBLE2, C_SHROOM, C_SHROOM2, C_CAP, C_LEAF, C_BONES,
       C_RUBBLE, C_RUBBLE2, C_SCORPION, C_SCORPION2, C_RAT, C_RAT2, C_SLIME, C_SLIME2, C_BOT, C_BOT2, C_LIZARD, C_LIZARD2,
       C_FROG, C_FROG2, C_HARE, C_HARE2, C_FOX, C_FOX2, C_OWL_WING, C_OWL, C_FLIT_WING, C_FLIT, C_DRONE,
       C_ANT, C_ANT2, C_GRUB, C_HILL, C_SPLAT, C_SPLAT2, C_DOT, C_TORCH, C_CRYSTAL, C_CRYSTAL2,
       C_ROOT, C_ROOT2, C_PICK, C_COALS, C_BOOK, C_PAPER, C_CHALK, C_CHALK2, C_PILLAR, C_STUMP, C_HEAD, C_RIB, C_SKULL, C_LURK, C_LURK2, C_HEAP, C_HEAP2, C_BAG, C_CAN, C_BOTTLE, C_STRIDER, C_CAT, C_CAT2, C_COUNT };
static const struct { const char *row[16]; } art[C_COUNT] = {
    [C_GULL_WING] = {{"wwwlll..", "wwwwwllk", "llwwwlk.", "..lll..."}},
    [C_GULL] = {{".o.", "www", "www", "lwl", "lwl", ".l.", "lll"}},
    [C_DARK_WING] = {{"bbbbb...", "bBBbbbbk", "bbBbbbk.", ".bbbb..."}},
    [C_DARK] = {{".o.", "bBb", "bBb", "bBb", ".b.", "bbb"}},
    [C_BAT_WING] = {{"ddkk....", "dddddkk.", "pdddddkk", "ppdppd.k", "kp.kp...", "k..k...."}},
    [C_BAT] = {{"k.k", "ddd", "ydy", "ddd", "kdk", ".k."}},
    [C_MOTH_WING] = {{".331", "3113", "3113", "332.", ".33."}},
    [C_MOTH] = {{"k", "k", "d", "k"}},
    [C_MOUSE] = {{".......kk..", "..kkkkgggk.", ".kgggggkggk", "kgggggggggt", "kkglgglggk.", "k.tk..tk..."}},
    [C_MOUSE2] = {{".......kk..", "..kkkkgggk.", "kkgggggkggk", "k.ggggggggt", "..glgglggk.", "..k.tk.t..."}},
    [C_BIRD] = {{"...kkk.", "..kBBko", "kkBBBk.", "kBbBtk.", ".kktk..", "..o.o.."}},
    [C_BIRD_PECK] = {{".......", "k..kk..", "kkBBBk.", ".kbBBBk", "..kttko", "..o.oo."}},
    [C_SPIDER] = {{"k.k..k.k", ".k.kk.k.", "..krrk..", "kkkkkkkk", "..kkkk..", ".k.kk.k.", "k..k.k.k"}},
    [C_SPIDER2] = {{".k.kk.k.", "k..kk..k", ".kkrrkk.", "..kkkk..", "kkkkkkkk", ".k.kk.k.", ".k....k."}},
    [C_WEB] = {{"cccccccccccccccc", "cc..c....c....c.", "c.c.c....c...c..", "c..cc...cc..c...", "ccccc.cc.c.c....", "c...cc...ccc....",
                "c...ccc..cc.....", "c..c.c.cc.......", "c.cc..cc.c......", "cc.cccc...c.....", "c...cc..........", "c..c..c.........",
                "c.c....c........", "cc..............", "c...............", "c..............."}},
    [C_THREAD] = {{"c"}},
    [C_FISH] = {{"...kkkk...", "k.kkkkkkk.", "kkkkkkkkkk", "k.kkkkkkk.", "...kkkk..."}},
    [C_FISH2] = {{"k..kkkk...", "kkkkkkkkk.", ".kkkkkkkkk", "..kkkkkkk.", "...kkkk..."}},
    [C_LEAPER] = {{"......kk......", "...kkkggkkk...", "k.kggggggggkk.", "kkgggggggggkgk", "k.klllllllllk.", "...kkkkllkkk..", ".......kk....."}},
    [C_PTERO_WING] = {{"ttttttttbbk.", "tBBBBBBttttk", "tBBBBBbbk...", ".tBBbk......", "..bk........"}},
    [C_PTERO] = {{"..t..", "..t..", ".tBt.", "btBtb", ".tBt.", ".tBt.", "..b..", "..b.."}},
    [C_CRAWL] = {{"k.k.k...", ".kbbkkk.", "kbBbbkk.", ".kbbkkk.", "k.k.k..."}},
    [C_LONG_TAIL] = {{"................", "................", "................", "................", "................", "................", "................", "..........kkkkkk", "........kkEEEEEE", ".......kEEeEEEeE", "....kkkEEEEEEEEE", "kkkkEEeeEEEEffff", ".kkkkkk.keefffff", "........keek.kek", "........keek.kek", "........kkkk.kkk"}},
    [C_LONG] = {{".........kkk....", "........kEEEkk..", "........kEwkEEk.", ".......kEEkkkkk.", "......kEEk......", "......kEek......", ".....kEEk.......", "k...kEEek.......", "EkkkEEEk........", "EEEEEEek........", "EeEEEek.........", "EEEEek..........", "feeek...........", "keek............", "keek............", "kkkk............"}},
    [C_LONG_TAIL2] = {{"................", "................", "................", "................", "................", "................", "................", "..........kkkkkk", "........kkEEEEEE", ".......kEEeEEEeE", "....kkkEEEEEEEEE", "kkkkEEeeEEEEffff", ".kkkkkk.keefffff", ".......keek..kee", "......keek...kek", "......kkkk...kkk"}},
    [C_LONG2] = {{".........kkk....", "........kEEEkk..", "........kEwkEEk.", ".......kEEkkkkk.", "......kEEk......", "......kEek......", ".....kEEk.......", "k...kEEek.......", "EkkkEEEk........", "EEEEEEek........", "EeEEEek.........", "EEEEek..........", "feeek...........", "k.kek...........", "k..keek.........", "k..kkkk........."}},
    [C_HORNED] = {{"..........kk....", "....kkk..kBBk.kt", "..kkBBBkkBtBkkt.", ".kBBBBBBBBtBBkkt", "kBBBBBBBBkBBwBBk", "kkBBBBBBBkBBBBk.", "k.kbbttttbkkkk..", "..kbbkkkbbk.....", "..kbk...kbk.....", "..kkk...kkk....."}},
    [C_HORNED2] = {{"..........kk....", "....kkk..kBBk.kt", "..kkBBBkkBtBkkt.", ".kBBBBBBBBtBBkkt", "kBBBBBBBBkBBwBBk", "kkBBBBBBBkBBBBk.", "k.kbbttttbkkkk..", "..kbbkkbbkk.....", "...kbk.kbbk.....", "...kkk..kkk....."}},
    [C_RUNNER] = {{".......kkk..", "......kXwXkk", "......kXXXXk", "k.....kXkkk.", "kk..kkXXk...", ".kkkXXXXkk..", "..kxXXXkk...", "...kkxxk....", "....kkk.k...", "....k..k...."}},
    [C_RUNNER2] = {{".......kkk..", "......kXwXkk", "......kXXXXk", "k.....kXkkk.", "kk..kkXXk...", ".kkkXXXXkk..", "..kxXXXkk...", "...kkxxk....", "....k.kk....", "...k...k...."}},
    [C_SWIMMER] = {{"..........kkkk..", ".........kEEwEk.", ".........kEkkk..", "........kEek....", "........kEek....", "........kEek....", ".......kEek.....", "..kkkk.kEek.....", "kkEEEEkEek......", "kEeeEeeEek......", "keeeeeeek.......", ".kkkkkkk........"}},
    [C_WHALE_TAIL] = {{"kNk.............", "knNk.........kkk", ".knNk....kkkkNNN", "..knnkkkkNNNnnnn", "..knnnnnnnnnnnnn", ".knnkkknnnnnnnnn", "knnk...kknnnnnnn", "kkk......kkknnnn", "............kkkk", "................", "................"}},
    [C_WHALE] = {{"..kkkkkkk.......", "kkNNNNNNNkkk....", "NNnnnnnnnNNNkk..", "nnnnnnnnnnnnNNk.", "nnnnnnnnnnwknnNk", "nnnnnnnnnnkknnnk", "nnnnnnnnllllllk.", "nknnllllllllkk..", "kknnkkkkkkkk....", "..knk...........", "...k............"}},
    [C_TUFT] = {{"...1....", ".1..2..1", ".2.12.1.", "..2232.2", "2.3233.2", ".233332."}},
    [C_TUFT2] = {{"..1...", "1.2.1.", "2.2.2.", ".3232.", ".2333."}},
    [C_TALL] = {{"....1....", ".1..1..1.", ".1.12..1.", "..212.12.", "1.2221.2.", ".2.323.2.", ".232332.1", "..333322.", "..23332.."}},
    [C_FERN] = {{"......1......", "..11..2..11..", ".1221.2.1221.", "1232.121.2321", "...2322232...", ".112.232.211.", "122332323221.", "1..2333332..1", "....23332...."}},
    [C_BLOOM] = {{".1.", "1y1", ".1."}},
    [C_BLOOM2] = {{"1.1", ".y.", "1.1"}},
    [C_PEBBLE] = {{".12...", "12233.", "2233.1", ".33.23"}},
    [C_PEBBLE2] = {{"..112..", ".122233", "1222333", ".33333."}},
    [C_SHROOM] = {{"..XXX..", ".XwXXX.", "XXXXwXx", ".xxxxx.", "..tt...", "..tt..."}},
    [C_SHROOM2] = {{".XX.", "XwXx", "xxxx", ".tt."}},
    [C_CAP] = {{"..qqq..", ".qwqqq.", "qqqqqqN", ".NNNNN.", "..cc...", "..cc...", "..cN..."}},
    [C_LEAF] = {{"..11.", ".1213", "12123", ".232.", "3...."}},
    [C_BONES] = {{".ww....t...", "wwwt..tt.w.", "wkwkt.tw.tt", "wwwtwtwtwt.", ".wkt..t..t."}},
    [C_RUBBLE] = {{"...11....", "..1223.1.", ".122331223", "1223332333"}},
    [C_RUBBLE2] = {{".111..", "12223.", "223331", "333322"}},
    [C_SCORPION] = {{"..xx........", ".x..o.......", ".x..........", ".xx......xx.", "..XXXXxx..XX", ".xXXXXXXxxx.", "..XXXXXx..XX", ".k.k.k.k.xx."}},
    [C_SCORPION2] = {{".xx.........", "x..o........", "x...........", ".xx.....xx..", "..XXXXxx.XX.", ".xXXXXXXxx..", "..XXXXXx.XX.", "k.k.k.k.xx.."}},
    [C_RAT] = {{"..........kk...", "....kkkkkkggk..", "..kkgggggggkgk.", "k.kgggggggggggt", "kkggglgglggkkk.", ".tkk.tk...tk..."}},
    [C_RAT2] = {{"..........kk...", "....kkkkkkggk..", "k.kkgggggggkgk.", "kkkgggggggggggt", "..kgglggllgkkk.", "..tk..tk.tk...."}},
    [C_SLIME] = {{"....ssss....", "..sswwsssS..", ".sswsssssSS.", ".sssssSsssS.", "ssSssssssSSS", "SSSSSSSSSSSS"}},
    [C_SLIME2] = {{".....sss.....", "...sswsssS...", "..ssssssSsSS.", "ssssSsssssSSS", "SSSSSSSSSSSSS"}},
    [C_BOT] = {{"...kkkkk...", "..kaaaaak..", ".kalaaqqak.", "kAaaaaqqaAk", "k.kAAAAAk.k", "k.k.k.k.k.k", "..k.k.k.k.."}},
    [C_BOT2] = {{"...kkkkk...", "..kaaaaak..", ".kalaaqqak.", "kAaaaaqqaAk", ".kkAAAAAkk.", ".k.k.k.k.k.", "k..k...k..k"}},
    [C_LIZARD] = {{"...........kk..", "..kkkkkkkkEEEk.", "kkeEEfEEfEEEkE.", "..kkeeEEeeEkkk.", "....ke..kek...."}},
    [C_LIZARD2] = {{"...........kk..", ".kkkkkkkkkEEEk.", "k.eEEfEEfEEEkE.", "..kkeeEEeeEkkk.", "...ke...ke....."}},
    [C_FROG] = {{".....kk.", "..kkkEwk", ".kEEEEEE", "kEEfEEff", "keEkeEfk", "kkkk.kk."}},
    [C_FROG2] = {{"......kk.", "...kkkEwk", ".kkEEEEEE", "kEEEfEffk", "ke.kkk.k.", "k....k..."}},
    [C_HARE] = {{"......k.k..", "......BkB..", "......BtB..", "...kkkBBBk.", "..kBBBBkBBk", "wkBBBBBBBtk", "wkBBBBBBtk.", ".kkBtkkBtk."}},
    [C_HARE2] = {{".....kk.....", "......kBBkk.", "..kkkkkBBBBk", "wkBBBBBBBkBk", "wkBBBBBBBttk", "kBBkkktBBk..", "kk......kk.."}},
    [C_FOX] = {{"............k.k.", "............XkX.", "kk....kkkkkkXXXk", "wXXkkXXXXXXXXkXX", ".wXXXXXXXXXXXXww", "..kkXXXXXXXXwk..", "....Xk.Xk.kXk...", "....kk.kk.kkk..."}},
    [C_FOX2] = {{"............k.k.", "kk..........XkX.", "wXkk..kkkkkkXXXk", ".wXXXXXXXXXXXkXX", "...kXXXXXXXXXXww", "...kXXXXXXXXwk..", "..kXk...kk.kXk..", "..kk.......kk..."}},
    [C_OWL_WING] = {{"tBBtBBtBk...", "BtBBtBBBBBk.", "bBtBBtBBBBBk", "tBbtBbtBbBk.", ".tb.tb.tbk..", "..t..t..k..."}},
    [C_OWL] = {{".tBt.", "twBwt", "tBoBt", "BtBtB", "BBtBB", "tBtBt", ".BtB.", ".bBb.", ".t.t."}},
    [C_FLIT_WING] = {{"cccccc.", "ccccccc", ".......", "ccccccc", ".ccccc."}},
    [C_FLIT] = {{"3", "1", "1", "2", "2", "1", "2", "1", "2"}},
    [C_DRONE] = {{"l.........l", "kll.....llk", "..kkaaakk..", ".kalaaaaAk.", "kaaakkkaaAk", "kAaakrkaAAk", ".kAAkkkAAk.", "..kkAAAkk..", "....kkk...."}},
    [C_ANT] = {{".k.k..", "kkkkkk", "k.k.k."}},
    [C_ANT2] = {{"k.k.k.", "kkkkkk", ".k.k.."}},
    [C_GRUB] = {{".cwcwcw.o", "cwtcwtcwo", ".tctctcto"}},
    [C_HILL] = {{"...b.B...", ".bBBBBb..", "bBBtkBBBb", ".BBBBBBb.", "..b.Bb..."}},
    [C_SPLAT] = {{"..1....1..", ".1111..2..", "..112111..", "11211121..", ".11221111.", "..1111211.", ".1.1221..1", "...11...1."}},
    [C_SPLAT2] = {{".1...11...", "...11121.1", ".1112211..", "111221121.", ".1121111..", "..12111.1.", "1..111....", "....1..1.."}},
    [C_DOT] = {{"1"}},
    [C_TORCH] = {{"k.....k", "kB.t.Bk", "kbBtBbk", ".kbBbk.", "..kbk..", "...b...", "..kbk..", "...k...", "...k..."}},
    [C_CRYSTAL] = {{"......w.....", ".....wbk....", ".....wbk..w.", ".w...wbk.wbk", "wbk..wbk.wbk", "wbk.wwbkwbbk", "wbbkwbbkwbk.", ".wbkwbbkbbk.", ".wbbwbbkbk..", "..kkkkkkk..."}},
    [C_CRYSTAL2] = {{"...w......", "..wbk.....", "..wbk..w..", "w.wbk.wbk.", "bkwbbkwbk.", "bbkbbkbbk.", ".kkkkkkk.."}},
    [C_ROOT] = {{"..b....b..", "..bB...b..", "...b..bB..", "...bB.b...", "....bbB...", ".b...bb.b.", ".bB..b.bb.", "..b.bB.b..",
                 "..bb.b.b..", "...b.b.B..", "...b..bb..", "..b...b...", "..k...b...", ".k.....k..", ".......k..", "......k..."}},
    [C_ROOT2] = {{"b...b.", "bB..b.", ".b.bb.", ".bbB..", "..bb.b", "..b.bb", ".bB.b.", ".b..b.", ".b.b..", "b..b..", "k..k..", "...k.."}},
    [C_PICK] = {{"..aaaA.......", ".a...bA......", "a.....bB.....", ".......bB....", "........bk...", ".............", "..bB.........", "...bbk......."}},
    [C_COALS] = {{"......k......", "....k.bk.k...", "..bkkbBkkbk..", ".kbBkxbkkBbk.", "agkkkxkkXkkga", "ggkdkkdkkkdgg", ".gg.ggg.gg.g."}},
    [C_BOOK] = {{"..tt.tt...", ".twwtwwt..", "twgwtwgwt.", "twwgtwwgt.", "xttttttttx", ".xxxxxxxx."}},
    [C_PAPER] = {{".ttt.", "twgt.", "tggwt", ".twwt"}},
    [C_CHALK] = {{"......2...", ".......2..", "2.2.22222.", ".......22.", "......2..."}},
    [C_CHALK2] = {{"2.2.2.2..", "2.2.2.22.", "2.2.22...", "2.22..2..", "22.2.2...", "2.2.2.2.."}},
    [C_PILLAR] = {{"...g..g....", "..gag.gg...", "..glagag.g.", "..glagagAk.", "..glagagAk.", "..glagagAk.", "..glagagAk.", "..glagagAk.",
                   "..glagagAk.", "..glagagAk.", "..glagagAk.", "..glagagAk.", ".ggllaagAkk", ".galllaagAk", "gaallaagggk", "kkkkkkkkkkk"}},
    [C_STUMP] = {{"....g......", "..g.ag.g...", "..glagag.k.", "..glagagAk.", ".ggllaagAkk", ".galllaagAk", "gaallaagggk", "kkkkkkkkkkk"}},
    [C_HEAD] = {{"....gaag......", "..galllaagg...", ".gallllaaaAg..", ".allllaaaaAA..", "gaAAlaaAAaAAk.", "gaakkaakkgAAk.", "galaaalaaaAAk.", ".glaaalgaaAk..",
                 ".ggaagggaAAk..", "..gaAAAAgAk...", ".Eggaaaggkk...", "EEeggggkkEee.."}},
    [C_RIB] = {{"....wwlglww....", "..wwl.....lww..", ".wwl.......lwg.", ".wl.........lg.", "wl...........lg", "wl...........lg", "wl...........lg", "wl...........lg",
                "wg...........gg", ".wg.........gg.", ".wg.........gg.", "..wg.......gg..", "..gg.......gg.."}},
    [C_SKULL] = {{"...wwwwl......", "..wwwwwwll....", ".wwwwwwwwll...", ".wwkkwwkkwlg..", ".wwkkwwkkwlgg.", "..wwwkkwwllg..", "...wwwwwwlg...", "...lwlwlwg....", "...k.k.k.k...."}},
    [C_HEAP] = {{"......kk.......", ".....kggk..t...", "..t.kgkkk.tlt..", ".tltkkkkkkbBb..", "..bBBkkgkkkBbx.", ".bBbkkkkkkkkxXx", "kkbkkgkkkalkkxk", "kkkkkkkkkkaAkkk"}},
    [C_HEAP2] = {{"..bBBBb....", "..BbbbBk...", "..BbbbBkxX.", "l.BBBBBkxXx", "tlkkkkkkkxk"}},
    [C_BAG] = {{"...kk...", "..kgk...", ".kkdkk..", "kdgkdkk.", "kdkkkddk", "kkdkkdkk", ".kkkkkk."}},
    [C_CAN] = {{"xXXlA", "xXXlk", "kxxk."}},
    [C_BOTTLE] = {{"..eeee.", "EEEffee", "..eeee."}},
    [C_CAT] = {{"..k.....k....", ".kBk...kbk...", ".ktbkkkBk....", ".kBBbBBBBk...", "kByBBbBlBk...", "kBBkktBBbk...", ".kBrBkBbk....", "..kBttBk...kk", "..kbttrBk.ktk", ".kBbtBbBk.kt.", ".kBtbBtbBkkbk", ".kBBbtbttBktk", ".kbBkBbtBBkk.", ".kktkktkkkk.."}},
    [C_CAT2] = {{"..k.....k....", ".kBk...kbk...", ".ktbkkkBk....", ".kBBbBBBBk...", "kBkBBbBkBk...", "kBBkktBBbk...", ".kBrrrBbk....", "..kBttBk.....", "..kbttrBk..kk", ".kBbtBbBk.ktk", ".kBtbBtbBk.kt", ".kBBbtbttBkbk", ".kbBkBbtBBtk.", ".kktkktkkkk.."}},
    [C_STRIDER] = {{"k.......k", ".k..k..k.", "..k.k.k..", "...kkk...", "..k.k.k..", ".k..k..k.", "k.......k"}},
    [C_LURK] = {{"..EEE.......EEE..", ".EEeeE.....EeeEE.", ".eoooeE...Eeoooe.", ".eokoeE...Eeokoe.", "EeokoeEEEEEeokoeE", "eekkkeEfEfEekkkee", ".keeeeeekeeeeeek.", "..kkkkkk.kkkkkk.."}},
    [C_LURK2] = {{"..EEE.......EEE..", ".EEeeE.....EeeEE.", ".eEEEeE...EeEEEe.", ".eeeeeE...Eeeeee.", "EekkkeEEEEEekkkeE", "eeeeeeEfEfEeeeeee", ".keeeeeekeeeeeek.", "..kkkkkk.kkkkkk.."}},
    [C_CRAWL2] = {{".k.k.k..", ".kbbkkk.", "kbBbbkk.", ".kbbkkk.", ".k.k.k.."}},
};
static int art_w[C_COUNT], art_h[C_COUNT];
static uint8_t atlas[256][128][4];

const uint8_t *s3d_life_atlas(int *w, int *h)
{
    static const struct { char c; uint8_t rgb[3]; } inks[] = {
        {'k', {26, 22, 30}},    {'d', {58, 48, 62}},    {'p', {96, 70, 92}},   {'g', {112, 106, 108}}, {'l', {184, 188, 198}},
        {'w', {236, 236, 238}}, {'b', {84, 58, 42}},    {'B', {138, 98, 64}},  {'t', {202, 166, 124}}, {'o', {226, 142, 52}},
        {'r', {176, 48, 40}},   {'y', {232, 190, 80}},  {'c', {206, 210, 220}}, {'1', {250, 250, 250}}, {'2', {190, 190, 190}},
        {'3', {112, 104, 110}}, {'n', {58, 74, 98}},    {'N', {92, 112, 138}},
        {'e', {74, 92, 62}},    {'E', {112, 136, 84}},  {'f', {168, 178, 124}}, {'s', {120, 206, 88}},  {'S', {56, 124, 62}},   {'q', {120, 238, 246}}, {'a', {134, 146, 162}}, {'A', {74, 84, 100}},
        {'x', {138, 70, 40}},  {'X', {190, 108, 58}},
    };
    *w = 128;
    *h = 256;
    for (int k = 0; k < C_COUNT && !art_w[C_COUNT - 1]; k++)
        for (int y = 0; y < 16 && art[k].row[y]; y++) {
            art_h[k] = y + 1;
            for (int x = 0; art[k].row[y][x]; x++) {
                art_w[k] = x + 1 > art_w[k] ? x + 1 : art_w[k];
                for (size_t j = 0; j < sizeof inks / sizeof *inks; j++)
                    if (inks[j].c == art[k].row[y][x]) {
                        memcpy(atlas[16 * (k / 8) + y][16 * (k % 8) + x], inks[j].rgb, 3);
                        atlas[16 * (k / 8) + y][16 * (k % 8) + x][3] = 255;
                    }
            }
        }
    return &atlas[0][0][0];
}

/* ---- what there is ---- */
enum { H_BUTTERFLY, H_BIRD, H_MOUSE, H_SPIDER, H_FIREFLY, H_DRIP, H_FISH, H_CRAWLER, H_KINDS };
#define MAX_HOMES 400
typedef struct {
    uint8_t kind, state;
    int16_t x, y, to;     /* map px; a mouse's other end */
    float at[3];          /* a web's corner */
    float seed, t, amt;   /* amt: how much of it shows */
    float away[2];
} home;
static home homes[MAX_HOMES];
static int n_homes;

typedef struct { float x, y, z, hx, hz, speed, t, seed; uint8_t on, kind, n; } flock;
enum { F_GULLS, F_DARK, F_BATS, F_PTERO };
static flock flocks[3];
static struct { float x, z, t, hx; uint8_t on; } leap;
static struct { float x, z, t, hx; uint8_t on; } whale;
static float wait_flock, wait_bats, wait_leap, wait_whale;

#define WHALE_T 16.0f
enum { D_LONG, D_HORNED, D_RUNNER };
#define MAX_DINOS 90
typedef struct { float x, z, tx, tz, t, step, seed; uint8_t kind, first, going; int8_t flip; } dino;   /* first: who leads it */
static dino dinos[MAX_DINOS];
static int n_dinos;
static void find_clutter(const ct_scene *s);
static void find_wild(const ct_scene *s);
static void step_wild(const ct_scene *s, float dt);
static int bits_age;
static float rnd(void);
static void air_reset(void);
static void find_bugs(const ct_scene *s);
static void step_bugs(const ct_scene *s, float dt);
static int trodden(const ct_scene *s, float x, float y, float r);
static void squash(float x, float y, int kind);
static float night_;
void s3d_life_hour(float night) { night_ = night; }
/* The last three places stay as they were left: who lives there and what is
   in the air are drawn from a number of the visit's, and that is kept until
   one has been to three others. */
static uint32_t place_seed, rnd_ = 0x2545F491u;
static int was_cold, from_cold;   /* the last place; and this one, when it was first come to */
static void remembered_place(uint32_t id)
{
    static struct { uint32_t id, seed; int cold; } last[3] = {{~0u, 0, 0}, {~0u, 0, 0}, {~0u, 0, 0}};
    static uint32_t visits, other_day;
    int k = 0;
    if (!visits && !getenv("CT_HD2D_SAME"))   /* (each time it is played another day; tests want the same one) */
        other_day = (uint32_t)time(NULL) * 0x9E3779B1u;
    while (k < 2 && last[k].id != id)
        k++;
    visits += last[k].id != id;
    uint32_t seed = last[k].id == id ? last[k].seed : (visits * 0x9E3779B9u ^ id ^ other_day) * 0x85EBCA6Bu ^ visits << 19 ^ other_day >> 7;
    from_cold = last[k].id == id ? last[k].cold : was_cold;
    for (; k > 0; k--)
        last[k] = last[k - 1];
    last[0].cold = from_cold, last[0].id = id, last[0].seed = place_seed = seed;
    rnd_ = seed | 1;
}
static float wind_x(void);
static int dusty(const ct_scene *s, float x, float z, float *col);
static void step_air(const ct_scene *s, float dt);
static void sewer_reset(void);
static void step_sewer(const ct_scene *s, float dt);
static void find_trash(const ct_scene *s);
static int solid_at(const ct_scene *s, float x, float y, float more);
static uint32_t life_map = ~0u, life_mode;
static float dry = 1, clock_, look[3], reach_, calm;   /* calm 0: a fight */
static const ct_scene *now;
static float (*seen_)(float, float);

static float rnd(void)
{
    rnd_ ^= rnd_ << 13;
    rnd_ ^= rnd_ >> 17;
    rnd_ ^= rnd_ << 5;
    return (float)(rnd_ >> 8) / 16777216.0f;
}
static uint32_t number(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u ^ c * 0xC2B2AE3Du;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    return h ^ h >> 15;
}
static float lump(float t, float seed)   /* wanders, -1 to 1 */
{
    return 0.5f * sinf(t + 6.28f * seed) + 0.3f * sinf(2.3f * t + 17 * seed) + 0.2f * sinf(4.1f * t + 41 * seed);
}
static float ease(float v) { v = v < 0 ? 0 : v > 1 ? 1 : v; return v * v * (3 - 2 * v); }

static int floor_cell(const ct_scene *s, int x, int y)
{
    if (x < 1 || y < 1 || x >= s->map_w - 1 || y >= s->map_h - 1)
        return 0;
    const ct_scene_cell *c = &s->cells[y * CT_SCENE_MAX_CELLS + x];
    if (s->sewer && (s3d_sewer_at(16.0f * (float)x + 8, 16.0f * (float)y + 8) >= 0 || s3d_sewer_at(16.0f * (float)x + 8, 16.0f * (float)y + 14) >= 0))
        return 0;   /* (the water is no wall to the game) */
    return c->cls == CT_CELL_FLOOR && !(c->flags & (CT_CELL_OVERHEAD | CT_CELL_EVENT));
}
static int blocked(const ct_scene *s, int x, int y)
{
    int c = y < 0 ? CT_CELL_SOLID : s->cells[y * CT_SCENE_MAX_CELLS + x].cls;
    return c == CT_CELL_SOLID || c == CT_CELL_WALLISH;
}
static int grassy(const ct_scene *s, int x, int y)
{
    int n = 0;
    for (int k = 0; k < 9; k++) {
        int c = s3d_color_at(s, 16 * x + 3 + 5 * (k % 3), 16 * y + 3 + 5 * (k / 3));
        int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
        n += c >= 0 && g >= r - 1 && g > b + 3;
    }
    return n >= 6;
}

static home *settle(int kind, int x, int y, float apart)
{
    static const int most[H_KINDS] = {40, 24, 14, 16, 130, 30, 30, 20};
    int n = 0;
    for (int k = 0; k < n_homes; k++)
        if (homes[k].kind == kind) {
            float dx = (float)(homes[k].x - x), dy = (float)(homes[k].y - y);
            n++;
            if (dx * dx + dy * dy < apart * apart)
                return NULL;
        }
    if (n_homes == MAX_HOMES || n >= most[kind])
        return NULL;
    static const uint8_t room[H_KINDS] = {[H_BUTTERFLY] = 14, [H_FIREFLY] = 10, [H_BIRD] = 6, [H_DRIP] = 4};   /* (px kept free of walls about it) */
    if (room[kind] && s3d_in_way(now, (float)x, (float)y, room[kind]))
        return NULL;
    home *h = &homes[n_homes++];
    memset(h, 0, sizeof *h);
    h->kind = (uint8_t)kind;
    h->x = (int16_t)x;
    h->y = (int16_t)y;
    h->seed = (float)(number((uint32_t)x, (uint32_t)y, 77) >> 8) / 16777216.0f;
    h->t = 20 * h->seed;
    return h;
}

static void find_homes(const ct_scene *s)
{
    uint32_t has = s->life;
    for (uint32_t k = CT_LIFE_BUTTERFLIES; k <= CT_LIFE_SPIDERS; k <<= 1)   /* (not all of them every time) */
        if (k != CT_LIFE_FIREFLIES && rnd() < 0.4f)
            has &= ~k;
    n_homes = 0;
    if (s->mode != CT_SCENE_FIELD || !has || s->vista)
        return;
    for (int i = 0; i < s->map_w * s->map_h; i++) {   /* not row by row: they'd crowd at the top */
        int j = (int)((uint32_t)i * 2654435761u % (uint32_t)(s->map_w * s->map_h));
        int x = j % s->map_w, y = j / s->map_w, px = 16 * x + 8, py = 16 * y + 8;
        uint32_t h = number(s->map_id, (uint32_t)x, (uint32_t)y);
        if (has & CT_LIFE_FISH && s->water && h % 5 == 0) {
            int wet = 1;
            for (int k = 0; k < 9 && wet; k++)
                wet = s3d_is_water(px + 14 * (k % 3 - 1), py + 14 * (k / 3 - 1));
            if (wet)
                settle(H_FISH, px, py, 110);
        }
        if (!floor_cell(s, x, y) || s3d_is_water(px, py) || s3d_is_water(px - 14, py + 14) || s3d_is_water(px + 14, py + 14))
            continue;
        int wall = blocked(s, x, y - 1);
        if (has & (CT_LIFE_BUTTERFLIES | CT_LIFE_FIREFLIES | CT_LIFE_BIRDS) && !wall) {
            int green = grassy(s, x, y);
            if (has & CT_LIFE_BUTTERFLIES && green && h % 11 == 0)
                settle(H_BUTTERFLY, px, py, 130);
            if (has & (CT_LIFE_FIREFLIES | CT_LIFE_BUTTERFLIES) && green && h % 3 == 0)
                settle(H_FIREFLY, px, py, 46);
            int room = floor_cell(s, x - 1, y) && floor_cell(s, x + 1, y) && floor_cell(s, x, y + 1);
            if (has & CT_LIFE_BIRDS && room && h % 11 == 0) {
                home *b = settle(H_BIRD, px, py, 300);
                for (int k = 1 + (int)(h >> 9 & 1); b && k > 0; k--)   /* they come in twos and threes */
                    settle(H_BIRD, px + (k & 1 ? 13 : -11), py + (k & 1 ? 6 : 8), 5);
            }
        }
        if (has & CT_LIFE_DRIPS && h % 9 == 0)
            {
                float c_[3];
                if (!dusty(s, (float)px, (float)py, c_))   /* (sand drinks it) */
                    settle(H_DRIP, px, py, 90);
            }
        if (has & (CT_LIFE_MICE | CT_LIFE_CRAWLERS) && wall) {
            int e = x;
            while (e + 1 < s->map_w && e < x + 8 && floor_cell(s, e + 1, y) && blocked(s, e + 1, y - 1))
                e++;
            if (e >= x + 3) {
                home *m = settle(has & CT_LIFE_MICE && (!(has & CT_LIFE_CRAWLERS) || h & 64) ? H_MOUSE : H_CRAWLER, px - 4, py - 5, 150);
                if (m)
                    m->to = (int16_t)(16 * e + 12);
            }
        }
    }
    float c[3];
    int side;
    if (has & CT_LIFE_SPIDERS)
        for (int k = 0; (side = s3d_wall_corner(s, k, c)) != 0; k++) {
            int x = (int)c[0], y = (int)(c[2] - c[1]);
            if (number(s->map_id, (uint32_t)x, (uint32_t)y) % 3 == 0)
                continue;
            home *w = settle(H_SPIDER, x, y, 120);
            if (w) {
                memcpy(w->at, c, sizeof c);
                w->to = (int16_t)side;
            }
        }
}

/* The nearest of those who walk about, from map px (x, y). */
static float nearest(const ct_scene *s, float x, float y, float *dx, float *dy)
{
    float best = 1e9f;
    for (int k = 0; k < s->n_objects; k++) {
        float u = x - (float)s->object[k].x, v = y - (float)s->object[k].y, d = u * u + v * v;
        if (s->object[k].fx || (!s->object[k].n_pieces && !s->object[k].n_parts) || d >= best)
            continue;
        best = d;
        *dx = u;
        *dy = v;
    }
    return sqrtf(best);
}

/* Nothing but water for 2 n tiles about. */
static int open_sea(const ct_scene *s, float x, float z, int n)
{
    int W = s->map_w, H = s->map_h, cx = (int)floorf(x / 8), cz = (int)floorf(z / 8);
    for (int v = -n; v <= n; v++)
        for (int u = -n; u <= n; u++)
            if (s3d_world_class(((cx + 2 * u) % W + W) % W, ((cz + 2 * v) % H + H) % H) != S3D_W_WATER)
                return 0;
    return 1;
}

/* Open land for r px about, and all the way there. */
static int open_land(const ct_scene *s, float x, float z, float r)
{
    for (int k = 0; k < 9; k++) {
        int cx = (int)floorf((x + r * (float)(k % 3 - 1)) / 8), cz = (int)floorf((z + r * (float)(k / 3 - 1)) / 8);
        cx = (cx % s->map_w + s->map_w) % s->map_w, cz = (cz % s->map_h + s->map_h) % s->map_h;
        if (s3d_world_class(cx, cz) != S3D_W_FLOOR || s->cells[cz * CT_SCENE_WORLD_STRIDE + cx].flags & CT_CELL_EVENT)
            return 0;
    }
    return 1;
}
static int way_there(const ct_scene *s, float x, float z, float tx, float tz)
{
    float d = sqrtf((tx - x) * (tx - x) + (tz - z) * (tz - z));
    for (float k = 6; k < d + 6; k += 6)
        if (!open_land(s, x + (tx - x) * fminf(k / d, 1), z + (tz - z) * fminf(k / d, 1), 5))
            return 0;
    return 1;
}
static void find_dinos(const ct_scene *s)
{
    int W = s->map_w, H = s->map_h;
    n_dinos = 0;
    for (int i = 0; i < W * H && n_dinos < MAX_DINOS - 4; i++) {
        int j = (int)((uint32_t)i * 2654435761u % (uint32_t)(W * H)), near = 0;
        float x = 8.0f * (float)(j % W) + 4, z = 8.0f * (float)(j / W) + 4;
        uint32_t h = number(s->map_id, (uint32_t)j, 5);
        if (!open_land(s, x, z, 10))
            continue;
        for (int k = 0; k < n_dinos && !near; k++)
            near = (dinos[k].x - x) * (dinos[k].x - x) + (dinos[k].z - z) * (dinos[k].z - z) < 105 * 105;
        if (near)
            continue;
        int kind = h % 7 < 2 ? D_LONG : h % 7 < 4 ? D_HORNED : D_RUNNER, n = kind == D_LONG ? 1 + (int)(h >> 8 & 1) : kind == D_HORNED ? 2 : 3;
        for (int k = 0, first = n_dinos; k < n; k++) {
            float a = (float)(h >> 12 & 15) + 2.1f * (float)k, r = k ? kind == D_LONG ? 30.0f : 15.0f : 0.0f;
            float u = x + r * cosf(a), v = z + 0.7f * r * sinf(a);
            if (k && !open_land(s, u, v, 6))
                continue;
            dinos[n_dinos++] = (dino){.x = u, .z = v, .tx = u, .tz = v, .t = 6 * rnd(), .seed = rnd(), .kind = (uint8_t)kind, .first = (uint8_t)first, .flip = (int8_t)(h >> 9 & 1)};
        }
    }
}
/* How far b is from a, the short way round the map. */
static float round_to(float b, float a, int cells)
{
    float w = 8.0f * (float)cells, d = fmodf(b - a, w);
    return d > 0.5f * w ? d - w : d < -0.5f * w ? d + w : d;
}
static void dino_step(const ct_scene *s, dino *d, float dt)
{
    static const float speed[3] = {7, 11, 44}, rest[3] = {6, 5, 2.5f}, far_[3] = {60, 70, 110};
    float who[2] = {0, 0}, near = 1e9f;
    for (int k = 0; k < s->n_objects && !s->n_flyers; k++) {
        float u = round_to((float)s->object[k].x, d->x, s->map_w), v = round_to((float)s->object[k].y, d->z, s->map_h);
        if (s->object[k].n_pieces && u * u + v * v < near)
            near = u * u + v * v, who[0] = u, who[1] = v;
    }
    int shy = near < 62 * 62;
    if (shy && d->going && (d->tx - d->x) * who[0] + (d->tz - d->z) * who[1] > 0)
        d->going = 0, d->t = 0;   /* (not that way) */
    if (!d->going) {
        const dino *l = &dinos[d->first];
        int led = l != d && l->going;
        if ((d->t -= dt) > 0 && !shy && !led)
            return;
        for (int k = 0; k < 6; k++) {
            float a = 6.283f * rnd(), r = far_[d->kind] * (0.35f + 0.65f * rnd());
            float tx = d->x + r * cosf(a), tz = d->z + 0.8f * r * sinf(a);
            if (led && k < 4)   /* they keep together */
                tx = l->tx + 24 * cosf(a), tz = l->tz + 18 * sinf(a);
            if (shy && (tx - d->x) * who[0] + (tz - d->z) * who[1] > 0)
                tx = 2 * d->x - tx, tz = 2 * d->z - tz;
            if (fabsf(tx - d->x) + fabsf(tz - d->z) < 8 || !way_there(s, d->x, d->z, tx, tz))
                continue;
            d->tx = tx, d->tz = tz, d->going = 1;
            break;
        }
        d->t = d->going ? 0 : 0.5f;
        return;
    }
    float u = d->tx - d->x, v = d->tz - d->z, l = sqrtf(u * u + v * v), go = (shy ? 120.0f : speed[d->kind]) * dt * (shy ? 1 : ease(0.25f + 2 * d->t));   /* (no one gets near it) */
    d->t += dt;
    d->step += go;
    if (fabsf(u) > 2)
        d->flip = u < 0;
    if (l <= go) {
        d->going = 0;
        d->t = rest[d->kind] * (0.4f + 1.2f * rnd());
        return;
    }
    d->x += go * u / l;
    d->z += go * v / l;
}

static void start(flock *f, int kind, int n, float high, float speed)
{
    float a = 0.5f * (rnd() - 0.5f) + (rnd() < 0.5f ? 0 : 3.14159f), off = (rnd() - 0.5f) * 0.9f * reach_;
    *f = (flock){.on = 1, .kind = (uint8_t)kind, .n = (uint8_t)n, .speed = speed, .hx = cosf(a), .hz = 0.6f * sinf(a) + 0.12f * (rnd() - 0.5f), .seed = rnd()};
    f->x = look[0] - f->hx * (reach_ + 70) - f->hz * off;
    f->z = look[2] - f->hz * (reach_ + 70) + off * 0.6f;
    f->y = high;
}

void s3d_life_step(const ct_scene *s, const float at[3], float reach, float rain, float (*seen)(float, float))
{
    dry = 1 - rain;
    const float dt = 1.0f / 60;
    now = s;
    seen_ = seen;
    memcpy(look, at, sizeof look);
    reach_ = reach;
    clock_ += dt;
    if (s->map_id != life_map || s->mode != life_mode) {
        life_map = s->map_id;
        life_mode = s->mode;
        remembered_place(s->map_id | (uint32_t)s->mode << 16);
        memset(flocks, 0, sizeof flocks);
        leap.on = whale.on = 0;
        wait_flock = 4 + 8 * rnd();
        wait_bats = 3 + 6 * rnd();
        wait_leap = 3 + 5 * rnd();
        wait_whale = 6 + 16 * rnd();
        calm = s->battle ? 0.0f : 1.0f;
        if (s->sewer)
            s3d_sewer_ready(s);
        sewer_reset();
        if (s->sewer)
            find_clutter(s);   /* (what lies there first: the animals keep off it) */
        find_homes(s);
        for (int k = 0; k < n_homes; k++) {   /* a mouse's way along the wall ends before it */
            home *h = &homes[k];
            int way = h->to > h->x ? 4 : -4;
            if (h->kind != H_MOUSE && h->kind != H_CRAWLER)
                continue;
            for (int x = h->x; abs(x - h->x) < abs(h->to - h->x); x += way)
                if (s->sewer ? solid_at(s, (float)x, (float)h->y, 5) || solid_at(s, (float)x, (float)h->y + 5, 4) : s3d_in_way(s, (float)x, (float)h->y + 4, 2))
                    h->to = (int16_t)(x - way);
            if (abs(h->to - h->x) < 26)
                homes[k--] = homes[--n_homes];
        }
        find_wild(s);
        air_reset();
        find_bugs(s);
        bits_age = 0;
        n_dinos = 0;
        if (s->mode == CT_SCENE_WORLD && s->life & CT_LIFE_DINOSAURS)
            find_dinos(s);
    }
    if (bits_age < 91 && bits_age++ % 30 == 0)   /* (a place may fade in: its colors come late) */
        find_clutter(s);
    if (s->mode == CT_SCENE_FIELD)
        step_bugs(s, dt);
    step_wild(s, dt);
    step_air(s, dt);
    if (s->sewer)
        step_sewer(s, dt);
    calm += ((s->battle ? 0.0f : 1.0f) - calm) * 0.05f;
    int world = s->mode == CT_SCENE_WORLD;
    uint32_t has = s->life;
    if (night_ > 0.6f && has & (CT_LIFE_FLOCKS | CT_LIFE_BUTTERFLIES))   /* the birds sleep, and bats come out */
        has = (has & ~(uint32_t)(CT_LIFE_FLOCKS | CT_LIFE_PTEROS)) | (world ? 0 : CT_LIFE_BATS);
    if (has & (CT_LIFE_FLOCKS | CT_LIFE_PTEROS) && !flocks[0].on && (wait_flock -= dt) < 0) {
        int big = has & CT_LIFE_PTEROS;
        start(&flocks[0], big ? F_PTERO : rnd() < 0.5f ? F_GULLS : F_DARK, big ? 1 + (int)(2.4f * rnd()) : 4 + (int)(4.9f * rnd()),
              world ? 62.0f : 88.0f + at[1], (world ? 0.75f : 1.5f) * (big ? 0.8f : 1.0f));
        if (!world && !big && rnd() < 0.5f)   /* one, too high to be seen: only its shadow goes by */
            flocks[0].n = 1, flocks[0].y = look[1] + 150;
        wait_flock = (world ? 9.0f : 30.0f) + (world ? 14.0f : 40.0f) * rnd();
    }
    if (has & CT_LIFE_BATS && !flocks[1].on && (wait_bats -= dt) < 0) {
        start(&flocks[1], F_BATS, 1 + (int)(2.6f * rnd() * rnd()), 44 + at[1] + 14 * rnd(), 1.25f);
        wait_bats = 9 + 20 * rnd();
    }
    for (int k = 0; k < 3; k++) {
        flock *f = &flocks[k];
        if (!f->on)
            continue;
        f->t += dt;
        f->x += f->hx * f->speed;
        f->z += f->hz * f->speed;
        float dx = f->x - look[0], dz = f->z - look[2];
        if (dx * f->hx + dz * f->hz > reach_ + 120 || dx * dx + dz * dz > 4 * (reach_ + 120) * (reach_ + 120))
            f->on = 0;
    }
    for (int k = 0; k < n_dinos && world; k++)
        dino_step(s, &dinos[k], dt);
    if (world && has & CT_LIFE_LEAPERS) {
        if (leap.on) {
            leap.t += dt;
            leap.on = leap.t < 2.1f;
        } else if ((wait_leap -= dt) < 0) {   /* only out at sea */
            float x = look[0] + (rnd() - 0.5f) * 1.7f * reach_, z = look[2] + (rnd() - 0.6f) * 0.9f * reach_;
            wait_leap = 0.1f;
            if (open_sea(s, x, z, 3)) {
                leap.x = x, leap.z = z, leap.t = 0, leap.on = 1, leap.hx = rnd() < 0.5f ? 1 : -1;
                wait_leap = 5 + 9 * rnd();
            }
        }
        if (whale.on) {
            whale.t += dt;
            whale.x += whale.hx * 5 * dt;
            whale.on = whale.t < WHALE_T;
        } else if ((wait_whale -= dt) < 0) {
            float x = look[0] + (rnd() - 0.5f) * 1.5f * reach_, z = look[2] + (rnd() - 0.6f) * 0.8f * reach_, hx = rnd() < 0.5f ? 1.0f : -1.0f;
            wait_whale = 0.15f;
            if (open_sea(s, x, z, 3) && open_sea(s, x + hx * 5 * WHALE_T, z, 3)) {
                whale.x = x, whale.z = z, whale.t = 0, whale.on = 1, whale.hx = hx;
                wait_whale = 18 + 30 * rnd();
            }
        }
    }
    for (int k = 0; k < n_homes; k++) {
        home *h = &homes[k];
        h->t += dt;
        if (fabsf((float)h->x - look[0]) > reach_ + 90 || fabsf((float)h->y + look[1] - look[2]) > reach_ + 90)
            continue;
        float dx = 1, dy = 0, d = nearest(s, (float)h->x, (float)h->y, &dx, &dy);
        if (h->kind == H_BIRD) {   /* 0 about, 1 off, 2 gone, 3 back */
            if (h->state == 0 && (d < 52 || s->battle)) {
                h->state = 1;
                h->t = 0;
                h->away[0] = dx / (d + 1) + 0.5f * (h->seed - 0.5f);
                h->away[1] = -fabsf(dy / (d + 1)) - 0.25f;
            } else if (h->state == 1 && h->t > 2.6f) {
                h->state = 2;
                h->t = 0;
            } else if (h->state == 2 && h->t > 14 + 20 * h->seed && d > 110 && !s->battle) {
                h->state = 3;
                h->t = 0;
            } else if (h->state == 3 && h->t > 2.2f) {
                h->state = 0;
                h->t = 10 * h->seed;
            }
        } else if (h->kind == H_BUTTERFLY || h->kind == H_FIREFLY || h->kind == H_FISH) {   /* they drift out of the way */
            d = nearest(s, (float)h->x + h->away[0], (float)h->y + h->away[1], &dx, &dy);
            for (int i = 0; i < 2; i++)
                h->away[i] = d < 62 ? h->away[i] + (i ? dy : dx) / (d + 1) * fminf(62 - d, 30) * 0.10f : h->away[i] * 0.985f;
        } else if (h->kind == H_SPIDER) {   /* up its thread */
            h->amt += ((d < 58 ? 1.0f : 0.0f) - h->amt) * 0.12f;
        } else if (h->kind == H_MOUSE || h->kind == H_CRAWLER) {   /* 0 hidden, 1 on its way */
            float mx = (float)h->x + ((float)h->to - (float)h->x) * h->away[0];
            d = nearest(s, mx, (float)h->y, &dx, &dy);
            if (h->state == 0) {
                if (h->t > 6 + 14 * h->seed && d > 26 && !s->battle) {
                    h->state = 1;
                    h->t = 0;
                    h->away[1] = h->away[0] > 0.5f ? -1.0f : 1.0f;
                }
            } else if (h->kind == H_CRAWLER && trodden(s, mx, (float)h->y, 2)) {
                squash(mx, (float)h->y, 2);
                h->state = 0;
                h->t = -20 - 20 * rnd();
            } else {
                int stop = d > 46 && sinf(2.1f * clock_ + 20 * h->seed) + 0.6f * sinf(3.7f * clock_) > 0.45f;
                float v = (h->kind == H_MOUSE ? 46.0f : 30.0f) * (d < 46 ? 1.9f : 1.0f);
                if (!stop)
                    h->away[0] += h->away[1] * v * dt / (float)(h->to - h->x);
                h->amt = stop ? 0.0f : 1.0f;
                if (h->away[0] <= 0 || h->away[0] >= 1) {
                    h->away[0] = h->away[0] <= 0 ? 0.0f : 1.0f;
                    h->state = 0;
                    h->t = -4 * rnd();
                }
            }
        }
    }
}

/* ---- drawing ---- */
#define MAX_Q 7200
static s3d_drop quads[6 * MAX_Q];
static int nq;
enum { Q_DROP = 0, Q_SPRAY = 1, Q_RING = 2, Q_SPARK = 4, Q_HALO = 5, Q_BEAST = 10, Q_SHADE = 11, Q_SHADOW = 12 };
static const float white[3] = {1, 1, 1};

static void quad(int kind, const float p[3], const float a[3], const float c[3], float amt, float size, float seed, const float *col)
{
    static const signed char at[6][2] = {{-1, 1}, {1, 1}, {-1, -1}, {-1, -1}, {1, 1}, {1, -1}};
    if (nq == MAX_Q || amt < 0.01f)
        return;
    for (int k = 0; k < 6; k++) {
        float u = at[k][0], v = at[k][1];
        quads[6 * nq + k] = (s3d_drop){p[0] + u * a[0] + v * c[0], p[1] + u * a[1] + v * c[1], p[2] + u * a[2] + v * c[2],
                                       u, v, amt, size, seed, (float)kind, col[0], col[1], col[2]};
    }
    nq++;
}
static void picture(int cell, const float p[3], const float a[3], const float c[3], float amt, const float *col)
{
    /* (a quarter more: it hangs at the wall's own edge, drops.frag lets it) */
    quad(Q_BEAST, p, a, c, amt, (float)(art_w[cell] + 32 * art_h[cell]), (float)cell + (cell >= C_SPIDER && cell <= C_THREAD ? 0.25f : 0), col);
}
/* Upright, towards the south; its feet at p. */
static void stand(const s3d_view *v, int cell, const float p[3], int flip, float amt, const float *col)
{
    float w = 0.5f * (float)art_w[cell], h = 0.5f * (float)art_h[cell], a[3], c[3], q[3];
    for (int i = 0; i < 3; i++) {
        a[i] = (flip ? -w : w) * v->right[i];
        c[i] = h * v->up[i];
        q[i] = p[i] + c[i];
    }
    picture(cell, q, a, c, amt, col);
}
/* One that walks the world map: n cells side by side, and its shadow on the ground. */
static void walker(const s3d_view *v, const float light[3], int cell, int n, const float foot[3], float size, int flip, float bob)
{
    static const float dark[3] = {0, 0, 0};
    float h = 0.5f * size * (float)art_h[cell], w = 0.5f * size * (float)art_w[cell], ly = light[1] > 0.3f ? light[1] : 0.3f;
    for (int pass = 0; pass < 2; pass++)
        for (int k = 0; k < n; k++) {
            float side = (flip ? -1.0f : 1.0f) * w * (float)(2 * k - n + 1), a[3], c[3], p[3];
            for (int i = 0; i < 3; i++) {
                a[i] = (flip ? -w : w) * v->right[i];
                c[i] = pass ? h * v->up[i] : i == 1 ? 0.0f : -1.1f * h * light[i] / ly;
                p[i] = foot[i] + side * v->right[i] + c[i] + (i == 1 ? pass ? bob : 0.5f : 0.0f);
            }
            picture(cell + k, p, a, c, pass ? 1.0f : 0.42f, pass ? white : dark);
        }
}
/* On the wing: a body, and two wings that beat (beat: how far up, radians). */
static void fly(int wing, int body, const float p[3], const float go[3], float beat, float size, float amt, const float *col, float bank)
{
    float l = sqrtf(go[0] * go[0] + go[1] * go[1] + go[2] * go[2]) + 1e-5f, f[3] = {go[0] / l, go[1] / l, go[2] / l};
    float flat = sqrtf(f[0] * f[0] + f[2] * f[2]) + 1e-5f, side[3] = {-f[2] / flat, bank, f[0] / flat};
    float up[3] = {side[1] * f[2] - side[2] * f[1], side[2] * f[0] - side[0] * f[2], side[0] * f[1] - side[1] * f[0]};
    if (up[1] < 0)
        for (int i = 0; i < 3; i++)
            up[i] = -up[i];
    for (int s = -1; s <= 1; s += 2) {
        float a[3], c[3], q[3], w = 0.5f * size * (float)art_w[wing], h = 0.5f * size * (float)art_h[wing];
        for (int i = 0; i < 3; i++) {
            a[i] = w * ((float)s * side[i] * cosf(beat) + up[i] * sinf(beat));
            c[i] = h * f[i];
            q[i] = p[i] + a[i] + (float)s * side[i] * 0.4f * size;
        }
        picture(wing, q, a, c, amt, col);
    }
    float a[3], c[3], q[3];
    for (int i = 0; i < 3; i++) {
        a[i] = 0.5f * size * (float)art_w[body] * side[i];
        c[i] = 0.5f * size * (float)art_h[body] * f[i];
        q[i] = p[i] + 0.3f * up[i];
    }
    picture(body, q, a, c, amt, col);
}
/* Its shade on whatever lies below it (the shader finds where), r wide. */
static void shade(const s3d_view *v, const float light[3], const float p[3], const float go[3], float r, float ground, float amt)
{
    float d = (p[1] - ground) / light[1], q[3], a[3], c[3], R = r + 46;
    for (int i = 0; i < 3; i++) {
        q[i] = p[i] - light[i] * d;
        a[i] = R * v->right[i];
        c[i] = R * v->up[i];
    }
    quad(Q_SHADE, q, a, c, amt, r, atan2f(go[2], go[0]), p);
}
/* Where map px (x, y) is, h over the ground. */
static void place(const ct_scene *s, float x, float y, float h, float p[3])
{
    float g = s3d_floor_at(s, x, y);
    p[0] = x;
    p[1] = g + h;
    p[2] = y + g;
}
static float near_of(const home *h)
{
    return seen_ ? seen_((float)h->x, (float)h->y) : 1.0f;
}

#include "scene3d_clutter.h"
#include "scene3d_wild.h"
#include "scene3d_bugs.h"
#include "scene3d_air.h"
#include "scene3d_sewer.h"

static void draw_home(const ct_scene *s, const s3d_view *v, const home *h)
{
    float p[3], t = h->t, show = near_of(h) * (h->kind == H_SPIDER || h->kind == H_DRIP || h->kind == H_FISH ? 1 : calm);
    show *= h->kind == H_BUTTERFLY || h->kind == H_BIRD ? 1 - night_ : h->kind == H_FIREFLY && !(s->life & CT_LIFE_FIREFLIES) ? night_ : 1;
    show *= h->kind == H_BUTTERFLY || h->kind == H_BIRD || h->kind == H_FIREFLY ? dry : 1;   /* (they shelter) */
    if (show < 0.02f)
        return;
    switch (h->kind) {
    case H_BUTTERFLY: {
        static const float cols[5][3] = {{1, 0.95f, 0.55f}, {1, 1, 1}, {0.55f, 0.75f, 1}, {1, 0.66f, 0.34f}, {0.98f, 0.72f, 0.86f}};
        float x = (float)h->x + h->away[0] + 24 * lump(0.42f * t, h->seed), y = (float)h->y + h->away[1] + 15 * lump(0.37f * t, h->seed + 0.3f);
        float go[3] = {24 * (lump(0.42f * t + 0.05f, h->seed) - lump(0.42f * t, h->seed)), 0.02f,
                       15 * (lump(0.37f * t + 0.05f, h->seed + 0.3f) - lump(0.37f * t, h->seed + 0.3f))};
        float rest = ease(3 * sinf(0.21f * t + 30 * h->seed) - 1.9f);   /* now and then it sits */
        float beat = rest > 0.5f ? 0.9f + 0.35f * sinf(1.6f * t) : 0.25f + 1.0f * sinf(21 * t + 9 * h->seed);
        place(s, x, y, 1.5f + (1 - rest) * (11 + 5 * lump(1.7f * t, h->seed) + 1.2f * sinf(21 * t)), p);
        fly(C_MOTH_WING, C_MOTH, p, go, beat, 0.8f, show, cols[(int)(h->seed * 4.99f)], 0);
        float g[3] = {p[0], s3d_floor_at(s, x, y) + 0.3f, p[2]};
        quad(Q_SHADE + 1, g, (const float[3]){2.4f, 0, 0}, (const float[3]){0, 0, -1.6f}, 0.28f * show, 1, 0, white);
        break;
    }
    case H_BIRD: {
        if (h->state == 2)
            break;
        float x = (float)h->x, y = (float)h->y;
        if (h->state == 0) {   /* it hops and pecks */
            float hop = floorf(t * 0.7f + h->seed * 5), in_ = t * 0.7f + h->seed * 5 - hop, step = ease(in_ * 5);
            uint32_t a = number((uint32_t)hop, (uint32_t)h->x, (uint32_t)h->y), b = number((uint32_t)hop + 1, (uint32_t)h->x, (uint32_t)h->y);
            float ax = (float)(a & 15) - 7.5f, bx = (float)(b & 15) - 7.5f, ay = (float)(a >> 4 & 7) - 3.5f, by = (float)(b >> 4 & 7) - 3.5f;
            place(s, x + ax + (bx - ax) * step, y + ay + (by - ay) * step, 2.2f * sinf(3.14159f * (in_ < 0.2f ? 5 * in_ : 0)), p);
            int peck = in_ > 0.3f && (a & 256 ? sinf(18 * t) > 0.1f : 0);
            stand(v, peck ? C_BIRD_PECK : C_BIRD, p, bx < ax, show, white);
            float g[3] = {p[0], s3d_floor_at(s, x, y) + 0.3f, p[2] - 0.5f};
            quad(Q_SHADE + 1, g, (const float[3]){3.4f, 0, 0}, (const float[3]){0, 0, -1.7f}, 0.35f * show, 1, 0, white);
        } else {
            float u = h->state == 1 ? t : 2.2f - t, e = u * u * 0.5f + 0.35f * u;
            place(s, x, y, 2 + 42 * e, p);
            p[0] += 52 * h->away[0] * e;
            p[2] += 52 * h->away[1] * e;
            float d = h->state == 1 ? 1.0f : -1.0f, go[3] = {d * h->away[0], 0.35f, d * h->away[1]};
            float out = h->state == 1 ? 1 - ease((t - 1.7f) / 0.8f) : ease(t / 0.6f);
            fly(C_DARK_WING, C_DARK, p, go, 0.15f + 0.85f * sinf(34 * t + 7 * h->seed), 0.62f, show * out, white, 0);
        }
        break;
    }
    case H_MOUSE:
    case H_CRAWLER: {
        if (!h->state)
            break;
        float e = h->away[0], len = (float)(h->to - h->x), edge = (e < 0.5f ? e : 1 - e) * len / 9;
        place(s, (float)h->x + len * e, (float)h->y, 0, p);
        int step = h->amt > 0 && (int)(clock_ * 15) & 1;
        if (h->kind == H_MOUSE)
            stand(v, step ? C_MOUSE2 : C_MOUSE, p, h->away[1] < 0, show * ease(edge), white);
        else {
            p[1] += 0.4f;
            float w = 0.32f * (float)art_w[C_CRAWL], d = 0.32f * (float)art_h[C_CRAWL];
            picture(step ? C_CRAWL2 : C_CRAWL, p, (const float[3]){h->away[1] < 0 ? -w : w, 0, 0}, (const float[3]){0, 0, -d}, show * ease(edge), white);
        }
        if (h->kind == H_MOUSE) {
            p[1] += 0.3f;
            p[2] -= 0.5f;
            quad(Q_SHADE + 1, p, (const float[3]){5.5f, 0, 0}, (const float[3]){0, 0, -2}, 0.38f * show * ease(edge), 1, 0, white);
        }
        break;
    }
    case H_SPIDER: {   /* its web in the corner; it goes up and down on a thread */
        float side = (float)h->to, a[3] = {side * 6.5f, 0, 0}, c[3] = {0, 6.5f, 0};
        float q[3] = {h->at[0] + side * 6.5f, h->at[1] - 6.5f, h->at[2] + 0.7f};
        picture(C_WEB, q, a, c, 0.30f * show, white);
        float down = 7 + 7 * ease(1.6f * lump(0.23f * t, h->seed) + 0.5f) + 0.6f * sinf(1.9f * t);
        down = 1 + (down - 1) * (1 - h->amt);
        float x = h->at[0] + side * (9 + 1.1f * sinf(0.9f * t)), top = h->at[1] - 4;
        float th[3] = {x, top - 0.5f * down, h->at[2] + 1.4f};
        picture(C_THREAD, th, (const float[3]){0.22f, 0, 0}, (const float[3]){0, 0.5f * down, 0}, 0.45f * show, white);
        float moves = fabsf(lump(0.23f * t + 0.02f, h->seed) - lump(0.23f * t, h->seed)) > 0.008f;
        float sp[3] = {x, top - down, h->at[2] + 1.6f};
        picture(moves > 0 && (int)(t * 7) & 1 ? C_SPIDER2 : C_SPIDER, sp, (const float[3]){2.4f, 0, 0}, (const float[3]){0, 2.1f, 0}, show, white);
        break;
    }
    case H_FIREFLY: {
        const float col[3] = {0.78f, 1, 0.36f};
        float pulse = ease(1.7f * sinf((0.9f + 0.5f * h->seed) * t + 40 * h->seed) - 0.3f);
        place(s, (float)h->x + h->away[0] + 20 * lump(0.23f * t, h->seed), (float)h->y + h->away[1] + 13 * lump(0.19f * t, h->seed + 0.4f), 9 + 7 * lump(0.31f * t, h->seed + 0.7f), p);
        float a[3], c[3], A[3], B[3];
        for (int i = 0; i < 3; i++)
            a[i] = 1.5f * v->right[i], c[i] = 1.5f * v->up[i], A[i] = 7 * v->right[i], B[i] = 7 * v->up[i];
        quad(Q_HALO, p, A, B, 0.20f * pulse * show, 7, h->seed, col);
        quad(Q_SPARK, p, a, c, 0.85f * pulse * show, 1.5f, h->seed, col);
        break;
    }
    case H_DRIP: {
        float every = 3.5f + 4 * h->seed, u = fmodf(t, every), fall = 0.62f;
        place(s, (float)h->x, (float)h->y, 0, p);
        if (u < fall) {
            p[1] += 92 * (1 - (u / fall) * (u / fall));
            quad(Q_DROP, p, (const float[3]){0.45f, 0, 0}, (const float[3]){0, 2.2f, 0}, 0.6f * show * ease(4 * u), 0.5f, h->seed, white);
        } else if (u < fall + 0.8f) {
            float w = (u - fall) / 0.8f, r = 1.5f + 6 * w;
            p[1] += 0.5f;
            quad(Q_RING, p, (const float[3]){r, 0, 0}, (const float[3]){0, 0, -r}, 0.5f * (1 - w) * show, r, h->seed, white);
            for (int k = 0; k < 3; k++) {
                float a = 2.1f * (float)k + 6 * h->seed, q[3] = {p[0] + 7 * w * cosf(a), p[1] + 17 * w * (0.55f - w), p[2] + 5 * w * sinf(a)};
                if (q[1] > p[1])
                    quad(Q_DROP, q, (const float[3]){0.4f, 0, 0}, (const float[3]){0, 0.5f, 0}, 0.6f * show, 0.4f, h->seed, white);
            }
        }
        break;
    }
    case H_FISH: {   /* a shape under the water, that turns */
        float w = 0.28f * t + 6.28f * h->seed, x = (float)h->x + h->away[0] + 11 * lump(w, h->seed), y = (float)h->y + h->away[1] + 8 * lump(0.8f * w, h->seed + 0.5f);
        float gx = 11 * (lump(w + 0.04f, h->seed) - lump(w, h->seed)), gy = 8 * (lump(0.8f * w + 0.032f, h->seed + 0.5f) - lump(0.8f * w, h->seed + 0.5f));
        float l = sqrtf(gx * gx + gy * gy) + 1e-4f;
        if (!s3d_is_water((int)x, (int)y))
            break;
        place(s, x, y, 0.4f, p);
        gx /= l, gy /= l;
        picture((int)(t * 3) & 1 ? C_FISH2 : C_FISH, p, (const float[3]){4 * gx, 0, 4 * gy}, (const float[3]){1.9f * gy, 0, -1.9f * gx}, 0.34f * show,
                (const float[3]){0.5f, 0.8f, 0.9f});
        float ring = fmodf(t + 9 * h->seed, 11);
        if (ring < 1.4f) {
            float r = 2 + 6 * ring;
            quad(Q_RING, p, (const float[3]){r, 0, 0}, (const float[3]){0, 0, -r}, 0.35f * (1 - ring / 1.4f) * show, r, h->seed, white);
        }
        break;
    }
    }
}

const s3d_drop *s3d_life_draw(const s3d_view *v, const float light[3], int *n)
{
    const ct_scene *s = now;
    nq = 0;
    *n = 0;
    if (!s)
        return quads;
    int world = s->mode == CT_SCENE_WORLD;
    if (!world) {
        draw_clutter(s, v);
        draw_bugs(s, v);
        float t_[3];
        for (int k = 0; s3d_torch(k, t_); k++) {   /* what a torch hangs in */
            float show = seen_ ? seen_(t_[0], t_[2] - t_[1]) : 1, a[3], c[3], q[3];
            for (int i = 0; i < 3; i++)
                a[i] = 3.5f * v->right[i], c[i] = i == 1 ? 5.5f : 0, q[i] = t_[i] - (i == 1 ? 4.0f : i == 2 ? 1.6f : 0);
            if (s->mood == CT_MOOD_CAVE) {
                static const float ink[3][3] = {{0.45f, 1.25f, 1.45f}, {1.15f, 0.72f, 1.5f}, {0.55f, 1.45f, 0.95f}};
                int small = k % 3 == 1;
                for (int i = 0; i < 3; i++)
                    a[i] = (small ? 5.0f : 6.0f) * v->right[i], c[i] = i == 1 ? small ? 4.5f : 6.5f : 0, q[i] = t_[i] + (i == 1 ? small ? 4.0f : 6.0f : 0);
                picture(small ? C_CRYSTAL2 : C_CRYSTAL, q, a, c, show, ink[s->map_id % 3]);
                continue;
            }
            picture(C_TORCH, q, a, c, show, white);
        }
        draw_wild(s, v, light);
        draw_drones(v);
    }
    draw_air(s, v);
    if (s->sewer && !world)
        draw_sewer(s, v, light);
    for (int k = 0; k < n_homes && !world; k++)
        if (fabsf((float)homes[k].x - look[0]) < reach_ + 60 && fabsf((float)homes[k].y + look[1] - look[2]) < reach_ + 60)
            draw_home(s, v, &homes[k]);
    for (int k = 0; k < 3; k++) {
        const flock *f = &flocks[k];
        for (int j = 0; f->on && j < f->n; j++) {
            float own = fmodf(f->seed * 13 + 0.37f * (float)j, 1), t = f->t + 9 * own;
            float back = 11 * (float)((j + 1) / 2), out = (j & 1 ? 9.0f : -9.0f) * (float)((j + 1) / 2);
            float big = f->kind == F_PTERO ? 2.4f : 1.0f, p[3], go[3] = {f->hx, 0, f->hz}, beat, size, bank = 0;
            int wing = C_DARK_WING, body = C_DARK;
            p[0] = f->x - f->hx * back * big - f->hz * out * big + 2.5f * lump(0.9f * t, own);
            p[2] = f->z - f->hz * back * big + f->hx * out * big + 2.5f * lump(0.8f * t, own + 0.5f);
            p[1] = f->y + 2.5f * lump(0.7f * t, own + 0.2f);
            size = world ? 0.55f : 1.0f;
            if (f->kind == F_BATS) {   /* never straight */
                p[0] += 26 * lump(1.3f * t, own);
                p[2] += 24 * lump(1.7f * t, own + 0.4f);
                p[1] += 12 * lump(2.1f * t, own + 0.1f);
                go[0] += 1.3f * (lump(1.3f * t + 0.1f, own) - lump(1.3f * t, own)) * 2;
                go[2] += 1.7f * (lump(1.7f * t + 0.1f, own + 0.4f) - lump(1.7f * t, own + 0.4f)) * 2;
                wing = C_BAT_WING, body = C_BAT;
                beat = 0.1f + 0.95f * sinf(26 * t);
                size = world ? 0.5f : 0.9f;
            } else {   /* some beats, then they glide */
                float on = ease(1.5f + 2.5f * sinf(0.8f * t + 5 * own));
                float fast = f->kind == F_PTERO ? 5.0f : f->kind == F_GULLS ? 8.0f : 12.0f;
                beat = 0.16f + on * 0.62f * sinf(fast * t);
                bank = 0.12f * lump(0.5f * f->t, f->seed);
                if (f->kind == F_GULLS)
                    wing = C_GULL_WING, body = C_GULL;
                else if (f->kind == F_PTERO)
                    wing = C_PTERO_WING, body = C_PTERO, size *= 1.35f;
            }
            float ground = world ? s3d_world_height(p[0], p[2]) : look[1];
            shade(v, light, p, go, size * (float)art_w[wing] * (0.35f + 0.65f * cosf(beat)), ground, world ? 0.70f : 0.36f);
            fly(wing, body, p, go, beat, size, 1, white, bank);
        }
    }
    for (int k = 0; k < n_dinos && world; k++) {
        const dino *d = &dinos[k];
        float p[3] = {look[0] + round_to(d->x, look[0], s->map_w), s3d_world_height(d->x, d->z), look[2] + round_to(d->z, look[2], s->map_h)};
        if (fabsf(p[0] - look[0]) > reach_ + 60 || fabsf(p[2] - look[2]) > reach_ + 60)
            continue;
        static const float stride[3] = {7, 4.5f, 6};
        int two = d->going && fmodf(d->step, 2 * stride[d->kind]) > stride[d->kind];
        float hop = d->kind == D_RUNNER && d->going ? 1.6f * fabsf(sinf(3.14159f * d->step / stride[2])) : 0;
        if (d->kind == D_LONG)
            walker(v, light, two ? C_LONG_TAIL2 : C_LONG_TAIL, 2, p, 1.15f, d->flip, 0);
        else
            walker(v, light, (d->kind == D_HORNED ? C_HORNED : C_RUNNER) + two, 1, p, d->kind == D_HORNED ? 1.1f : 0.85f, d->flip, hop);
    }
    if (world && whale.on && s->life & CT_LIFE_DINOSAURS) {   /* a long neck out of the water */
        float t = whale.t, y = s3d_world_height(whale.x, whale.z), hx = whale.hx, size = 1.25f;
        float up = -18 + 22 * ease((t - 2) / 2.5f) + 0.8f * sinf(1.9f * t) - 22 * ease((t - 11) / 2.5f), p[3], a[3], c[3];
        for (int i = 0; i < 3; i++) {
            a[i] = hx * 0.5f * size * (float)art_w[C_SWIMMER] * v->right[i];
            c[i] = 0.5f * size * (float)art_h[C_SWIMMER] * v->up[i];
            p[i] = (i == 0 ? whale.x : i == 1 ? y : whale.z) + up * v->up[i];
        }
        quad(Q_SHADOW, (const float[3]){whale.x - 3 * hx, y + 0.5f, whale.z}, (const float[3]){13, 0, 0}, (const float[3]){0, 0, -5}, 0.42f * ease(t / 2) * ease((WHALE_T - t) / 3), 1, 0, white);
        if (t > 2 && t < 13.6f)
            picture(C_SWIMMER, p, a, c, 1, white);
        for (int k = 0; k < 5; k++) {   /* where the neck parts the water */
            float w = fmodf(t / 2.2f + 0.2f * (float)k, 1), born = t - 2.2f * w, r = 2 + 8 * w;
            if (born > 3 && born < 12)
                quad(Q_RING, (const float[3]){whale.x + hx * (3 - 11 * w), y + 0.6f, whale.z}, (const float[3]){r, 0, 0}, (const float[3]){0, 0, -0.6f * r}, 0.5f * (1 - w), r, 0.2f * (float)k, white);
        }
    }
    if (world && whale.on && !(s->life & CT_LIFE_DINOSAURS)) {   /* comes up, clears its blowhole twice, and dives with its tail up */
        float t = whale.t, y = s3d_world_height(whale.x, whale.z), dive = ease((t - 9.2f) / 3.2f), hx = whale.hx;
        float up = -11 + 12 * ease((t - 2) / 2) + 0.7f * sinf(1.7f * t) * (1 - dive) - 17 * ease((t - 10.6f) / 2.6f);
        float a = 0.16f * (1 - ease((t - 2.4f) / 2)) - 0.62f * dive, big = 0.78f;
        float go[3], over[3];
        for (int i = 0; i < 3; i++) {
            go[i] = hx * cosf(a) * v->right[i] + sinf(a) * v->up[i];
            over[i] = -hx * sinf(a) * v->right[i] + cosf(a) * v->up[i];
        }
        float under[3] = {whale.x, y + 0.5f, whale.z};   /* its dark shape in the water */
        quad(Q_SHADOW, under, (const float[3]){15, 0, 0}, (const float[3]){0, 0, -5}, 0.42f * ease(t / 2) * ease((WHALE_T - t) / 3), 1, 0, white);
        for (int k = 0; k < 2; k++) {
            float p[3], c[3], r[3];
            for (int i = 0; i < 3; i++) {
                r[i] = 8 * big * go[i];
                c[i] = 0.5f * (float)art_h[C_WHALE] * big * over[i];
                p[i] = (i == 1 ? y : under[i]) + up * v->up[i] + (k ? 1.0f : -1.0f) * r[i];
            }
            if (t > 2 && t < 13.4f)
                picture(k ? C_WHALE : C_WHALE_TAIL, p, r, c, 1, white);
        }
        for (int k = 0; k < 3; k++) {   /* rings where it comes up and goes down */
            static const float when[3] = {2.9f, 9.9f, 12.0f};
            float w = (t - when[k]) / 1.8f, r = 5 + 13 * w, p[3] = {whale.x + hx * (k == 1 ? 7.0f : 0.0f), y + 0.6f, whale.z};
            if (w > 0 && w < 1)
                quad(Q_RING, p, (const float[3]){r, 0, 0}, (const float[3]){0, 0, -0.7f * r}, 0.6f * (1 - w), r, 0.2f + 0.3f * (float)k, white);
        }
        for (int k = 0; k < 2; k++)
            for (int j = 0; j < 46; j++) {
                float own = fmodf(0.618f * (float)j, 1), w = t - (k ? 7.9f : 4.5f) - 0.022f * (float)j, turn = 2.4f * (float)j;
                if (w < 0 || w > 1.25f)
                    continue;
                float high = (26 + 8 * own) * w - 24 * w * w, wide = (1.0f + 3.6f * own) * w;
                float p[3] = {whale.x + hx * 7 * big + wide * cosf(turn) - hx * 2 * w, y, whale.z + wide * sinf(turn)};
                if (high < -3)
                    continue;
                for (int i = 0; i < 3; i++)   /* (as high as it looks from here) */
                    p[i] += (up + 4 * big + high) * v->up[i];
                if (j % 3 == 0) {   /* mist */
                    float r = 1.1f + 2.4f * w;
                    quad(Q_SPRAY, p, (const float[3]){r, 0, 0}, (const float[3]){0, r, 0}, 0.55f * (1 - w / 1.25f), r, own, white);
                } else
                    quad(Q_DROP, p, (const float[3]){0.4f, 0, 0}, (const float[3]){0, 0.55f, 0}, 0.85f * (1 - 0.6f * w), 0.5f, 0, white);
            }
    }
    if (world && leap.on) {   /* out of the water, over, and in again */
        float y = s3d_world_height(leap.x, leap.z), u = leap.t / 1.1f;
        for (int k = 0; k < 2; k++) {
            float w = leap.t - (k ? 1.05f : 0.0f), r = 1 + 5 * w, p[3] = {leap.x + leap.hx * (k ? 7.0f : -7.0f), y + 0.6f, leap.z};
            if (w < 0 || w > 1)
                continue;
            quad(Q_RING, p, (const float[3]){r, 0, 0}, (const float[3]){0, 0, -r}, 0.75f * (1 - w), r, 0.3f + (float)k, white);
            for (int j = 0; j < 7 && w < 0.5f; j++) {
                float a = 0.9f * (float)j, q[3] = {p[0] + 5 * w * cosf(a), p[1] + 19 * w * (0.5f - w), p[2] + 4 * w * sinf(a)};
                quad(Q_DROP, q, (const float[3]){0.3f, 0, 0}, (const float[3]){0, 0.42f, 0}, 0.8f, 0.4f, 0, white);
            }
        }
        if (u < 1) {
            float a = 1.15f * cosf(3.14159f * u), p[3] = {leap.x + leap.hx * (14 * u - 7), y + 5 * sinf(3.14159f * u) - 0.8f, leap.z};
            float w = 0.19f * (float)art_w[C_LEAPER], h = 0.19f * (float)art_h[C_LEAPER];
            picture(C_LEAPER, p, (const float[3]){leap.hx * w * cosf(a), w * sinf(a), 0}, (const float[3]){-leap.hx * h * sinf(a), h * cosf(a), 0},
                    ease(8 * u) * ease(8 * (1 - u)), white);
        }
    }
    *n = 6 * nq;
    return quads;
}
