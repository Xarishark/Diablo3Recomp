// SPDX-License-Identifier: GPL-2.0-only
// Diablo III mods (PC Settings > Mods, GitHub #4): offline seasons, season buffs / community events and a few cheats.
//
// Derived from d3hack (https://github.com/god-jester/d3hack, Copyright (C) god-jester and the d3hack contributors,
// GNU GPL version 2) through its port to the game's update 2.7.7 in the Android port "Diablo III Mobile"
// (https://github.com/Desm0nt/diablo3-port, dm/host/hle_d3_mods.c, GPL-2.0): the addresses (2.7.7, main build
// 2607a74f), the offline-season and community-event XVars and how they are set, and the code sites. Licence text:
// d3_mods.LICENSE next to this file. Because of this file the program as a whole is distributed under GPL-2.0.
//
// How it works here (a static recompilation, not the game's own ARM code): the code sites are compiled into the
// generated game code in both forms, the game's instruction and d3hack's (tools/gen.py with d3_gen_patch.py
// MOD_VARIANTS), and d3_mods_word picks one at run time; d3hack's hooks are function entries that ask d3_mods_fn first
// (MOD_ENTRIES), which may answer the function or run the game's own through call_orig; the XVars (the game's named
// settings: Season.Num / State / OverrideEnabled, CommunityEvent*) are set through the game's own setters (XVarUint32::Set
// main+0xa273c0, XVarBool::Set main+0xa26fc0, dirty flags 3) on the game's main thread at its controller poll
// (input.c fill_state -> d3_mods_pump), checked first (vtable, registered name), and set again every ~5 s: offline the
// game never loads the seasons / config files, so nothing else writes them.
//
// Settings (larecomp.ini): d3_season = 0 (off) or 14..40, d3_buffs = bit mask of k_buffs (bit 31: the season's own theme),
// d3_cheats = bit mask of D3C_*, d3_loot = D3L_*, d3_move / d3_atk = speed in percent. Everything is off by default.
// Changes apply after a restart.
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "../cpu.h"
#include "../hle.h"
#include "../paths.h"
#include "../settings.h"
#include "d3_mods.h"
#include <time.h>

extern bool game_is_d3(void);
extern void guest_call(Cpu *c, uint64_t addr);

#define MAIN 0x7000000000ull
#define M8(off) (*(volatile uint8_t *)(uintptr_t)(MAIN + (off)))
#define M32(off) (*(volatile uint32_t *)(uintptr_t)(MAIN + (off)))
#define M64(off) (*(volatile uint64_t *)(uintptr_t)(MAIN + (off)))

// ---- XVars (main bss; vtable = *(GOT) + 0x10; name at +8; value at +0xb0)
enum { GOT_VT_BOOL = 0x115a388, GOT_VT_U32 = 0x115a398, F_BOOL_SET = 0xa26fc0, F_U32_SET = 0xa273c0,
       V_SEASON_NUM = 0x1a1bd78, V_SEASON_STATE = 0x1a1be30, V_SEASON_OVR = 0x1a1c1c8,
       V_EV_ENABLED = 0x18ffbe0, V_EV_SEASONONLY = 0x18ffc98, V_BUFF_START = 0x1771758, V_BUFF_END = 0x1771760,
       V_EGG_FLAG = 0x1771820 };
typedef struct { const char *key, *label; uint32_t var; const char *name; int community; } Buff;
static const Buff k_buffs[D3_BUFF_COUNT] = {
    {"goblins", "Double Treasure Goblins", 0x1900138, "CommunityEventDoubleTreasureGoblins", 1},
    {"bags", "Double Bounty Bags", 0x19001f0, "CommunityEventDoubleBountyBags", 1},
    {"grandeur", "Royal Grandeur (2 items fewer)", 0x19002a8, "CommunityEventRoyalGrandeur", 1},
    {"nightmares", "Legacy of Nightmares (2 items fewer)", 0x1900360, "CommunityEventLegacyOfNightmares", 1},
    {"triune", "Triune's Will", 0x1900418, "CommunityEventTriunesWill", 1},
    {"pandemonium", "Pandemonium", 0x19004d0, "CommunityEventPandemonium", 1},
    {"kanai", "Kanai's Powers", 0x1900588, "CommunityEventKanaiPowers", 1},
    {"tempests", "Trials of Tempests", 0x1900640, "CommunityEventTrialsOfTempests", 1},
    {"clones", "Shadow Clones", 0x19006f8, "CommunityEventShadowClones", 1},
    {"cube4", "Fourth Kanai's Cube Slot", 0x19007b0, "CommunityEventFourthKanaisCubeSlot", 1},
    {"ethereal", "Ethereal Items", 0x1900868, "CommunityEventEthrealItems", 1},  // (sic, the game's spelling)
    {"shards", "Soul Shards", 0x1900920, "CommunityEventSoulShards", 1},
    {"swarm", "Swarm Rifts", 0x19009d8, "CommunityEventSwarmRifts", 1},
    {"sanctified", "Sanctified Items", 0x1900a90, "CommunityEventSanctifiedItems", 1},
    {"alchemy", "Dark Alchemy", 0x1900b48, "CommunityEventDarkAlchemy", 1},
    {"nesting", "Nesting Portals", 0x18ff848, "CommunityEventNestingPortals", 1},
    {"keystones", "Double Rift Keystones", 0x18fffc8, "CommunityEventDoubleRiftKeystones", 1},
    {"bloodshards", "Double Blood Shards", 0x1900080, "CommunityEventDoubleBloodShards", 1},
    {"anniversary", "Anniversary Event", 0x18ffa70, "AnniversaryEnabled", 0},
    {"eggworld", "Whimsyshire / Cow Level Event", 0x18ffb28, "EasterEggWorldEnabled", 0},
};
// the theme each season had (public season history; seasons without a theme buff are not listed)
static const struct { int season; uint32_t mask; } k_themes[] = {
    {14, 1u << 0}, {15, 1u << 1}, {16, 1u << 2}, {17, 1u << 3}, {18, 1u << 4}, {19, 1u << 5}, {20, 1u << 6},
    {21, 1u << 7}, {22, 1u << 8 | 1u << 9}, {24, 1u << 10}, {25, 1u << 11}, {26, 1u << 12}, {27, 1u << 13}, {28, 1u << 14},
    {29, 1u << 15}, {30, 1u << 11}, {31, 1u << 6}, {32, 1u << 10}, {33, 1u << 8 | 1u << 9}, {34, 1u << 13},
    {35, 1u << 5}, {36, 1u << 11}, {37, 1u << 6},
};

const char *d3_buff_label(int i) { return i >= 0 && i < D3_BUFF_COUNT ? k_buffs[i].label : ""; }
uint32_t d3_season_theme(int season) {
    for (unsigned i = 0; i < sizeof k_themes / sizeof *k_themes; i++)
        if (k_themes[i].season == season) return k_themes[i].mask;
    return 0;
}

// ---- cheats: the Mods tab's rows (bit i of d3_cheats), d3hack's [rare_cheats] / [challenge_rifts]
static const struct { const char *label, *desc; } k_cheats[D3_CHEAT_COUNT] = {
    {"All Difficulties", "Every difficulty unlocked."},
    {"Free Kanai's Cube", "Kanai's Cube recipes take no materials and work even without them."},
    {"Instant Town Portal", "Town Portal and the Book of Cain without the wait."},
    {"No Cooldowns", "Skills are ready again at once."},
    {"Instant Crafting", "Identify, craft, enchant and Kanai's Cube recipes finish at once."},
    {"Gem Upgrades Always Work", "Legendary gem upgrades always succeed."},
    {"Fast Gem Upgrades", "The legendary gem upgrade takes less time."},
    {"Gems To Level 150", "One upgrade takes a legendary gem to level 150."},
    {"Infinite Resource", "Skills cost no Fury, Mana, Spirit or other resource."},
    {"Extra Rift Orbs", "Elites in greater rifts drop many progress orbs."},
    {"Equip Same Legendary Twice", "Wear two copies of a legendary that normally allows one."},
    {"Easy Kill Damage", "Huge damage against what you hit (works with God Mode)."},
    {"Red Damage Numbers", "Floating damage numbers in red."},
    {"Drop Any Item", "Items that normally can't drop can (Staff of Herding parts and others)."},
    {"Guaranteed Legendaries", "Every Kadala gamble is a legendary (Kanai's Cube recipes always make one anyway). "
                               "Other drops are not changed."},
    {"Socket Any Gem Anywhere", "Any gem goes into any socket."},
    {"Auto Pickup", "Loot - gear and gems too - is picked up by walking near it."},
    {"God Mode", "Your hero can't be hurt or stopped (also infinite resource)."},
    {"Debug Flags", "The developers' flags: every hit critical and crushing, item details shown, and more."},
    {"Equip In Any Slot", "Any item goes into any equipment slot."},
    {"Challenge Rift Offline", "The weekly Challenge Rift without servers. Needs the rift files from d3hack in the "
                               "challenge_rifts folder (see the README)."},
    {"No Rift Close Timer", "A rift closes as soon as you turn it in at Orek, without the 30-second wait. "
                            "Pick up your loot first."},
    {"Unlock All Cosmetics", "Every wing, pet, pennant, portrait frame and transmog look is learned when you enter a "
                             "game. They stay learned on your account, also after this is turned off."},
    {"Unlimited Challenge Rift Rewards", "Every Challenge Rift you beat in time earns its reward cache, not only the "
                                         "first one each week. Needs Challenge Rift Offline."},
    {"Keep Heroes Across Seasons", "Seasonal heroes of an earlier season play on as seasonal heroes of the Offline "
                                   "Season chosen above (Play Hero, the seasonal stash) instead of being offered Rebirth. "
                                   "They keep their old season: with this off they are offered Rebirth again."},
    {"No amiibo Cooldown", "The amiibo Portal works again at once, not once a day (both the Loot Goblin and the "
                           "other amiibo)."},
    {"Items Don't Wear Out", "Equipped items lose no durability, not in fights and not when you die, so they never "
                             "need repair. Items that are already damaged stay as they are until repaired."},
    {"Altars Need No Ingredients", "Altar of Rites nodes unlock without their materials or items, and nothing is "
                                   "taken (an item you offer anyway is kept)."},
    {"Transmog Ethereal Items", "Ethereal items can take other looks at the Mystic, and their looks can be used on "
                                "other items, like any legendary."},
    {"Transmog Any Hand Look", "Everything held in the hands - one-handed and two-handed weapons, shields, off-hands, "
                               "quivers - shares one pool of looks at the Mystic: a shield can look like a sword, a "
                               "dagger like an axe."},
};
const char *d3_cheat_info(int i, const char **desc) {
    if (i < 0 || i >= D3_CHEAT_COUNT) return "";
    if (desc) *desc = k_cheats[i].desc;
    return k_cheats[i].label;
}
// instruction variants (tools/d3_gen_patch.py MOD_VARIANTS, the same sites): main offset, the variant word, the cheat
static const struct { uint32_t off, word, cheat; } k_sites[] = {
    {0x9e3350, 0x52800018, D3C_PORTAL},
    {0x7397d0, 0x1e2703e0, D3C_COOLDOWNS}, {0x7f8a60, 0x2a0003e0, D3C_COOLDOWNS}, {0x9bc63c, 0x1e2703e8, D3C_COOLDOWNS},
    {0x9bc928, 0x1e2703e8, D3C_COOLDOWNS},
    {0x20636c, 0xd503201f, D3C_CRAFT}, {0x40fa20, 0x11001508, D3C_CRAFT}, {0x1dcfa4, 0x11000508, D3C_CRAFT},
    {0x236d20, 0x52800008, D3C_CRAFT}, {0x236d24, 0x52800009, D3C_CRAFT}, {0x236d28, 0x5280000a, D3C_CRAFT},
    {0x236d30, 0x52800008, D3C_CRAFT},
    {0x8819d4, 0xf9005bfa, D3C_CUBE}, {0x235840, 0xb900451f, D3C_CUBE},
    {0x2350c0, 0xd503201f, D3C_CUBE}, {0x6a2b9c, 0xf100075f, D3C_CUBE}, {0x882d0c, 1, D3C_CUBE},
    {0x6a4b38, 0x14000006, D3C_TMOG_ETHEREAL}, {0x6a5620, 0xd503201f, D3C_TMOG_ETHEREAL},
    {0x6a265c, 0x1e2e1008, D3C_GEM100}, {0x349ba8, 1, D3C_GEMFAST}, {0x7dfa58, 1, D3C_GEM150},
    {0x47ad7c, 0xd503201f, D3C_RESOURCE}, {0x844ce4, 0x52807ce3, D3C_ORBS}, {0x4fbae4, 0x14000017, D3C_LEGENDARY},
    {0x97f65c, 0x528f78e9, D3C_EASYKILL}, {0x97f660, 0x72abb289, D3C_EASYKILL}, {0x0bb550, 0x52801fe9, D3C_REDDMG},
    {0x504d78, 0x12800000, D3C_DROPANY},
    {0x88f92c, 0xd503201f, D3C_LEGCHANCE}, {0x88f934, 0xd503201f, D3C_LEGCHANCE}, {0x88f93c, 0x14000063, D3C_LEGCHANCE},
    {0x88fac4, 0xd503201f, D3C_LEGCHANCE}, {0x88fae0, 0x140000d4, D3C_LEGCHANCE},
    {0x4fa01c, 0x528000b9, D3C_ANYGEM}, {0x4fa024, 0x14000028, D3C_ANYGEM}, {0x4f99dc, 0xd503201f, D3C_AUTOPICKUP}, {0x4f99ec, 0x14000006, D3C_AUTOPICKUP},
    {0x04ee18, 0x14000001, D3C_CRFARM}, {0x04ef28, 0x17ffffbd, D3C_CRFARM},
    {0x1bd07c, 1, D3C_KEEPSEASON}, {0x358a88, 1, D3C_KEEPSEASON},
};
// (GitHub #22) Experience / Gold multipliers and the stash size: the Mods tab's choices
const int d3_mult_values[D3_MULT_COUNT] = {1, 2, 3, 5, 10, 25, 50, 100, 500, 1000, 5000, 10000};
int d3_stash_choice(int i) { return i > 0 && i < D3_STASH_COUNT ? D3_STASH_BASE + 20 * i : 0; }
enum { NSITES = sizeof k_sites / sizeof *k_sites };

// the settings as read at start (changes apply after a restart: the game builds its season state once)
static _Atomic int g_init;
static int g_season, g_loot, g_cr, g_xp = 1, g_gold = 1, g_mats = 1, g_stash;
static uint32_t g_buffs, g_cheats;
static float g_move = 1, g_atk = 1;
static struct { uint64_t addr; uint32_t word; bool gamble; } g_words[NSITES];
static int g_nwords;
static void cr_load(void);
static void init(void) {
    if (atomic_load_explicit(&g_init, memory_order_acquire)) return;
    static atomic_flag busy = ATOMIC_FLAG_INIT;
    if (atomic_flag_test_and_set(&busy)) {
        while (!atomic_load_explicit(&g_init, memory_order_acquire)) {}
        return;
    }
    if (game_is_d3()) {
        g_season = g_settings.d3_season >= 1 && g_settings.d3_season <= 99 ? g_settings.d3_season : 0;
        g_buffs = g_settings.d3_buffs & ((1u << D3_BUFF_COUNT) - 1);
        if (g_settings.d3_buffs & D3_BUFFS_THEME) g_buffs |= d3_season_theme(g_season);
        g_cheats = g_settings.d3_cheats & ((1u << D3_CHEAT_COUNT) - 1);
        if (g_cheats & D3C_GOD) g_cheats |= D3C_RESOURCE;  // (d3hack: super god mode implies infinite MP)
        g_loot = g_settings.d3_loot > 0 && g_settings.d3_loot < D3L_COUNT ? g_settings.d3_loot : 0;
        if (g_settings.d3_move >= 10 && g_settings.d3_move <= 1000) g_move = g_settings.d3_move / 100.0f;
        if (g_settings.d3_atk >= 10 && g_settings.d3_atk <= 1000) g_atk = g_settings.d3_atk / 100.0f;
        if (g_settings.d3_xp > 1 && g_settings.d3_xp <= 10000) g_xp = g_settings.d3_xp;
        if (g_settings.d3_gold > 1 && g_settings.d3_gold <= 10000) g_gold = g_settings.d3_gold;
        if (g_settings.d3_mats > 1 && g_settings.d3_mats <= 10000) g_mats = g_settings.d3_mats;
        if (g_settings.d3_stash > 0 && g_settings.d3_stash <= D3_STASH_MAX) g_stash = g_settings.d3_stash;
        if (!(g_cheats & D3C_CHALLENGE)) g_cheats &= ~D3C_CRFARM;
        if (!g_season) g_cheats &= ~D3C_KEEPSEASON;
        for (int i = 0; i < NSITES; i++)
            if (g_cheats & k_sites[i].cheat) {
                g_words[g_nwords].addr = MAIN + k_sites[i].off, g_words[g_nwords].word = k_sites[i].word;
                g_words[g_nwords++].gamble = k_sites[i].cheat == D3C_LEGCHANCE;
            }
        if (g_cheats & D3C_CHALLENGE) cr_load();
        if (g_season || g_buffs || g_cheats || g_loot || g_move != 1 || g_atk != 1 || g_xp != 1 || g_gold != 1 || g_mats != 1 || g_stash)
            LOG("[d3mods] season %d, buffs %#x, cheats %#x (%d code sites), legendary drops %d, speed x%.2f, attack x%.2f, "
                "experience x%d, gold x%d, materials x%d, stash %d, Challenge Rift %s (GPL-2.0 code from d3hack / Diablo III Mobile)\n",
                g_season, g_buffs, g_cheats, g_nwords, g_loot, g_move, g_atk, g_xp, g_gold, g_mats, g_stash, g_cr ? "on" : "off");
    }
    atomic_store_explicit(&g_init, 1, memory_order_release);
}
int d3_mods_season(void) { init(); return g_season; }
static bool cheat(uint32_t bit) { init(); return (g_cheats & bit) != 0; }

// (GitHub #31) Guaranteed Legendaries: d3hack's five sites (0x88f92c..0x88fae0) are in the treasure-class roll every drop
// goes through (main+0x88f2e0), so every drop anywhere was a legendary. Kanai's Cube makes its legendaries without that
// roll (main+0x7dee00 / 0x882340 set the quality themselves). Kadala's gamble (main+0x497d80 -> 0x892d10 -> 0x88b670 ->
// 0x88f2e0) sets in its loot parameters "no magic find" (+0x20) and "the crafters' ancient chance" (+0x40); monster,
// chest and cache drops don't set both. At the sites x23 is those parameters (the roll's x0, main+0x88f8ec).
enum { LP_VENDOR = 0x14, LP_NO_MF = 0x20, LP_CRAFTER_ANCIENT = 0x40 };
static bool gamble_roll(void) {
    Cpu *c = kernel_current_cpu();
    uint64_t p = c ? c->x[23] : 0;
    if (p < 0x10000 || (p & 3)) return false;
    bool yes = LD32(p + LP_NO_MF) && LD32(p + LP_CRAFTER_ANCIENT);
    if (getenv("D3_MODS_LOG")) {
        static int n;
        if (n++ < 24)
            LOG("[d3mods] guaranteed legendaries: roll with no magic find %u, crafter chance %u, vendor %u -> %s\n",
                LD32(p + LP_NO_MF), LD32(p + LP_CRAFTER_ANCIENT), LD32(p + LP_VENDOR), yes ? "legendary" : "the game's");
    }
    return yes;
}
// The generated code's instruction variants (tools/gen.py, d3_gen_patch.py MOD_VARIANTS): the word to run instead, 0 = the
// game's own instruction.
uint32_t d3_mods_word(uint64_t addr) {
    init();
    for (int i = 0; i < g_nwords; i++)
        if (g_words[i].addr == addr) return g_words[i].gamble && !gamble_roll() ? 0 : g_words[i].word;
    return 0;
}

// ---- hooks: a game function's entry asks d3_mods_fn first (tools/d3_gen_patch.py MOD_ENTRIES); a hook that wraps the
// game's function runs it through call_orig, whose next entry is let through
static __thread uint64_t t_pass;
static void call_orig(Cpu *c, uint64_t fn) { t_pass = fn; guest_call(c, fn); }
static float s_get(const Cpu *c, int r) { uint32_t u = (uint32_t)c->v[r]; float f; memcpy(&f, &u, 4); return f; }
static void s_set(Cpu *c, int r, float f) { uint32_t u; memcpy(&u, &f, 4); c->v[r] = u; }
static uint64_t gcall3(Cpu *c, uint32_t fn, uint64_t a0, uint64_t a1, uint64_t a2) {
    c->x[0] = a0, c->x[1] = a1, c->x[2] = a2;
    guest_call(c, MAIN + fn);
    return c->x[0];
}
// game functions (2.7.7; d3hack's 2.7.6 address in Diablo III Mobile's table)
enum { F_MOVESPEED = 0x0c8000, F_ATKSPEED = 0x6cc700, F_INSLOT = 0x489280, F_ANCIENT = 0x88dee0, F_INITWORLD = 0x8128a0,
       F_SRVLOCAL = 0x4c7e80, F_STARTUP = 0x4c7df0, F_PLFIRST = 0x51f8c0, F_PLNEXT = 0x51f970, F_ACDGET = 0x669cb0,
       F_ACTORGET = 0x86e070, F_ACTORFLAG = 0x86f940, F_ATTRSETI = 0x46fc00, F_ATTRSETF = 0x46fb80,
       O_APPGLOBALS = 0x1905610, GOT_APPGLOBALS = 0x114a840,
       F_PUBFILE = 0x066b10, F_PUBFILE_DONE = 0x070850, F_CR_DATA = 0x185f70, F_CR_FAILED = 0x185aa0, F_CR_SAVE = 0x04edc0,
       F_CR_GRANT = 0x7764e0, F_SEASON_NUM = 0x72e090, F_IS_SEASONAL = 0x4c8df0,
       F_XP_ADD = 0x79ff40, F_CURRENCY = 0x47ffb0, F_CR_HANDLE = 0x775cd0, F_ATTRGETI = 0x46fb20, F_STACKQTY = 0x4852d0,
       F_DURABILITY = 0x503df0, F_DEATH_DURABILITY = 0x841ac0, F_IS_LEGENDARY = 0x4f48e0, F_ALWAYS_ANCIENT = 0x50e910,
       F_CAN_ANCIENT = 0x504f90 };
// attribute ids (d3hack attributes.hpp, checked for 2.7.7 by Diablo III Mobile)
enum { A_INVULNERABLE = 0x69, A_APS_TOTAL = 0xc9, A_IMMUNE_KNOCKBACK = 0x12d, A_STUN_IMMUNE = 0x134, A_FREEZE_IMMUNE = 0x13a,
       A_SLOWDOWN_IMMUNE = 0x14b, A_GETHIT_IMMUNE = 0x14c, A_FEAR_IMMUNE = 0x231, A_IMMUNE_CHARM = 0x2c7, A_IMMUNE_BLIND = 0x2c8,
       A_GOD = 0x44d, A_ITEMS_INDESTRUCTIBLE = 0x4c0, A_RECEIVED_SEASONAL_LEGENDARY = 0x519, A_SHARED_STASH_SLOTS = 0x9,
       A_LEVEL = 0x39, A_DURABILITY_CUR = 0x17c };
// LootSpecifier as LootRollForAncientLegendary reads it (Diablo III Mobile: d3hack's struct is 4 bytes off here)
// (+ the item's GBID, its legendary item level, the looter's level, "crafted": GitHub #31)
enum { LS_GBID = 0x8, LS_ILVL = 0x1c, LS_LEVEL = 0x28, LS_IS_CRAFTER = 0x40, LS_CRAFTER_CHANCE = 0x64, LS_NO_ANCIENT = 0x68,
       LS_NO_PRIMAL = 0x6c, LS_ANCIENT_RANK = 0xd8 };

// d3hack _lobby.hpp FlagsAreFun
static void flags_are_fun(void) {
    if (M64(GOT_APPGLOBALS) != MAIN + O_APPGLOBALS) return;
    volatile uint32_t *f = (volatile uint32_t *)(uintptr_t)(MAIN + O_APPGLOBALS + 0x40);  // dwDebugFlags 1..3
    f[0] |= 1u << 0x6 | 1u << 0xe | 1u << 0xf | 1u << 0x17 | 1u << 0x19;  // all hits crit, all skills, item affixes / attributes, get-hit
    f[1] |= 1u << 0xd | 1u << 0x3 | 1u << 0x14 | 1u << 0x16 | 1u << 0x15;  // overkill, crushing blow, floating numbers, class
    f[2] |= 1u << 0x5 | 1u << 0x4 | 1u << 0x0 | 1u << 0x1;  // ancient rolls succeed / primal, no low-health glow, collector's
}
// d3hack _lobby.hpp EnableGod: every player's actor
static void enable_god(Cpu *c) {
    static const uint32_t attrs[] = {A_GOD, A_INVULNERABLE, A_ITEMS_INDESTRUCTIBLE, A_IMMUNE_KNOCKBACK, A_IMMUNE_BLIND,
                                     A_IMMUNE_CHARM, A_STUN_IMMUNE, A_FEAR_IMMUNE, A_SLOWDOWN_IMMUNE, A_FREEZE_IMMUNE,
                                     A_GETHIT_IMMUNE};
    uint64_t pl = gcall3(c, F_PLFIRST, 0, 0, 0);
    for (int n = 0; pl && n < 16; n++, pl = gcall3(c, F_PLNEXT, pl, 0, 0)) {
        int32_t id = (int32_t)LD32(pl + 4);
        if (id == -1) continue;
        uint64_t acd = gcall3(c, F_ACDGET, (uint32_t)id, 0, 0);
        if (!acd) continue;
        uint64_t actor = gcall3(c, F_ACTORGET, LD32(acd + 0x14), 0, 0);
        if (!actor) continue;
        uint32_t aid = LD32(actor);
        for (int bit = 0; bit < 3; bit++) gcall3(c, F_ACTORFLAG, aid, bit == 2 ? 4 : bit, 1);  // god, easy kill, no collision
        for (unsigned i = 0; i < sizeof attrs / sizeof *attrs; i++) gcall3(c, F_ATTRSETI, acd, attrs[i] | 0xfffff000u, 1);
    }
}
// d3hack _lobby.hpp EnumGBIDUnlocks (cosmetics part): every item in the game's balance data (GBEnumerate(GB_ITEMS)) that
// is a cosmetic (GetCosmeticItemType != 0: 1 wings, 2 pennant, 3 pet, 4 portrait frame) is learned for the player,
// as the game does when one drops (SCosmeticItems_LearnPet / _LearnCosmeticItem; account-wide, saved with the account).
// 2.7.7 addresses = d3hack's 2.7.6 + 0x100 (functions checked: prologues and arguments as d3hack's prototypes).
enum { F_GBENUM = 0x6cb880, F_GBPOOL = 0x6cbda0, F_COSTYPE = 0x4b1790, F_LEARN = 0x7c2d50, F_LEARNPET = 0x7c3050,
       GB_ITEMS = 2 };
// (GitHub #38) The amiibo Portal item: the game only reads an amiibo through it (main+0x2c9bb0 checks the hero has
// one, main+0x48ee90(player ACD id, actor SNO, &item id) -> -1 none), and heroes from some saves have none. With the
// amiibo Portal setting on, a hero without one gets one in the bag: the actor SNO of "Amiibo_Portal_Device"
// (main+0x748450(1, name): 0x74f6d) for the check, the item's GBID 0x91fc80b3 (read from a hero's own portal: handle
// {2, GBID} at item ACD +0x38) for LootQuickCreateItem(GBHandle *, 1) (main+0x890b10, d3hack's 2.7.6 0x890a10) -> item
// ACD id, then SACDInventoryPickupOrSpillOntoGround(player ACD *, item ACD *, 0, 0, 1) (main+0x490f90, as the cube's
// recipes give their items). D3_NO_AMIIBO_GIFT=1: not.
enum { F_SNO_OF = 0x748450, S_AMIIBO_PORTAL = 0xe6d9ff, F_FIND_ITEM = 0x48ee90, F_QUICK_ITEM = 0x890b10,
       F_PICKUP = 0x490f90 };
#define GBID_AMIIBO_PORTAL 0x91fc80b3u
// (GitHub #46) main+0x48ee90 looks only in the bag (inventory slot 0), so a portal put in the stash got a new one at
// every start. Its walker main+0x48c810(ACD *, slot, 6, callback main+0x48ef50, ctx {u64 count, u32 actor SNO, u32
// item id}) is called here for the bag, the equipment slots and the shared stash (slot 0xf, d3hack
// SLOT_PLAYER_SHARED_STASH) - every player slot but the buyback list (0xe).
enum { F_INV_WALK = 0x48c810, F_INV_MATCH = 0x48ef50 };
static uint32_t amiibo_portal_find(Cpu *c, uint32_t acd_id, uint32_t sno, int *slot_out, uint64_t *count_out) {
    uint64_t pacd = gcall3(c, F_ACDGET, acd_id, 0, 0);
    if (!pacd) return 0xffffffffu;
    static uint32_t ctx[4];  // {count lo, count hi, actor SNO, item id}
    uint32_t first = 0xffffffffu;
    uint64_t total = 0;
    for (int slot = 0; slot <= 0x10; slot++) {
        if (slot == 0xe) continue;
        ctx[0] = ctx[1] = 0, ctx[2] = sno, ctx[3] = 0xffffffffu;
        c->x[3] = MAIN + F_INV_MATCH, c->x[4] = (uint64_t)(uintptr_t)ctx;
        gcall3(c, F_INV_WALK, pacd, (uint64_t)slot, 6);
        uint64_t n = ctx[0] | (uint64_t)ctx[1] << 32;
        if (ctx[3] != 0xffffffffu) {
            if (getenv("D3_MODS_LOG")) LOG("[d3mods] amiibo Portal: slot %d holds %llu (item %#x)\n", slot,
                                           (unsigned long long)(n ? n : 1), ctx[3]);
            total += n ? n : 1;
            if (first == 0xffffffffu) first = ctx[3], *slot_out = slot;
        }
    }
    *count_out = total;
    return first;
}
static void amiibo_portal_give(Cpu *c, uint32_t acd_id) {
    if (!g_settings.d3_amiibo || getenv("D3_NO_AMIIBO_GIFT")) return;
    uint32_t sno = (uint32_t)gcall3(c, F_SNO_OF, 1, MAIN + S_AMIIBO_PORTAL, 0);
    if (sno == 0xffffffffu || !sno) { LOG("[d3mods] amiibo Portal: no actor Amiibo_Portal_Device\n"); return; }
    static uint32_t found;
    int slot = -1;
    uint64_t count = 0;
    found = amiibo_portal_find(c, acd_id, sno, &slot, &count);
    if (found != 0xffffffffu) {
        LOG("[d3mods] amiibo Portal: the hero has one (item %#x, %s, %llu in all)\n", found,
            slot == 0 ? "bag" : slot == 0xf ? "stash" : "equipped", (unsigned long long)count);
        return;
    }
    static uint32_t handle[2];
    handle[0] = 2, handle[1] = GBID_AMIIBO_PORTAL;
    uint32_t item = (uint32_t)gcall3(c, F_QUICK_ITEM, (uint64_t)(uintptr_t)handle, 1, 0);
    uint64_t pacd = gcall3(c, F_ACDGET, acd_id, 0, 0), iacd = item == 0xffffffffu ? 0 : gcall3(c, F_ACDGET, item, 0, 0);
    if (!pacd || !iacd) { LOG("[d3mods] amiibo Portal: could not make one (item %#x)\n", item); return; }
    c->x[3] = 0, c->x[4] = 1;
    gcall3(c, F_PICKUP, pacd, iacd, 0);
    found = 0xffffffffu;
    gcall3(c, F_FIND_ITEM, acd_id, sno, (uint64_t)(uintptr_t)&found);
    LOG("[d3mods] amiibo Portal: the hero had none: one put in the bag (item %#x, %s)\n", item,
        found != 0xffffffffu ? "found there now" : "NOT found after");
}

// (GitHub #40) transmog looks too: SItemCrafting_TryUnlockTransmog(GBID, Player *, must be in inventory, send update)
// main+0x87ff40 (d3hack's 2.7.6 0x87fe40; its UnlockAll does the same for every item)
enum { F_TMOG_UNLOCK = 0x87ff40 };
// (Transmog Any Hand Look: the groups as the game has them, the item's "unidentified" check, "is this look learned")
enum { F_TMOG_SLOT = 0x6a4b20, F_UNIDENTIFIED = 0x4f3cf0, F_TMOG_LEARNED = 0x6a51e0 };
static __thread bool t_tmog_raw;
static _Atomic unsigned g_save_jobs;  // save jobs the game queued (the hook at main+0x5de10)
static void unlock_cosmetics(Cpu *c, uint32_t acd_id, uint64_t player) {
    // (XPooledList<GBHandle>: head +0, tail +8, count +0x10, node allocator +0x18, constructed +0x20; a node is
    // {GBHandle {type, gbid}, prev, next})
    static uint64_t list[5];
    memset(list, 0, sizeof list);
    list[3] = gcall3(c, F_GBPOOL, 0, 0, 0);
    list[4] = 1;
    gcall3(c, F_GBENUM, GB_ITEMS, (uint64_t)(uintptr_t)list, 0);
    int n = 0, learned[5] = {0}, tmogs = 0;
    for (uint64_t node = list[0]; node && n < 100000; node = LD64(node + 0x10), n++) {
        if (LD32(node) != GB_ITEMS) break;
        uint32_t gbid = LD32(node + 4);
        if (player) {
            c->x[3] = 1;
            if ((uint32_t)gcall3(c, F_TMOG_UNLOCK, gbid, player, 0) & 1) tmogs++;
        }
        uint32_t type = (uint32_t)gcall3(c, F_COSTYPE, gbid, 0, 0);
        if (type == 0 || type > 4) continue;
        uint32_t ok;
        if (type == 3) ok = (uint32_t)gcall3(c, F_LEARNPET, acd_id, gbid, 0);
        else { c->x[3] = 0; ok = (uint32_t)gcall3(c, F_LEARN, acd_id, gbid, type); }
        if (ok & 1) learned[type]++;
    }
    LOG("[d3mods] cosmetics: %d items looked at, newly learned: %d wings, %d pennants, %d pets, %d portrait frames, "
        "%d transmog looks\n", n, learned[1], learned[2], learned[3], learned[4], tmogs);
}
static int cr_hook(Cpu *c, uint64_t addr);
enum { PL_LAST_CR_REWARD = 0x98 };  // (Player: the challenge number of the last Challenge Rift reward)
// (GitHub #22) the stash's size: the hero's SHARED_STASH_SLOTS attribute (the account's stash; the game's own Expand
// Stash at the stash, main+0x499490, adds 20 a time up to 350 for gold). Raised to the chosen size when a world is set up;
// never lowered (items could sit in the slots past a smaller size), so it stays when the cheat is turned off
static void stash_grow(Cpu *c) {
    uint64_t pl = gcall3(c, F_PLFIRST, 0, 0, 0);
    for (int n = 0; pl && n < 16; n++, pl = gcall3(c, F_PLNEXT, pl, 0, 0)) {
        int32_t id = (int32_t)LD32(pl + 4);
        if (id == -1) continue;
        uint64_t acd = gcall3(c, F_ACDGET, (uint32_t)id, 0, 0);
        if (!acd) continue;
        int32_t had = (int32_t)gcall3(c, F_ATTRGETI, acd, A_SHARED_STASH_SLOTS | 0xfffff000u, 0);
        if (had >= g_stash) continue;
        gcall3(c, F_ATTRSETI, acd, A_SHARED_STASH_SLOTS | 0xfffff000u, (uint32_t)g_stash);
        LOG("[d3mods] stash: %d -> %d slots\n", had, (int32_t)gcall3(c, F_ATTRGETI, acd, A_SHARED_STASH_SLOTS | 0xfffff000u, 0));
    }
}
enum { F_CLOSING = 0x8db530, F_WAIT = 0x8a4740 };  // the scripts' DungeonFinderClosingTriggered / Wait (rift_close)
// an item's flavor text (main+0x505d60: CRefString ItemFlavorText(GBID), the result through x8 - {buffer, chars});
// CRefString::Set(const char *) main+0xa492d0
enum { F_FLAVOR = 0x505d60, F_STR_ASSIGN = 0xa492d0, F_GAME_ERROR = 0xa2ad70 };
bool d3_no_icon(uint32_t gbid);
static int rift_close(Cpu *c, uint64_t addr);
static void rift_close_test(Cpu *c);
static uint64_t g_test_thread;  // (D3_TEST_RIFT_CLOSE: the thread that sets the world up)
static void tour_step(Cpu *c, uint64_t addr);
static uint64_t g_tour_thread;  // (D3_TEST_TOUR: the server thread, set at sInitializeWorld)
extern uint64_t kernel_current_thread_id(void);
// (GitHub #31) the console HUD's buff bar: add / refresh a box (main+0x419ec0), a buff's icon (main+0x3b82a0: the power's
// TAG_POWER_BUFF_n_ICON, else its own icon), the game's icon table lookup (main+0xf27e0: 1 = found; table 2 = buff icons)
enum { F_HUD_BUFF = 0x419ec0, F_BUFF_ICON = 0x3b82a0, F_ICON_FIND = 0xf27e0, ICONS_BUFFS = 2 };
static void buff_box_hidden(uint32_t sno, uint32_t index, uint32_t icon, uint32_t kind) {  // (logged once each)
    static uint64_t seen[64];
    static int nseen;
    uint64_t key = (uint64_t)sno << 32 | index;
    for (int i = 0; i < nseen; i++)
        if (seen[i] == key) return;
    if (nseen == 64) return;
    seen[nseen++] = key;
    LOG("[d3mods] buff bar: power %#x buff %u has no icon art (icon %#x, kind %u): no box\n", sno, index, icon, kind);
}

// A whole function answered here: returns 1 = handled (the game function returns at once with x0 / s0 as set).
int d3_mods_fn(Cpu *c, uint64_t addr) {
    if (t_pass == addr) { t_pass = 0; return 0; }  // (call_orig: the game's own function)
    init();
    if (g_test_thread && kernel_current_thread_id() == g_test_thread) rift_close_test(c);
    if (g_tour_thread && kernel_current_thread_id() == g_tour_thread) tour_step(c, addr);
    switch (addr) {
    case MAIN + F_MOVESPEED:  // d3hack MoveSpeed: float CPlayerGetMoveSpeedForStickInput(ACD *, Player *, SNO, float)
        if (g_move == 1) return 0;
        call_orig(c, addr);
        if (getenv("D3_MODS_LOG")) { static int n; if (n++ < 8) LOG("[d3mods] move speed %.3f -> x%.2f\n", s_get(c, 0), g_move); }
        s_set(c, 0, s_get(c, 0) * g_move);
        return 1;
    case MAIN + F_ATKSPEED: {  // d3hack AttackSpeed: PowerGetFormulaValueAtLevel(group, ACD *, SNO power, formula, size, level)
        if (g_atk == 1 || (uint32_t)c->x[2] != 0x50860) return 0;  // (the power whose formula is the attack speed)
        uint64_t acd = c->x[1];
        call_orig(c, addr);
        float r = s_get(c, 0);
        if (acd) { s_set(c, 0, 3.0f); gcall3(c, F_ATTRSETF, acd, A_APS_TOTAL, 0); }
        s_set(c, 0, r * g_atk);
        return 1;
    }
    case MAIN + F_INSLOT:  // d3hack EquipAny: ACDInventoryItemAllowedInSlot -> no error
        if (!cheat(D3C_EQUIPANY)) return 0;
        call_orig(c, addr);
        c->x[0] = 0;
        return 1;
    case MAIN + F_ANCIENT: {  // LootRollForAncientLegendary(LootSpecifier *, ACDID looter)
        if (!g_loot) return 0;
        uint64_t spec = c->x[0];
        if (g_loot == D3L_NO_ANCIENT) {  // the game's own roll with its "no ancient" flag: it returns at once
            ST32(spec + LS_NO_ANCIENT, 1);
            return 0;
        }
        if (g_loot == D3L_NO_PRIMAL) {  // the game's own roll with its "no primal" flag. (GitHub #31) Its seasonal "first
            // solo greater rift 70 gives a primal" (main+0x88e1c8) ignores that flag: that one is kept ancient
            ST32(spec + LS_NO_PRIMAL, 1);
            call_orig(c, addr);
            if (LD32(spec + LS_ANCIENT_RANK) == 2) ST32(spec + LS_ANCIENT_RANK, 1);
            return 1;
        }
        if (g_loot == D3L_ANCIENT) {  // (GitHub #31) the game's own roll first: primals at its own chance (and the
            // season's greater rift 70 primal); every legendary it could make ancient is at least ancient
            ST32(spec + LS_NO_ANCIENT, 0);
            call_orig(c, addr);
        }
        // (GitHub #31) only items the game itself rolls for (main+0x88df18..0x88df6c): a legendary of item level 70 (or
        // crafted by a level 70) that can be ancient. The rank used to go on every item through here (main+0x88d290
        // sends any specific-item drop: gems, materials, potions...). (d3hack's RECEIVED_SEASONAL_LEGENDARY reset is
        // left out: its key lacked the 0xfffff000 part, so it never did anything but store a stray value)
        uint32_t gbid = LD32(spec + LS_GBID);
        bool lvl70 = (int32_t)LD32(spec + LS_ILVL) >= 70 || (LD32(spec + LS_IS_CRAFTER) && (int32_t)LD32(spec + LS_LEVEL) >= 70);
        bool ok = lvl70 && (uint32_t)gcall3(c, F_IS_LEGENDARY, gbid, 0, 0) != 0 &&
                  ((uint32_t)gcall3(c, F_ALWAYS_ANCIENT, gbid, 0, 0) != 0 || (uint32_t)gcall3(c, F_CAN_ANCIENT, gbid, 0, 0) != 0);
        uint32_t was = LD32(spec + LS_ANCIENT_RANK);
        if (ok) ST32(spec + LS_ANCIENT_RANK, g_loot == D3L_PRIMAL ? 2 : was < 1 ? 1 : was);
        if (getenv("D3_MODS_LOG")) {
            static int n;
            if (n++ < 30) LOG("[d3mods] legendary drops: item %#x %s, rank %u -> %u\n", gbid, ok ? "eligible" : "not eligible",
                              was, LD32(spec + LS_ANCIENT_RANK));
        }
        return 1;
    }
    case MAIN + F_INITWORLD:  // d3hack sInitializeWorld hook: after the world is set up, on the local server
        if (getenv("D3_TEST_RIFT_CLOSE")) g_test_thread = kernel_current_thread_id();  // (the server side: rift_close_test)
        if (getenv("D3_TEST_TOUR")) g_tour_thread = kernel_current_thread_id();  // (the server side: tour_step)
        if (!(g_cheats & (D3C_GOD | D3C_DBGFLAGS | D3C_COSMETICS)) && !g_stash && !g_settings.d3_amiibo) return 0;
        call_orig(c, addr);
        if (gcall3(c, F_SRVLOCAL, 0, 0, 0) & 1 && !(gcall3(c, F_STARTUP, 0, 0, 0) & 1)) {
            if (g_cheats & D3C_DBGFLAGS) flags_are_fun();
            if (g_cheats & D3C_GOD) enable_god(c);
            if (g_stash) stash_grow(c);
            if (g_cheats & D3C_COSMETICS || g_settings.d3_amiibo) {  // (each player's hero once a session: the first
                static uint32_t done[16];                               //  world it is in)
                static int ndone;
                uint64_t pl = gcall3(c, F_PLFIRST, 0, 0, 0);
                for (int k = 0; pl && k < 16; k++, pl = gcall3(c, F_PLNEXT, pl, 0, 0)) {
                    uint32_t id = LD32(pl + 4);
                    if (id == 0xffffffffu || !gcall3(c, F_ACDGET, id, 0, 0)) continue;
                    int seen = 0;
                    for (int i = 0; i < ndone; i++) seen |= done[i] == id;
                    if (seen || ndone >= 16) continue;
                    done[ndone++] = id;
                    if (g_cheats & D3C_COSMETICS) unlock_cosmetics(c, id, pl);
                    if (g_settings.d3_amiibo) amiibo_portal_give(c, id);
                }
            }
            static int n;
            if (n++ < 4)
                LOG("[d3mods] world set up:%s%s (%s game)\n", g_cheats & D3C_GOD ? " god mode" : "",
                    g_cheats & D3C_DBGFLAGS ? " debug flags" : "",
                    gcall3(c, F_IS_SEASONAL, 0, 0, 0) & 1 ? "seasonal" : "non-seasonal");
        }
        return 1;
    case 0x7000056b10ull:  // IsSignedInOnline -> 1 (hero create refuses a seasonal hero offline otherwise)
        if (!g_season && !g_cr) return 0;
        c->x[0] = 1;
        return 1;
    case MAIN + F_PUBFILE: case MAIN + F_CR_DATA: case MAIN + F_CR_FAILED: case MAIN + F_CR_SAVE: case MAIN + F_CR_GRANT:
        return g_cr ? cr_hook(c, addr) : 0;
    case 0x700005ff00ull:  // IsSeasonsInitialized -> 1 (d3hack PatchDynamicSeasonal)
    case 0x70001b0600ull:  // the mailbox's lobby check -> 1 (a hero's items come by mail when its season is swapped)
        if (!g_season) return 0;
        c->x[0] = 1;
        return 1;
    case 0x70001bf5f0ull:  // ValidateHeroForPartyMember -> 0, no error
        if (!g_season) return 0;
        c->x[0] = 0;
        return 1;
    case 0x70005282b0ull:  // PlayerCanPlayHandicap -> 1: every difficulty unlocked
        if (!cheat(D3C_DIFFICULTY)) return 0;
        c->x[0] = 1;
        return 1;
    case 0x70004f9820ull:  // "is this ground item picked up by walking over it" (item ACD) -> 1. The instruction variants
        // at 0x4f99dc / 0x4f99ec only reached the end of it: gear and gems left earlier, at their item type's own "auto
        // pickup" flag (main+0x4f9944), so nothing but gold and materials was picked up (GitHub #15)
        if (!cheat(D3C_AUTOPICKUP)) return 0;
        if (getenv("D3_MODS_LOG")) { static int n; if (n++ < 20) LOG("[d3mods] auto pickup: item %#x\n", LD32(c->x[0] + 0x3c)); }
        c->x[0] = 1;
        return 1;
    case 0x7000181060ull:  // Game Settings' "is this difficulty locked" (difficulty, player) -> 0: the menu let Torment
        if (!cheat(D3C_DIFFICULTY)) return 0;  // VII-XVI stay "locked until your hero is level 70" (GitHub #15)
        c->x[0] = 0;
        return 1;
    case 0x70008875d0ull:  // Kanai's Cube material consumption -> nothing taken
        if (!cheat(D3C_CUBE)) return 0;
        return 1;
    case 0x7000881580ull: {  // the server's CMSG_TRY_TRANSMUTE (message *, player): the items in the cube (ACD ids at +8, count
        // +0x2c) and its materials (currency GBIDs at +0x34, count +0x58). For each material it reads the amount you own
        // (main+0x8819b8) into the list the recipes are matched against (main+0x6a2a20, which also wants nothing left over);
        // free cube puts 1 << 32 there instead (k_sites 0x8819d4), so a recipe works with none of its materials (GitHub #31).
        // The cube window checks first (main+0x235840 sets "missing core ingredients", error 0xa1, when a material's
        // amount owned is below the recipe's): not set with free cube; items (by GBID, main+0x235a20) stay checked
        // Logged whenever free cube is on (GitHub #31: a player's augment said "Conversion failed" with a grey gem slot;
        // each item's stack size, or "gone" when the server has no such item, tells why next time)
        if (!getenv("D3_MODS_LOG") && !cheat(D3C_CUBE)) return 0;
        uint64_t m = c->x[0];
        uint32_t ni = LD32(m + 0x2c), nc = LD32(m + 0x58);
        char buf[512];
        // (the game calls below use the registers: the transmute this runs at the entry of gets its own back - without
        // this, v1.3.14's handler ran with the wrong message and the cube window waited for an answer forever, #31)
        static Cpu saved;
        saved = *c;
        int k = snprintf(buf, sizeof buf, "items %u:", ni);
        for (uint32_t i = 0; i < ni && i < 9 && k < 400; i++) {
            uint32_t id = LD32(m + 8 + 4 * i);
            uint64_t acd = id == 0xffffffffu ? 0 : gcall3(c, F_ACDGET, id, 0, 0);
            uint32_t q = acd ? (uint32_t)gcall3(c, F_STACKQTY, acd, 0, 0) : 0;  // (0 for items that don't stack: 1, as the game counts)
            if (acd) k += snprintf(buf + k, sizeof buf - k, " %#x (x%u)", id, q ? q : 1);
            else k += snprintf(buf + k, sizeof buf - k, " %#x (gone)", id);
        }
        k += snprintf(buf + k, sizeof buf - k, "; materials %u:", nc);
        for (uint32_t i = 0; i < nc && i < 9 && k < 480; i++) k += snprintf(buf + k, sizeof buf - k, " %#x", LD32(m + 0x34 + 4 * i));
        *c = saved;
        LOG("[d3mods] cube transmute: %s%s\n", buf, cheat(D3C_CUBE) ? " (free cube)" : "");
        return 0;
    }
    case 0x700005de10ull: {  // a job for the game's file-writer thread: count its save jobs (run main+0x5b6f0), which the
        // save before quitting waits for (d3_save_before_quit). D3_LOG_SAVE_STACK=1: also who queued it (guest frames)
        uint64_t job = c->x[0], vt = job ? LD64(job) : 0;
        if (!vt || LD64(vt + 0x10) != 0x700005b6f0ull) return 0;
        g_save_jobs++;
        if (getenv("D3_LOG_SAVE_STACK")) {
            extern uint64_t kernel_current_thread_id(void);
            LOG("[save] save job queued by thread %llu, lr %llx\n", (unsigned long long)kernel_current_thread_id(),
                (unsigned long long)c->x[30]);
            uint64_t fp = c->x[29];
            for (int i = 0; i < 16 && fp >= 0x7300000000ull && !(fp & 15); i++) {
                LOG("[save]   frame %d: lr %llx\n", i, (unsigned long long)LD64(fp + 8));
                uint64_t up = LD64(fp);
                if (up <= fp) break;
                fp = up;
            }
        }
        return 0;
    }
    case 0x70006a2a20ull:  // the transmute's recipe match (D3_MODS_LOG: its answer, only the call from main+0x881b34)
        if (!getenv("D3_MODS_LOG") || c->x[30] != 0x7000881b38ull) return 0;
        call_orig(c, addr);
        LOG("[d3mods] cube transmute: recipe match %s\n", (uint32_t)c->x[0] ? "found" : "NONE");
        return 1;
    case 0x70006a4b20ull: {  // Crafting_GetTransmogSlot(GBID): the transmog group of an item, -1 none. The Mystic offers
        // a look for an item only from its own group (main+0x6a4f34 and the UI): 3 the main hand (one- and two-handed
        // weapons), 4 the off hand (shields, orbs, quivers...), 0x12 off-hand weapons. Transmog Any Hand Look (GitHub
        // #40): all three are one group. (Transmog Ethereal Items is the variant at main+0x6a4b38: label 0x2f.)
        bool hands = cheat(D3C_TMOG_HANDS) && !t_tmog_raw, logit = getenv("D3_MODS_LOG") != NULL;
        if (!hands && !logit) return 0;
        uint32_t gbid = (uint32_t)c->x[0];
        uint64_t lr = c->x[30];
        call_orig(c, addr);
        int32_t slot = (int32_t)c->x[0], to = slot;
        if (hands && (slot == 3 || slot == 4 || slot == 0x12)) to = 3;
        c->x[0] = (uint32_t)to;
        if (logit) {  // (the Mystic's look list, main+0x2493e0, asks for every item in the game)
            static int n, ui;
            bool in_list = lr >= 0x70002493e0ull && lr < 0x7000249700ull;
            if (in_list ? ui++ < 20 : n++ < 20)
                LOG("[d3mods] transmog group of item %#x: %d%s%s\n", gbid, slot, to != slot ? " -> 3 (any hand look)" : "",
                    in_list ? " (Mystic's look list)" : "");
        }
        return 1;
    }
    case 0x70006a5580ull: {  // "can this item take this look" (item ACD *, look GBID, player, must be unlocked, ?): after
        // equal groups it has its own rules per group - main hand: one- / two-handed and weapon labels (0x34, 0x5c,
        // 0x1a, 0x86) must match; off hand: the same grip (0x10081). Transmog Any Hand Look (GitHub #40): any look of a
        // hand item fits any hand item (still learned, and the item identified).
        if (!cheat(D3C_TMOG_HANDS)) return 0;
        uint64_t item = c->x[0], player = c->x[2];
        uint32_t look = (uint32_t)c->x[1], unlocked_only = (uint32_t)c->x[3];
        call_orig(c, addr);
        if ((uint32_t)c->x[0] || look == 0xffffffffu || !item) return 1;
        t_tmog_raw = true;
        int32_t si = (int32_t)gcall3(c, F_TMOG_SLOT, LD32(item + 0x3c), 0, 0), sl = (int32_t)gcall3(c, F_TMOG_SLOT, look, 0, 0);
        t_tmog_raw = false;
        bool hi = si == 3 || si == 4 || si == 0x12, hl = sl == 3 || sl == 4 || sl == 0x12;
        uint32_t ok = 0;
        if (hi && hl && !((uint32_t)gcall3(c, F_UNIDENTIFIED, item, 0, 0) & 1))
            ok = !unlocked_only || ((uint32_t)gcall3(c, F_TMOG_LEARNED, look, player, 0) & 1);
        c->x[0] = ok;
        return 1;
    }
    case 0x7000882340ull: {  // the transmute's recipe run: its answer and error code (with free cube or D3_MODS_LOG).
        // (x2 = the recipe kind: 13 Augment Ancient, which sorts its items through main+0x4f5a50 Ancient_Rank > 0 -
        // see k_sites 0x882d0c)
        if (!getenv("D3_MODS_LOG") && !cheat(D3C_CUBE)) return 0;
        uint64_t errp = c->x[1];
        uint32_t kind = (uint32_t)c->x[2], w4 = (uint32_t)c->x[4];
        call_orig(c, addr);
        LOG("[d3mods] cube transmute: recipe run (kind %u, %u) %s (error %#x)\n", kind, w4, (uint32_t)c->x[0] ? "ok" : "FAILED", LD32(errp));
        return 1;
    }
    case 0x70004b8530ull: {  // Dark Alchemy (the Altar of Rites): "can this node be unlocked" (ACD *, node 0..29, item to
        // sacrifice or NULL) -> -1 yes, 0x58 a cost not met, 0x34 an item needed. The altar's window sends the unlock
        // (message 0x24f, main+0x17a460) only on -1, so every node answers yes; which nodes are open next
        // (main+0x4b8230) and "already unlocked" (main+0x4b81e0) stay the game's (GitHub #22)
        if (!cheat(D3C_ALTAR)) return 0;
        uint64_t acd = c->x[0];
        uint32_t node = (uint32_t)c->x[1];
        call_orig(c, addr);
        if (acd && node < 30 && (uint32_t)c->x[0] != 0xffffffffu) {
            if (getenv("D3_MODS_LOG")) { static int n; if (n++ < 20) LOG("[d3mods] altar node %u: %#x -> ok\n", node, (uint32_t)c->x[0]); }
            c->x[0] = 0xffffffffu;
        }
        return 1;
    }
    case 0x700096b4c0ull:  // the server's Dark Alchemy node cost (ACD *, node, item): materials (ModifyCurrencyAmount,
        // reason 7), items and the sacrificed item taken -> nothing taken, 1 (main+0x96be00 then sets the node's bit of
        // the unlocked-nodes attribute 0x5c9)
        if (!cheat(D3C_ALTAR)) return 0;
        if (getenv("D3_MODS_LOG")) LOG("[d3mods] altar node %u unlocked, nothing taken\n", (uint32_t)c->x[1]);
        c->x[0] = 1;
        return 1;
    case MAIN + F_CLOSING: case MAIN + F_WAIT:
        return rift_close(c, addr);
    case MAIN + F_XP_ADD: {  // (GitHub #22) ExperienceAdd(ACD *, uint64 amount, ?, BOOL first): what a hero earns, before the
        // level-ups it pays for. The game calls it with first = 1 for the experience itself (kills, quests, bounties; each
        // party member's share once) and again with 0 for the rested bonus it works out from that amount: only the first
        // is multiplied
        if (g_xp == 1 || (uint32_t)c->x[3] != 1) return 0;
        uint64_t v = c->x[1], m = v > UINT64_MAX / 2 / (uint64_t)g_xp ? UINT64_MAX / 2 : v * (uint64_t)g_xp;
        if (getenv("D3_MODS_LOG")) { static int n; if (n++ < 20) LOG("[d3mods] experience %llu -> x%d\n", (unsigned long long)v, g_xp); }
        c->x[1] = m;
        return 0;
    }
    case MAIN + F_CURRENCY: {  // (GitHub #22) ActorCommonData::ModifyCurrencyAmount(ACD *, int64 amount, CurrencyType,
        // GoldModifiedReason, BOOL no sound): gold (type 0) picked up - reason 12 (main+0x48f54c: what a hidden test fight
        // logged for every pile on the ground) or 0 (main+0x4932cc, a gold item's own pickup). Not what vendors pay, quest
        // rewards, or anything taken away.
        // Materials Multiplier (GitHub #26): crafting materials are currencies too - a Torment XVI fight logged type 6, one
        // at a time with reason 12 like gold piles (Death's Breath) - so every gain of type 3 and up is multiplied, whatever
        // its reason (pickups, salvage, caches); not gold (0), blood shards (1) or platinum (2), and nothing taken away
        if (g_gold == 1 && g_mats == 1) return 0;
        int64_t v = (int64_t)c->x[1];
        uint32_t type = (uint32_t)c->x[2], why = (uint32_t)c->x[3];
        bool log = getenv("D3_MODS_LOG") != NULL;
        if (log) { static int n; if (n++ < 40) LOG("[d3mods] currency %lld type %u reason %u\n", (long long)v, type, why); }
        int mult;
        if (v <= 0) return 0;
        if (type == 0) {
            if (g_gold == 1 || (why != 0 && why != 12)) return 0;
            mult = g_gold;
        } else if (type >= 3) {
            if (g_mats == 1) return 0;
            mult = g_mats;
        } else return 0;
        c->x[1] = (uint64_t)(v > INT64_MAX / 4 / mult ? INT64_MAX / 4 : v * mult);
        if (!log) return 0;
        uint64_t acd = c->x[0], m = c->x[1];  // (test log: what the hero has after the game's own function added it -
        call_orig(c, addr);                   // main+0x502430(ACD *, currency type))
        uint64_t ret = c->x[0];
        LOG("[d3mods] %s %lld -> %lld (type %u, reason %u), the hero has %lld\n", type ? "material" : "gold picked up",
            (long long)v, (long long)m, type, why, (long long)gcall3(c, 0x502430, acd, type, 0));
        c->x[0] = ret;
        return 1;
    }
    case MAIN + F_CR_HANDLE:  // (GitHub #22, d3hack ChallengeRiftHandleChallengeRewardsHook) the end of a Challenge Rift
        // (Player *, time, screen info): the player's last rewarded challenge (Player +0x98) decides "already earned this
        // week"; with Unlimited Challenge Rift Rewards it is cleared first, and the profile's own once-per-challenge check
        // in ChallengeRiftRewardEarned_SaveToProfile is skipped (k_sites 0x4ee18 / 0x4ef28, d3hack's save-gate bypass)
        if (!cheat(D3C_CRFARM) || !c->x[0]) return 0;
        LOG("[d3mods] challenge rift done (%u ms): the last rewarded challenge %u cleared (Unlimited Challenge Rift Rewards)\n",
            (uint32_t)c->x[1], LD32(c->x[0] + PL_LAST_CR_REWARD));
        ST32(c->x[0] + PL_LAST_CR_REWARD, 0);
        return 0;
    case MAIN + F_DURABILITY: {  // the game's one durability change, void (ACD *owner, ACD *item, int delta): -1 for each
        // equipped item every few seconds of fighting (main+0x504410), -(a part of the maximum) on death (main+0x841ac0),
        // + the maximum on repair (main+0x8804e0). Items Don't Wear Out skips the losses; repairs still work (GitHub #22)
        int32_t delta = (int32_t)c->x[2];
        bool skip = delta < 0 && cheat(D3C_NOWEAR);
        if (!getenv("D3_MODS_LOG")) return skip ? 1 : 0;
        uint64_t a0 = c->x[0], a1 = c->x[1], a2 = c->x[2], item = a1;  // (test log: the item's DURABILITY_CUR before
        uint32_t key = A_DURABILITY_CUR | 0xfffff000u;                  // and after; the raw value)
        int32_t was = item ? (int32_t)gcall3(c, F_ATTRGETI, item, key, 0) : 0;
        if (!skip) { c->x[0] = a0, c->x[1] = a1, c->x[2] = a2; call_orig(c, addr); }
        int32_t now = item ? (int32_t)gcall3(c, F_ATTRGETI, item, key, 0) : 0;
        static int n;
        if (n++ < 60)
            LOG("[d3mods] durability %+d for item ACD %#x: %d -> %d%s\n", delta, item ? LD32(item) : 0u, was, now,
                skip ? " (Items Don't Wear Out)" : "");
        return 1;
    }
    case MAIN + F_GAME_ERROR: {  // void ErrorReport(ErrorCode, const char *msg): what stopped the game, for its log
        // (GitHub: a rare crash entering a rift was the game's own "Out of Memory Error", code 0x82, with nothing
        // in the log about where: the message, the caller chain and how much memory the game had mapped)
        uint32_t code = (uint32_t)c->x[0];
        const char *msg = c->x[1] > 0x10000 ? (const char *)(uintptr_t)c->x[1] : NULL;
        extern uint64_t kernel_phys_mapped(int *pieces);
        int pieces;
        uint64_t mapped = kernel_phys_mapped(&pieces);
        LOG("[d3] the game reports error %#x: %.300s (mapped %llu MB in %d pieces)\n", code, msg ? msg : "(no text)",
            (unsigned long long)(mapped >> 20), pieces);
        LOG("[d3]   called from %llx", (unsigned long long)c->x[30]);
        uint64_t fp = c->x[29];
        for (int i = 0; i < 12 && fp > 0x10000 && !(fp & 7); i++) {
            uint64_t lr = LD64(fp + 8), next = LD64(fp);
            if (lr < MAIN || lr > MAIN + 0x2000000) break;
            LOG(" < main+%llx", (unsigned long long)(lr - MAIN));
            if (next <= fp) break;
            fp = next;
        }
        LOG("\n");
        if (code == 0x82 && (c->x[30] - MAIN) == 0xa36f54) {  // (from the allocator main+0xa36e20: x21 is the heap it
            // asked - GitHub #28; the default heap's words: +0x10 size, +0x18 used, +0x20 blocks)
            uint64_t heap = c->x[21], mgr = M64(0x1a50690), dflt = mgr ? LD64(mgr + 0x58) : 0;
            if (heap >= 0x7100000000ull && heap < 0x7300000000ull && !(heap & 7))
                LOG("[d3]   heap %llx%s (vt %llx): size %llu MB, used %llu MB, %llu blocks; words %llx %llx %llx %llx %llx %llx\n",
                    (unsigned long long)heap, heap == dflt ? " (the default heap)" : "", (unsigned long long)LD64(heap),
                    (unsigned long long)(LD64(heap + 0x10) >> 20), (unsigned long long)(LD64(heap + 0x18) >> 20),
                    (unsigned long long)LD64(heap + 0x20), (unsigned long long)LD64(heap + 0x28),
                    (unsigned long long)LD64(heap + 0x30), (unsigned long long)LD64(heap + 0x38),
                    (unsigned long long)LD64(heap + 0x40), (unsigned long long)LD64(heap + 0x48),
                    (unsigned long long)LD64(heap + 0x50));
            if (dflt && heap != dflt)
                LOG("[d3]   default heap %llx: size %llu MB, used %llu MB, %llu blocks\n", (unsigned long long)dflt,
                    (unsigned long long)(LD64(dflt + 0x10) >> 20), (unsigned long long)(LD64(dflt + 0x18) >> 20),
                    (unsigned long long)LD64(dflt + 0x20));
        }
        if (code == 0x82) {  // (GitHub #29) the page arena the asset caches use (main+0xa39a00 class; +0x18 budget, +0x20
            // asked, +0x28 mapped, +8 large blocks) and the address space its blocks need
            extern uint64_t kernel_alias_free(uint64_t *largest);
            uint64_t ar = M64(0x1a50660), big = 0, fr = kernel_alias_free(&big);
            if (ar)
                LOG("[d3]   page arena %llx: budget %llu MB, asked %llu MB, mapped %llu MB in %u blocks\n",
                    (unsigned long long)ar, (unsigned long long)(LD64(ar + 0x18) >> 20),
                    (unsigned long long)(LD64(ar + 0x20) >> 20), (unsigned long long)(LD64(ar + 0x28) >> 20),
                    (unsigned)LD32(ar + 8));
            LOG("[d3]   alias region free %llu MB, largest gap %llu KB\n", (unsigned long long)(fr >> 20),
                (unsigned long long)(big >> 10));
        }
        return 0;
    }
    case MAIN + F_HUD_BUFF: {  // (GitHub #31) void (Player *, buff record {power SNO, buff index}, kind 1..3, stack count):
        // the HUD's buff bar above the health globe (14 boxes) adds or refreshes a buff's box; main+0x41a3c0 calls it for
        // each of the hero's buffs every frame. The box's art is the buff's icon looked up as the box builder does
        // (main+0x4166c8); most offline event buffs of the Mods tab have none on the Switch and showed an empty green frame
        // each, crowding out the real ones. Those get no box (nothing else changes: the buff works, Character Details lists
        // it, no other box is pushed out); the caller skips a buff without a box (main+0x41a570)
        if (!g_buffs || !c->x[1] || getenv("D3_SHOW_EMPTY_BUFFS")) return 0;
        uint64_t a0 = c->x[0], a1 = c->x[1], a2 = c->x[2], a3 = c->x[3];  // (this runs before the function's own code)
        uint32_t icon = (uint32_t)gcall3(c, F_BUFF_ICON, a1, 0, 0);
        static uint64_t tex;  // (the lookup's texture out; guest memory = host memory)
        bool art = icon && ((uint32_t)gcall3(c, F_ICON_FIND, ICONS_BUFFS, icon, (uint64_t)(uintptr_t)&tex) & 1);
        c->x[0] = a0, c->x[1] = a1, c->x[2] = a2, c->x[3] = a3;
        if (art) return 0;
        buff_box_hidden(LD32(a1), LD32(a1 + 4), icon, (uint32_t)a2);
        return 1;
    }
    case MAIN + F_FLAVOR: {  // CRefString ItemFlavorText(GBID) (x8: the result): a cosmetic shown with an emblem says why
        uint32_t gbid = (uint32_t)c->x[0];
        uint64_t out = c->x[8];
        if (!d3_no_icon(gbid) || getenv("D3_PLACEHOLDER_ICON")) return 0;
        call_orig(c, addr);
        static char text[1024];
        const char *was = LD64(out) ? (const char *)(uintptr_t)LD64(out + 8) : "";
        snprintf(text, sizeof text, "%s%sThis item is only included in the PC version - ICON N/A", was ? was : "",
                 was && *was ? "\n\n" : "");
        gcall3(c, F_STR_ASSIGN, out, (uint64_t)(uintptr_t)text, 0);
        return 1;
    }
    }
    return 0;
}

// ---- No Rift Close Timer (GitHub #15: "the 30-second timer after the portal closes ... really annoying")
// Turning a rift in at Orek runs the loot-run quest's Lua script (in the game's data; seen in memory with D3_FIND_TEXT):
// GameFlagSet("LootRunClosing"); t = 30, or 0 when the rift is orphaned, a greater rift (tiered level >= 0) or has
// exactly one participant; DungeonFinderClosingTriggered(t) - the "Nephalem portal closes in" countdown on screen
// (message 0x219, main+0x93ecc0); Wait(t + 1); only then LootRunOpen / LootRunPortalReady are cleared and
// DungeonFinderReset: the obelisk works again. Both are the game's script bindings (lua_CFunction, the script thread's
// lua_State in x0); the number is the call's Lua argument (Lua 5.1: L->top +0x10, L->base +0x18, TValue {double; int tt
// at +8}, number = 3). With the cheat the script runs as with t = 0: no countdown, a 1 s wait.
enum { LUA_TOP = 0x10, LUA_BASE = 0x18, LUA_TNUMBER = 3 };
static __thread uint64_t t_close_L;  // (the script that just started a close: its next Wait is the close's)
static __thread double t_close_s;
static int lua_num(uint64_t tv, double *v) {
    if (!tv || LD32(tv + 8) != LUA_TNUMBER) return 0;
    uint64_t u = LD64(tv);
    memcpy(v, &u, 8);
    return 1;
}
static void lua_set_num(uint64_t tv, double v) { uint64_t u; memcpy(&u, &v, 8); ST64(tv, u); }
// D3_TEST_LUA_ERROR=<frame> (dispatch.c sj_error_test: the function under a Lua catch swapped for Wait): this Wait
// raises a Lua error instead (luaD_throw(L, LUA_ERRRUN), main+0xb20d40, as luaL_error in a binding ends) - the game's
// own catch (luaD_rawrunprotected; dispatch.c d3_sj_save / sj_return) must take it and the game go on (GitHub #25: one
// script error at the end of the Jar of Souls event ended the game with no report). Only with a catch open
// (L->errorJmp +0xa8; without one the game's panic exits).
enum { F_LUA_THROW = 0xb20d40, LUA_ERRORJMP = 0xa8 };
extern __thread int d3_lua_error_test;
static void lua_error_test(Cpu *c) {
    if (!d3_lua_error_test) return;
    d3_lua_error_test = 0;
    if (!c->x[0] || !LD64(c->x[0] + LUA_ERRORJMP)) { LOG("[d3mods] test: no Lua catch open at this Wait\n"); return; }
    LOG("[d3mods] test: a Lua error raised (lua_State %llx)\n", (unsigned long long)c->x[0]);
    c->x[1] = 2;  // (LUA_ERRRUN; the error value is the top of the stack: Wait's argument)
    guest_call(c, MAIN + F_LUA_THROW);  // (does not come back: the catch returns from luaD_rawrunprotected)
    LOG("[d3mods] test: luaD_throw came back?\n");
}
static int rift_close(Cpu *c, uint64_t addr) {
    if (addr == MAIN + F_WAIT) lua_error_test(c);
    if (addr == MAIN + F_CLOSING && c->x[0]) {  // (one line a rift: the countdown the script chose)
        uint64_t b = LD64(c->x[0] + LUA_BASE);
        double t;
        if (b && lua_num(b, &t)) LOG("[d3mods] rift closing: the game's countdown is %.0f s\n", t);
    }
    if (!cheat(D3C_RIFTCLOSE)) return 0;
    uint64_t L = c->x[0];
    if (!L) return 0;
    uint64_t base = LD64(L + LUA_BASE), top = LD64(L + LUA_TOP);
    double v;
    if (addr == MAIN + F_CLOSING) {  // DungeonFinderClosingTriggered(seconds): its first argument
        if (top <= base || !lua_num(base, &v) || !(v > 0)) return 0;
        lua_set_num(base, 0);
        t_close_L = L, t_close_s = v;
        LOG("[d3mods] rift close: %.0f s countdown -> 0 (No Rift Close Timer)\n", v);
    } else {  // Wait(seconds): the game's Wait reads the last argument. The script's next one, Wait(countdown + 1), gets the
        // 1 left (as when the script itself sets the countdown to 0)
        if (L != t_close_L || top <= base || !lua_num(top - 16, &v)) return 0;
        t_close_L = 0;
        if (!(v >= t_close_s)) return 0;
        lua_set_num(top - 16, v - t_close_s);
        LOG("[d3mods] rift close: the script's %.0f s wait -> %.0f\n", v, v - t_close_s);
    }
    return 0;  // (the game's own binding runs, with the new number)
}
// A text the game's string tables don't have (main+0x6f1518, tools/d3_gen_patch.py #23): the game prints
// "!!Missing!! - <id>:<key>". The offline Anniversary event's buffs have no names in this version (GitHub #15:
// "!!Missing!! - 77545:Anniversary_Buff_EXPMF_11" under Temporary Effects): a name made from the key instead -
// underscores to spaces, a trailing number dropped. Args as the snprintf call: x0 buffer, x1 size, x4 id, x5 key.
int d3_missing_text(Cpu *c) {
    char *buf = (char *)(uintptr_t)c->x[0];
    size_t size = (size_t)c->x[1];
    const char *key = (const char *)(uintptr_t)c->x[5];
    if (!buf || size < 2 || !key || c->x[5] < 0x10000 || getenv("D3_MISSING_TEXT")) return 0;
    static const struct { const char *prefix, *name; } k_names[] = {
        {"Anniversary_Buff_EXPMF", "Anniversary: Experience and Magic Find"},
        {"Anniversary_Buff", "Anniversary Buff"},
    };
    for (unsigned i = 0; i < sizeof k_names / sizeof *k_names; i++)
        if (!strncmp(key, k_names[i].prefix, strlen(k_names[i].prefix))) {
            c->x[0] = (uint64_t)snprintf(buf, size, "%s", k_names[i].name);
            return 1;
        }
    size_t n = 0;
    for (const char *p = key; *p && n + 1 < size; p++) buf[n++] = *p == '_' ? ' ' : *p;
    while (n && buf[n - 1] >= '0' && buf[n - 1] <= '9') n--;  // (a trailing level number: "..._11")
    while (n && buf[n - 1] == ' ') n--;
    if (!n) return 0;
    buf[n] = 0;
    c->x[0] = n;
    return 1;
}

// An item whose icon isn't in the game's files (main+0xbf3c4, d3_gen_patch.py #24): the game shows "ItemPlaceholderIcon",
// a pink "i need an icon" box. Cosmetics the Switch version never sold (PC promotions, BlizzCon pets...; Unlock All
// Cosmetics learns them too) get their category's own emblem instead, the one the Bag's Cosmetics list shows
// (UI:icon_cosmetic_*, as main+0x164460 loads them). x19: the frame to fill; the item's GBID is at sp+0xc.
enum { F_ICON_BY_NAME = 0xf28a0 };
static _Atomic uint32_t g_no_icon[512];  // (the GBIDs that got an emblem: d3_no_icon)
static void d3_no_icon_note(uint32_t gbid) {
    for (int i = 0; i < 512; i++) {
        uint32_t v = g_no_icon[i];
        if (v == gbid) return;
        uint32_t zero = 0;
        if (!v && atomic_compare_exchange_strong(&g_no_icon[i], &zero, gbid)) return;
    }
}
bool d3_no_icon(uint32_t gbid) {
    for (int i = 0; i < 512 && g_no_icon[i]; i++)
        if (g_no_icon[i] == gbid) return true;
    return false;
}
int d3_icon_placeholder(Cpu *c) {
    if (getenv("D3_PLACEHOLDER_ICON")) return 0;  // (the game's own pink box)
    static const char *const k_emblem[5] = {NULL, "UI:icon_cosmetic_wings", "UI:icon_cosmetic_pennant",
                                            "UI:icon_cosmetic_pet", "UI:icon_cosmetic_portrait"};
    uint32_t gbid = LD32(c->sp + 0xc);
    uint64_t frame = c->x[19];
    uint32_t type = (uint32_t)gcall3(c, F_COSTYPE, gbid, 0, 0);
    if (type == 0 || type > 4 || !frame) return 0;
    gcall3(c, F_ICON_BY_NAME, (uint64_t)(uintptr_t)k_emblem[type], frame, 0);
    d3_no_icon_note(gbid);
    return 1;
}

// the hero-create season confirmation callback (main+0x351ccc b.ne -> mov w1,#1): 1 = take it as "seasonal: yes"
int d3_mods_season_confirm(Cpu *c) {
    init();
    if (!g_season) return 0;
    c->x[1] = 1;
    return 1;
}
// SetGameParamsForHero (main+0x1bd140): the season of a hero without data - ours when a season is on
uint32_t d3_mods_season_created(uint32_t v) { init(); return g_season ? (uint32_t)g_season : v; }

// ---- Challenge Rift offline (d3hack [challenge_rifts], as Diablo III Mobile does it for 2.7.7)
// The game asks StorageGetPublisherFile (main+0x66b10) for "challengerift_config.dat", then "challengerift_<n % 10>.dat",
// and parses them itself. Here both are answered at once through the storage layer's own "file arrived" entry
// (main+0x70850) from d3hack's dumps (examples/config/d3hack-nx/rift_data, not shipped with this program: the player puts
// them in the challenge_rifts folder). The config's challenge number is the week number (a new one every Thursday 00:00
// UTC), start 0, end 0x7fffffff, so the game's own rules give one reward cache a week; the rift is file week % count.
// The reward's season tag is set as d3hack does (the game sets it only with the lobby connected).
typedef struct { const uint8_t *p; uint64_t size, cap; uint8_t sso[16]; } BlzStr;  // blz::string
enum { CD_BITS = 0x10, CD_START = 0x18, CD_NUMBER = 0x28, CD_END = 0x30, RW_BITS = 0x10, RW_CHALLENGE = 0x30, RW_SEASON = 0x38,
       PL_REWARDS_END = 0xdd88, PL_REWARDS_HEAD = 0xdd90, NODE_NEXT = 0x8, NODE_SEASON = 0x48, V_CR_ENABLED = 0x1a1c4a8,
       GOT_CR_ENABLED = 0x1158fd8, MAX_RIFTS = 100 };
static struct { uint8_t *p; uint32_t n; } g_rift_cfg, g_rifts[MAX_RIFTS];
static int g_nrifts;
static uint8_t g_cr_cfg[64];
static BlzStr g_cr_cfg_str, g_cr_dat_str;  // (what the game's parsers read: never freed)
static int32_t g_cr_result;
static uint64_t g_cr_answer[2];
static uint64_t g_cr_week;

const char *d3_rift_dir(void) {
    static char dir[1200];
    const char *e = getenv("D3_RIFT_DIR");
    if (e && *e) snprintf(dir, sizeof dir, "%s", e);
    else snprintf(dir, sizeof dir, "%s/challenge_rifts", rt_data_root());
    return dir;
}
static uint64_t pb_varint(const uint8_t *b, size_t n, size_t *i, int *ok) {  // d3hack debug.hpp ReadVarint
    uint64_t v = 0;
    for (unsigned sh = 0; *i < n && sh < 64; sh += 7) {
        uint8_t ch = b[(*i)++];
        v |= (uint64_t)(ch & 0x7f) << sh;
        if (!(ch & 0x80)) return v;
    }
    *ok = 0;
    return 0;
}
// a protobuf message's top-level fields (d3hack ParseWeeklyChallengeTopLevel, generalised): val[f] = a varint / fixed32
// value or a length; returns bit f for each field f < nf seen, bit 31 when well formed
static uint32_t pb_top(const uint8_t *b, size_t n, uint64_t *val, unsigned nf) {
    uint32_t seen = 0;
    size_t i = 0;
    int ok = 1;
    while (i < n) {
        uint64_t tag = pb_varint(b, n, &i, &ok), v = 0;
        if (!ok) return 0;
        unsigned f = (unsigned)(tag >> 3), w = (unsigned)(tag & 7);
        if (w == 0) { v = pb_varint(b, n, &i, &ok); if (!ok) return 0; }
        else if (w == 1) { if (n - i < 8) return 0; i += 8; }
        else if (w == 5) { if (n - i < 4) return 0; uint32_t x; memcpy(&x, b + i, 4); v = x; i += 4; }
        else if (w == 2) { v = pb_varint(b, n, &i, &ok); if (!ok || v > n - i) return 0; i += (size_t)v; }
        else return 0;
        if (f < nf && f < 31) { seen |= 1u << f; if (val) val[f] = v; }
    }
    return seen | 1u << 31;
}
static size_t pb_put(uint8_t *o, uint32_t field, uint64_t v) {  // a varint field
    size_t n = 0;
    o[n++] = (uint8_t)(field << 3);
    do { uint8_t ch = v & 0x7f; v >>= 7; o[n++] = (uint8_t)(ch | (v ? 0x80 : 0)); } while (v);
    return n;
}
static uint8_t *read_all(const char *path, uint32_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *p = NULL;
    if (!fseek(f, 0, SEEK_END)) {
        long sz = ftell(f);
        if (sz > 0 && sz < (1 << 20) && !fseek(f, 0, SEEK_SET) && (p = malloc((size_t)sz)) && fread(p, 1, (size_t)sz, f) != (size_t)sz)
            free(p), p = NULL;
        if (p) *n = (uint32_t)sz;
    }
    fclose(f);
    return p;
}
static void cr_load(void) {
    char path[1300];
    const char *dir = d3_rift_dir();
    snprintf(path, sizeof path, "%s/challengerift_config.dat", dir);
    uint64_t f[7] = {0};
    if (!(g_rift_cfg.p = read_all(path, &g_rift_cfg.n)) || (pb_top(g_rift_cfg.p, g_rift_cfg.n, f, 7) & 0x22) != 0x22) {
        LOG("[d3mods] Challenge Rift offline: no usable %s - off (the files come from d3hack's rift_data folder)\n", path);
        return;
    }
    for (g_nrifts = 0; g_nrifts < MAX_RIFTS; g_nrifts++) {
        snprintf(path, sizeof path, "%s/challengerift_%02d.dat", dir, g_nrifts);
        uint32_t n = 0;
        uint8_t *p = read_all(path, &n);
        if (!p) break;
        if ((pb_top(p, n, NULL, 5) & 0xe) != 0xe) {
            LOG("[d3mods] Challenge Rift offline: %s is not a rift file - the ones before it are used\n", path);
            free(p);
            break;
        }
        g_rifts[g_nrifts].p = p, g_rifts[g_nrifts].n = n;
    }
    if (!g_nrifts) { LOG("[d3mods] Challenge Rift offline: no challengerift_00.dat in %s - off\n", dir); return; }
    g_cr = 1;
}
static unsigned cr_pick(void) { return (unsigned)(g_cr_week % (uint64_t)g_nrifts); }
static int cr_hook(Cpu *c, uint64_t addr) {
    switch (addr) {
    case MAIN + F_PUBFILE: {  // StorageGetPublisherFile(int user, const char *name, callback **)
        const char *name = (const char *)(uintptr_t)c->x[1];
        uint64_t cb = c->x[2];
        int cfg = name && strstr(name, "challengerift_config.dat"), dat = !cfg && name && strstr(name, "challengerift_");
        if ((!cfg && !dat) || !cb || !LD64(cb)) return 0;  // (other files: the game's own way)
        if (cfg || !g_cr_week) g_cr_week = (uint64_t)time(NULL) / 604800u;
        BlzStr *s;
        if (cfg) {
            uint64_t f[7] = {0};
            uint32_t seen = pb_top(g_rift_cfg.p, g_rift_cfg.n, f, 7);
            size_t n = pb_put(g_cr_cfg, 1, g_cr_week);  // challenge_number
            n += pb_put(g_cr_cfg + n, 2, 0);            // challenge_start_unix_time
            n += pb_put(g_cr_cfg + n, 3, 0);            // challenge_last_broadcast_unix_time
            n += pb_put(g_cr_cfg + n, 4, 0x7fffffff);   // challenge_end_unix_time_console
            n += pb_put(g_cr_cfg + n, 5, f[5]);         // challenge_hash
            if (seen >> 6 & 1) { g_cr_cfg[n++] = 6 << 3 | 5; uint32_t x = (uint32_t)f[6]; memcpy(g_cr_cfg + n, &x, 4); n += 4; }  // orb multiplier
            g_cr_cfg_str.p = g_cr_cfg, g_cr_cfg_str.size = g_cr_cfg_str.cap = n, s = &g_cr_cfg_str;
            LOG("[d3mods] challenge rift: config answered: challenge %llu (this week), rift file %02u of %d\n",
                (unsigned long long)g_cr_week, cr_pick(), g_nrifts);
        } else {
            unsigned k = cr_pick();
            g_cr_dat_str.p = g_rifts[k].p, g_cr_dat_str.size = g_cr_dat_str.cap = g_rifts[k].n, s = &g_cr_dat_str;
            LOG("[d3mods] challenge rift: \"%s\" answered with challengerift_%02u.dat (%u bytes)\n", name, k, g_rifts[k].n);
        }
        g_cr_answer[0] = (uint64_t)(uintptr_t)s, g_cr_answer[1] = 0, g_cr_result = 0;  // (STORAGE_SUCCESS; a static string)
        gcall3(c, F_PUBFILE_DONE, cb, (uint64_t)(uintptr_t)&g_cr_result, (uint64_t)(uintptr_t)g_cr_answer);
        return 1;
    }
    case MAIN + F_CR_DATA: {  // sOnGetChallengeRiftData(bind, StorageResult *, ChallengeData *, WeeklyChallengeData *): log
        uint64_t res = c->x[1], conf = c->x[2], data = c->x[3];
        int32_t r = res ? (int32_t)LD32(res) : -1;
        if (r || !conf || !data) LOG("[d3mods] challenge rift: the data callback got result %d\n", r);
        else LOG("[d3mods] challenge rift: data ok: challenge %u, config bits %#x, rift bits %#x\n", LD32(conf + CD_NUMBER),
                 LD32(conf + CD_BITS), LD32(data + CD_BITS));
        return 0;
    }
    case MAIN + F_CR_FAILED: {  // the Challenge Rift screen's error text: log
        const char *e = (const char *)(uintptr_t)c->x[0];
        LOG("[d3mods] challenge rift: the game refused it: %.120s\n", e && c->x[0] > 0x10000 ? e : "(none)");
        return 0;
    }
    case MAIN + F_CR_SAVE: {  // ChallengeRiftRewardEarned_SaveToProfile(int user, reward *): the season tag
        uint64_t reward = c->x[1];
        if (!reward) return 0;
        uint32_t user = (uint32_t)c->x[0];
        uint32_t season = (uint32_t)gcall3(c, F_SEASON_NUM, 0, 0, 0);
        if (season) { ST32(reward + RW_BITS, LD32(reward + RW_BITS) | 8u); ST32(reward + RW_SEASON, season); }
        c->x[0] = user, c->x[1] = reward;
        LOG("[d3mods] challenge rift: reward of challenge %u saved, season %u\n", LD32(reward + RW_CHALLENGE), season);
        return 0;
    }
    case MAIN + F_CR_GRANT: {  // ChallengeRiftGrantRewardToPlayerIfEligible(Player *): an untagged reward gets the season
        uint64_t player = c->x[0];
        if (!player) return 0;
        uint32_t season = (uint32_t)gcall3(c, F_SEASON_NUM, 0, 0, 0);
        uint64_t end = player + PL_REWARDS_END, node = LD64(player + PL_REWARDS_HEAD), untagged = 0;
        int n = 0, current = 0;
        for (; node && node != end && n < 4096; node = LD64(node + NODE_NEXT), n++) {
            uint32_t earned = LD32(node + NODE_SEASON);
            if (season && earned == season) { current = 1; break; }
            if (!earned && !untagged) untagged = node;
        }
        if (season && n < 4096 && !current && untagged) ST32(untagged + NODE_SEASON, season);
        c->x[0] = player;
        return 0;
    }
    }
    return 0;
}

// ---- XVars, on the game's main thread (input.c fill_state)
static bool xvar_ok(uint32_t var, uint32_t vt_got, const char *name) {
    uint64_t vt = M64(var), want = M64(vt_got) + 0x10;
    if (vt != want) return false;  // (not built yet, or not this class)
    return !strncmp((const char *)(uintptr_t)(MAIN + var + 8), name, 0x40);
}
static void call_set(Cpu *c, uint64_t fn, uint32_t var, uint32_t v) {
    Cpu save = *c;
    c->x[0] = MAIN + var, c->x[1] = v, c->x[2] = 3;
    guest_call(c, MAIN + fn);
    *c = save;
}
static void set_bool(Cpu *c, uint32_t var, int v) { if ((M8(var + 0xb0) & 1) != (v & 1)) call_set(c, F_BOOL_SET, var, (uint32_t)v); }
static void set_u32(Cpu *c, uint32_t var, uint32_t v) { if (M32(var + 0xb0) != v) call_set(c, F_U32_SET, var, v); }

// D3_TEST_RIFT_CLOSE=<frame> (test of No Rift Close Timer without clearing a rift): from that frame, at a script's next
// Wait (the scripts' thread, the game's server side; from the main thread it crashed in main+0x777c00), the binding
// DungeonFinderClosingTriggered(30) is called as a script would, with a stand-in lua_State whose one argument is 30 -
// the "Nephalem portal closes in" countdown shows (30 s, or 0 with the cheat; the log says what the hook did)
// <frame>:fill instead fills the open rift's progress (SGameGlobals +0x260; main+0x941580 = it / the amount needed) and
// sends the event the last kill would (main+0x91e5b0 "LRALLMONSTERSKILLED"): the Rift Guardian comes.
enum { F_GAMEGLOBALS = 0x7b2990, F_RIFT_FRACTION = 0x941580, F_EVENT_SEND = 0x91e5b0 };
// <frame>:info instead logs what the closing script asks first: GameRiftIsOrphaned, DungeonFinderGetTieredLevel,
// DungeonFingerGetNumParticipants (sic) - the script waits 30 s only when all three say no (not orphaned, level < 0,
// not exactly one participant)
static double lua_test_call(Cpu *c, uint32_t fn, int nargs, double arg, uint32_t *tt) {
    static uint64_t L[0x40], stack[16];  // (lua_State: top +0x10, base +0x18; TValue {double, int tt})
    memset(stack, 0, sizeof stack);
    memcpy(&stack[0], &arg, 8);
    stack[1] = LUA_TNUMBER;
    L[LUA_BASE / 8] = (uint64_t)(uintptr_t)&stack[0], L[LUA_TOP / 8] = (uint64_t)(uintptr_t)&stack[2 * nargs];
    static Cpu save;
    save = *c;
    c->x[0] = (uint64_t)(uintptr_t)L;
    guest_call(c, MAIN + fn);
    *c = save;
    double v;
    memcpy(&v, &stack[0], 8);  // (the argument as the binding left it, or the value it pushed)
    if (tt) *tt = (uint32_t)stack[1];
    return v;
}
static void rift_close_test(Cpu *c) {
    static long at = -1;
    static const char *mode = "";
    if (at < 0) {
        const char *e = getenv("D3_TEST_RIFT_CLOSE");
        at = e ? atol(e) : 0;
        if (e && strchr(e, ':')) mode = strchr(e, ':') + 1;
    }
    extern uint64_t renderer_present_count(void);
    if (!at || (long)renderer_present_count() < at) return;
    at = 0, g_test_thread = 0;
    if (!strcmp(mode, "fill")) {  // the rift's progress bar full, and the event the game sends then (main+0x843ff8)
        uint64_t g = gcall3(c, F_GAMEGLOBALS, 0, 0, 0);
        if (!g) return;
        float p = 1.0f;
        if (!(LD32(g + 0x260) & 0x7fffffff)) memcpy((void *)(uintptr_t)(g + 0x260), &p, 4);
        memcpy(&p, (const void *)(uintptr_t)(g + 0x260), 4);
        gcall3(c, F_RIFT_FRACTION, 0, 0, 0);
        float f = s_get(c, 0);
        if (!(f > 0)) { LOG("[d3mods] test: no rift progress to fill (%g)\n", f); return; }
        float v = p / f;
        memcpy((void *)(uintptr_t)(g + 0x260), &v, 4);
        // (the event the last kill sends, main+0x843ff8, with the first player's ACD: the quest moves on to "Kill the Rift
        // Guardian" and the Guardian appears somewhere in the level. main+0x93f970, which also places it at that ACD,
        // crashed with a player's ACD - it wants a monster's)
        uint64_t pl = gcall3(c, F_PLFIRST, 0, 0, 0);
        uint32_t acd = pl ? LD32(pl + 4) : 0xffffffffu;
        static const char ev[] = "LRALLMONSTERSKILLED";
        gcall3(c, F_EVENT_SEND, (uint64_t)(uintptr_t)ev, acd, 0);
        LOG("[d3mods] test: rift progress %g of %g -> full, LRALLMONSTERSKILLED sent (acd %#x)\n", p, p / f, acd);
        return;
    }
    if (!strncmp(mode, "crdone", 6)) {  // <frame>:crdone:<ms>: the end of a Challenge Rift beaten in <ms> (the game's
        // ChallengeRiftHandleChallengeRewards(Player *, time, screen info), as its caller main+0x941314 does)
        static Cpu saved;  // (the hooked function this runs at the entry of gets its own registers back)
        saved = *c;
        uint64_t pl = gcall3(c, F_PLFIRST, 0, 0, 0);
        static uint32_t screen[8];
        uint32_t ms = mode[6] == ':' ? (uint32_t)atol(mode + 7) : 60000;
        if (!pl) { LOG("[d3mods] test: no player\n"); *c = saved; return; }
        LOG("[d3mods] test: Challenge Rift done in %u ms, the player's last rewarded challenge %u\n", ms, LD32(pl + PL_LAST_CR_REWARD));
        gcall3(c, F_CR_HANDLE, pl, ms, (uint64_t)(uintptr_t)screen);
        LOG("[d3mods] test: reward screen: challenge %u, item %#x, status %u (1 earned, 2 already earned, 0 too slow); "
            "last rewarded challenge now %u\n", screen[0], screen[1], screen[3], LD32(pl + PL_LAST_CR_REWARD));
        *c = saved;
        return;
    }
    if (!strncmp(mode, "cur:", 4)) {  // <frame>:cur:<type>:<amount>: the hero gets that much of a currency as a pickup
        // would (ModifyCurrencyAmount(ACD *, amount, type, reason 12, no sound), through its hook: the Gold / Materials
        // Multipliers), and the log says what the hero had before and has after (main+0x502430) - GitHub #26
        static Cpu saved;
        saved = *c;
        uint32_t type = (uint32_t)atoi(mode + 4);
        const char *p = strchr(mode + 4, ':');
        int64_t amount = p ? atoll(p + 1) : 1;
        uint64_t pl = gcall3(c, F_PLFIRST, 0, 0, 0);
        uint64_t acd = pl ? gcall3(c, F_ACDGET, LD32(pl + 4), 0, 0) : 0;
        if (!acd) { LOG("[d3mods] test: no hero\n"); *c = saved; return; }
        int64_t before = (int64_t)gcall3(c, 0x502430, acd, type, 0);
        c->x[3] = 12, c->x[4] = 1;
        gcall3(c, F_CURRENCY, acd, (uint64_t)amount, type);
        LOG("[d3mods] test: currency type %u +%lld given: the hero had %lld, has %lld\n", type, (long long)amount,
            (long long)before, (long long)gcall3(c, 0x502430, acd, type, 0));
        *c = saved;
        return;
    }
    if (!strcmp(mode, "altar")) {  // <frame>:altar: the Altar of Rites' "can node 0 be unlocked" (main+0x4b8530) and the
        // server's cost for it (main+0x96b4c0), called as the game does, with the hero: their hooks answer for Altars
        // Need No Ingredients (logged with D3_MODS_LOG); the hero's materials before / after say whether anything was taken
        static Cpu saved;
        saved = *c;
        uint64_t pl = gcall3(c, F_PLFIRST, 0, 0, 0);
        uint64_t acd = pl ? gcall3(c, F_ACDGET, LD32(pl + 4), 0, 0) : 0;
        if (!acd) { LOG("[d3mods] test: no hero\n"); *c = saved; return; }
        char lst[400];
        int o = 0, costly = -1;
        for (uint32_t n = 0; n < 30 && o < (int)sizeof lst - 12; n++) {  // (what each node's check answers now)
            uint32_t r = (uint32_t)gcall3(c, 0x4b8530, acd, n, 0);
            o += snprintf(lst + o, sizeof lst - o, " %u:%x", n, r == 0xffffffffu ? 0xff : r);
            if (r != 0xffffffffu && costly < 0) costly = (int)n;
        }
        LOG("[d3mods] test: altar checks (ff = can unlock):%s\n", lst);
        int n = costly >= 0 ? costly : 1;
        int64_t m0 = 0, m1 = 0;
        for (uint32_t t = 3; t < 40; t++) m0 += (int64_t)gcall3(c, 0x502430, acd, t, 0);
        uint32_t paid = (uint32_t)gcall3(c, 0x96b4c0, acd, (uint32_t)n, 0);
        for (uint32_t t = 3; t < 40; t++) m1 += (int64_t)gcall3(c, 0x502430, acd, t, 0);
        LOG("[d3mods] test: altar node %d cost step -> %u; all materials %lld -> %lld\n", n, paid, (long long)m0, (long long)m1);
        *c = saved;
        return;
    }
    if (!strcmp(mode, "dur") || !strcmp(mode, "durhit")) {  // <frame>:dur: the death penalty to durability, as a death
        // does on the server (main+0x841ac0(ACD *): each equipped item loses its part through main+0x503df0, whose hook
        // logs each item with D3_MODS_LOG). <frame>:durhit: one step of wear from fighting (main+0x504410(ACD *)). Needs
        // a hero of level 10 or more and God Mode off (the game's main+0x526f90 skips both otherwise)
        static Cpu saved;
        saved = *c;
        uint64_t pl = gcall3(c, F_PLFIRST, 0, 0, 0);
        uint64_t acd = pl ? gcall3(c, F_ACDGET, LD32(pl + 4), 0, 0) : 0;
        if (!acd) { LOG("[d3mods] test: no hero\n"); *c = saved; return; }
        bool hit = mode[3] == 'h';
        LOG("[d3mods] test: %s for the hero (level %d)\n", hit ? "wear from fighting" : "death durability penalty",
            (int32_t)gcall3(c, F_ATTRGETI, acd, A_LEVEL | 0xfffff000u, 0));
        gcall3(c, hit ? 0x504410 : F_DEATH_DURABILITY, acd, 0, 0);
        LOG("[d3mods] test: durability test done\n");
        *c = saved;
        return;
    }
    if (!strcmp(mode, "info")) {
        uint32_t t1, t2, t3;
        double orphan = lua_test_call(c, 0x8dcc50, 0, 0, &t1), level = lua_test_call(c, 0x8dbaf0, 0, 0, &t2),
               n = lua_test_call(c, 0x8dbb20, 0, 0, &t3);
        uint64_t ob;
        memcpy(&ob, &orphan, 8);
        LOG("[d3mods] test: rift orphaned %u (type %u), tiered level %.0f (type %u), participants %.0f (type %u)\n",
            (unsigned)(ob & 1), t1, level, t2, n, t3);
        return;
    }
    double v = lua_test_call(c, F_CLOSING, 1, 30, NULL);
    LOG("[d3mods] test: DungeonFinderClosingTriggered(30) called, its argument is now %.0f\n", v);
}

// D3_TEST_TOUR=<start frame>:<seconds per stop>[:any] (crash hunt: the "Out of Memory" players get at area loads): from
// that frame, every <seconds> the first player is warped to the next waypoint, round and round through every waypoint
// the game offers (Adventure Mode: all 5 acts), with the call the scripts' PlayerWarpToWaypoint(acd, n) makes (Lua
// binding main+0x8c18d0 -> main+0x92fc20 -> main+0x813ad0: warp now, or when the world has loaded, or after creating it).
// Runs on the server thread (set at sInitializeWorld), at the entry of the scripts' Wait - a point where scripts warp
// players themselves; with ":any", or when no Wait came for two periods, at any other hooked function on that thread
// (the log says which, "via"). God mode is put on each stop (monsters at waypoints). The first 10 s log which hooks run
// on the server thread and how often.
enum { F_WP_TABLE = 0x46f1c0,   // -> T: rows (u64 *T, 0x2c each), count (u64 at T+8). Row +0 act (0/100/../400), +4 flags
                                //    (bit0 story, bit1 Adventure), +8 world SNO, +0xc level area SNO
       F_OPEN_WORLD = 0x4caf60, // GameIsOpenWorld (Adventure Mode)
       F_WP_ACTIVE = 0x7bba60,  // IsWaypointActivated(SGameGlobals *, n) (always 1 in Adventure Mode)
       F_WARP_WP = 0x813ad0,    // (ACD id, -1, waypoint n) -> 1 = warped / queued / world being created
       F_SRV_MESSAGES = 0x961510, // the server handles the client's messages (calls the big switch main+0x962d00)
       WP_ROW = 0x2c };
// D3_TEST_TOUR options ":packs" (a monster pack at the hero one period after each stop) and ":rifts" (Adventure Mode:
// waypoint stops, then a town, its obelisk's Nephalem Rift and its levels, a pack at each stop; then waypoints again),
// ":boss" (with rifts: the Rift Guardian at the last level). work\soak_tour\proposal_rifts.md has the analysis.
enum { GOT_GAME_TLS = 0x114a8d0,  // GOT: the game context's TLS slot object (the game: ldr x0,[got]; bl 0x93d0)
       F_TLS_GET = 0x0093d0,      // (slot object) -> the game context of this thread
       F_SNO_BY_NAME = 0x748450,  // (SNO group, name) -> SNO or -1 (group 1 actors, 0x30 worlds)
       F_ACTOR_NEXT = 0x86c390,   // (u64 it[2] = {0xffff, 0}) -> the next server actor (0x290 bytes) or 0
       F_PORTAL_DEST = 0x86cc80,  // (Actor *, u32 dest[3]) -> dest[0] = the world SNO a portal leads to (-1: no portal)
       F_USE_PORTAL = 0x7ce4a0,   // (portal ACD *, user ACD *): what clicking a portal does (gizmo use 0x7cef00)
       F_WORLD_SNO = 0x677280,    // (world id) -> world SNO
       F_RIFT_LEVEL = 0x6778c0,   // (world SNO) -> rift level 1..10, -1 = not a rift level
       F_RIFT_WORLD = 0x677a10,   // (rift level 1..10) -> its world SNO (X1_LR_Level_NN) or -1
       F_WARP_WORLD = 0x7b9670,   // (ACD id, world SNO, start -1 = the world's own, 10, leader 0; s0 0): PlayerWarpToWorld
       F_RIFT_VOTE = 0x7767f0,    // (obelisk ACD id, Player *): the obelisk's "open rift" vote (gizmo type 0x4e)
       F_RIFT_ACCEPT = 0x77a560,  // (tier -1 = Nephalem Rift, Player *, pay 0) = CMSG_RIFT_START_ACCEPTED; alone it opens
       F_RIFT_ENTER = 0x77c8a0,   // (Player *) -> 0x77b040(P, 0x10): through the open rift's portal into level 1
       F_PLAYER_ODD = 0x5270e0,   // (Player *) != 0: 0x77b040 would assert (fatal) - never enter then
       F_SPAWN = 0x936160,        // (actor name, at ACD id, 0, 1, 0, 0x19, 0) -> new ACD id or -1 (ActorSpawnMonster)
       GIZMO_OBELISK = 0x4e,      // ACD +0x148 gizmo type of the rift obelisk
       ACD_WORLD = 0xa0, ACD_GIZMO = 0x148, ACTOR_ACD = 0x10, ACTOR_SNO = 0x14,
       RS_FLAGS = 0x8, RS_TIER = 0x14, RS_OBELISK = 0x18, RS_PORTAL = 0x1c,         // rift state: ctx +0x58 -> +0x738
       DF_COUNT = 0x58c, DF_WORLD0 = 0x1cc, DF_NAME0 = 0x1dc, DF_FINDER0 = 0x21c, DF_STRIDE = 0x60 };  // +0x6e8
static int g_tour_rifts, g_tour_packs, g_tour_boss, g_tour_cube;
static uint64_t tour_srv(Cpu *c, uint32_t off) {  // the server game's +off (0x738 rift state, 0x6e8 dungeon finder)
    uint64_t ctx = gcall3(c, F_TLS_GET, LD64(M64(GOT_GAME_TLS)), 0, 0);
    uint64_t g = ctx ? LD64(ctx + 0x58) : 0;
    return g ? LD64(g + off) : 0;
}
static uint64_t tour_actor_acd(Cpu *c, uint64_t actor) {
    uint32_t id = LD32(actor + ACTOR_ACD);
    return id == 0xffffffffu ? 0 : gcall3(c, F_ACDGET, id, 0, 0);
}
static int tour_row_ok(Cpu *c, uint64_t rows, uint32_t i, int ow) {  // (the waypoint tour's own test)
    uint64_t r = rows + (uint64_t)i * WP_ROW;
    if (LD32(r + 8) == 0xffffffffu || (ow ? !(LD8(r + 4) & 2) : !(LD8(r + 4) & 1))) return 0;
    return ow || (gcall3(c, F_WP_ACTIVE, gcall3(c, F_GAMEGLOBALS, 0, 0, 0), i, 0) & 1);
}
static uint32_t tour_find_obelisk(Cpu *c, uint32_t world) {  // the rift obelisk's ACD id in that world, or -1
    static uint64_t it[2];
    static const char name[] = "x1_OpenWorld_LootRunObelisk_B";
    uint32_t sno = (uint32_t)gcall3(c, F_SNO_BY_NAME, 1, (uint64_t)(uintptr_t)name, 0);
    it[0] = 0xffff, it[1] = 0;
    for (int k = 0; k < 0x10000; k++) {
        uint64_t a = gcall3(c, F_ACTOR_NEXT, (uint64_t)(uintptr_t)it, 0, 0);
        if (!a) break;
        uint64_t acd = tour_actor_acd(c, a);
        if (!acd || LD32(acd + ACD_WORLD) != world) continue;
        if (LD32(acd + ACD_GIZMO) == GIZMO_OBELISK || (sno != 0xffffffffu && LD32(a + ACTOR_SNO) == sno)) {
            LOG("[tour] rift: obelisk ACD %#x (gizmo type %#x, actor SNO %#x, %s SNO %#x)\n", LD32(a + ACTOR_ACD),
                LD32(acd + ACD_GIZMO), LD32(a + ACTOR_SNO), name, sno);
            return LD32(a + ACTOR_ACD);
        }
    }
    return 0xffffffffu;
}
static uint64_t tour_find_portal(Cpu *c, uint32_t world, uint32_t to) {  // ACD * of a portal in that world leading to
    static uint64_t it[2];                                               // world SNO `to`, or 0
    static volatile uint32_t dest[4];
    it[0] = 0xffff, it[1] = 0;
    for (int k = 0; k < 0x10000; k++) {
        uint64_t a = gcall3(c, F_ACTOR_NEXT, (uint64_t)(uintptr_t)it, 0, 0);
        if (!a) break;
        uint64_t acd = tour_actor_acd(c, a);
        if (!acd || LD32(acd + ACD_WORLD) != world) continue;
        dest[0] = dest[1] = dest[2] = dest[3] = 0xffffffffu;
        gcall3(c, F_PORTAL_DEST, a, (uint64_t)(uintptr_t)dest, 0);
        if (dest[0] == to) return acd;
    }
    return 0;
}
static void tour_pack(Cpu *c, uint32_t acd, int stop, uint32_t wsno, int level) {  // D3_TOUR_PACK="name[*n],..."
    static char list[512], logb[640];
    const char *e = getenv("D3_TOUR_PACK");
    snprintf(list, sizeof list, "%s", e && *e ? e :
             "Spawner_Amiibo_Demons*1,ZombieSkinny_A*6,FallenGrunt_A*6,Skeleton_A*6,TriuneCultist_A*4");
    int len = 0, made = 0, asked = 0;
    logb[0] = 0;
    for (char *s = list; s && *s;) {
        char *next = strchr(s, ',');
        if (next) *next++ = 0;
        char *star = strchr(s, '*');
        int cnt = star ? atoi(star + 1) : 1;
        if (star) *star = 0;
        if (cnt < 1) cnt = 1;
        if (cnt > 40) cnt = 40;
        int ok = 0;
        for (int i = 0; i < cnt; i++) {
            c->x[3] = 1, c->x[4] = 0, c->x[5] = 0x19, c->x[6] = 0;  // (as ActorSpawnMonster(name, actor) passes them)
            if ((uint32_t)gcall3(c, F_SPAWN, (uint64_t)(uintptr_t)s, acd, 0) != 0xffffffffu) ok++;
        }
        made += ok, asked += cnt;
        if (len < (int)sizeof logb - 80) len += snprintf(logb + len, sizeof logb - len, " %s %d/%d", s, ok, cnt);
        s = next;
    }
    LOG("[tour] stop %d: pack at the hero (world %#x, rift level %d):%s - %d of %d spawned\n", stop, wsno, level, logb,
        made, asked);
}
static void tour_boss(Cpu *c, uint32_t acd) {  // as D3_TEST_RIFT_CLOSE=<f>:fill: bar full + the last kill's event
    uint64_t g = gcall3(c, F_GAMEGLOBALS, 0, 0, 0);
    if (!g) return;
    float p = 1.0f;
    if (!(LD32(g + 0x260) & 0x7fffffff)) memcpy((void *)(uintptr_t)(g + 0x260), &p, 4);
    memcpy(&p, (const void *)(uintptr_t)(g + 0x260), 4);
    gcall3(c, F_RIFT_FRACTION, 0, 0, 0);
    float f = s_get(c, 0);
    if (!(f > 0)) { LOG("[tour] rift: no progress bar to fill (%g)\n", f); return; }
    float v = p / f;
    memcpy((void *)(uintptr_t)(g + 0x260), &v, 4);
    static const char ev[] = "LRALLMONSTERSKILLED";
    gcall3(c, F_EVENT_SEND, (uint64_t)(uintptr_t)ev, acd, 0);
    LOG("[tour] rift: progress %g -> %g (full), LRALLMONSTERSKILLED sent: the Rift Guardian comes\n", p, v);
}
static void tour_rift_levels(Cpu *c) {  // what the rift scripts set up (DungeonFinderAddLevel)
    uint64_t df = tour_srv(c, 0x6e8);
    uint32_t k = df ? LD32(df + DF_COUNT) : 0;
    LOG("[tour] rift: %u levels set up%s\n", k, k ? ":" : " (yet)");
    for (uint32_t i = 0; i < k && i < 10; i++) {
        uint64_t r = df + (uint64_t)i * DF_STRIDE;
        LOG("[tour]   level %u: world %#x, \"%.63s\", finder %#x\n", i + 1, LD32(r + DF_WORLD0),
            (const char *)(uintptr_t)(r + DF_NAME0), LD32(r + DF_FINDER0));
    }
}
// D3_TEST_TOUR option ":cube" (free cube test, GitHub #31): the first step warps to the Act III town, the next ones find
// Kanai's Cube there (actor KanaiCube_Stand), set the hero's materials (currency types 3-12) to 0 and put the hero at
// the cube (ActorWarpToActor's main+0x92b710(ACD id, ACD id)): A next to it opens its window; keys do the rest.
enum { F_WARP_TO_ACTOR = 0x92b710, F_CURRENCY_GET = 0x502430 };
static void tour_cube(Cpu *c, uint32_t acd, uint64_t rows, uint32_t n, int ow) {
    static int phase, tries;
    uint64_t pacd = gcall3(c, F_ACDGET, acd, 0, 0);
    if (!pacd || phase > 1) return;
    uint32_t world = LD32(pacd + ACD_WORLD);
    if (phase == 0) {
        for (uint32_t i = 0; i < n; i++)
            if ((int32_t)LD32(rows + (uint64_t)i * WP_ROW) == 200 && tour_row_ok(c, rows, i, ow)) {
                LOG("[tour] cube: to the Act III town (waypoint %u)\n", i);
                gcall3(c, F_WARP_WP, acd, 0xffffffffu, i);
                break;
            }
        phase = 1;
        return;
    }
    static uint64_t it[2];
    static const char *names[4] = {"Kanais_Cube", "KanaiCube_Stand", "P3_ZoltunKulle_Cube", NULL};
    const char *other = getenv("D3_TOUR_ACTOR");  // (another actor of the Act III town instead, e.g. the Mystic: no
    if (other) names[0] = other, names[1] = names[2] = NULL;  //  materials change)
    uint64_t cube = 0;
    for (int ni = 0; ni < 3 && !cube; ni++) {
        if (!names[ni]) continue;
        uint32_t sno = (uint32_t)gcall3(c, F_SNO_BY_NAME, 1, (uint64_t)(uintptr_t)names[ni], 0);
        it[0] = 0xffff, it[1] = 0;
        for (int k = 0; k < 0x10000 && sno != 0xffffffffu; k++) {
            uint64_t a = gcall3(c, F_ACTOR_NEXT, (uint64_t)(uintptr_t)it, 0, 0);
            if (!a) break;
            uint64_t ad = tour_actor_acd(c, a);
            if (!ad || LD32(ad + ACD_WORLD) != world || LD32(a + ACTOR_SNO) != sno) continue;
            LOG("[tour] cube: %s (SNO %#x): ACD %#x, gizmo type %#x (main+0x4d2db0: %#x)\n", names[ni], sno, LD32(ad),
                LD32(ad + ACD_GIZMO), (uint32_t)gcall3(c, 0x4d2db0, ad, 0, 0));
            cube = ad;
            break;
        }
    }
    if (!cube) {
        if (++tries < 4) return;
        LOG("[tour] cube: no Kanai's Cube in world %#x\n", (uint32_t)gcall3(c, F_WORLD_SNO, world, 0, 0));
        phase = 2;
        return;
    }
    char buf[400];
    int len = 0;
    for (uint32_t t = 3; t <= 12 && !other; t++) {  // (the crafting materials, Death's Breath, Forgotten Souls, ...)
        int64_t have = (int64_t)gcall3(c, F_CURRENCY_GET, pacd, t, 0);
        if (have <= 0) continue;
        c->x[3] = 12, c->x[4] = 1;
        gcall3(c, F_CURRENCY, pacd, (uint64_t)(-have), t);
        if (len < (int)sizeof buf - 40)
            len += snprintf(buf + len, sizeof buf - len, " %u:%lld->%lld", t, (long long)have,
                            (long long)(int64_t)gcall3(c, F_CURRENCY_GET, pacd, t, 0));
    }
    LOG("[tour] cube: materials set to 0:%s\n", len ? buf : " (none)");
    // (the cube stand isn't a gizmo: the Switch's cube window opens on the client when A is pressed next to it)
    LOG("[tour] cube: the hero is put at Kanai's Cube (ACD %#x; ActorWarpToActor's main+0x92b710): press A\n", LD32(cube));
    gcall3(c, F_WARP_TO_ACTOR, acd, LD32(cube), 0);
    phase = 2;
}
// One period of the packs / rifts tour. 1 = it did this period's step, 0 = the normal waypoint stop happens now.
static int tour_extra(Cpu *c, uint64_t pl, uint32_t acd, uint64_t rows, uint32_t n, int ow, int *stops) {
    static int want_pack, phase, tries, between, town_k, town_fail, runs, from = -1, fell_back, boss_done;
    static const int32_t k_town_act[] = {0, 100, 200, 400};  // (Act IV has no town of its own)
    uint64_t pacd = gcall3(c, F_ACDGET, acd, 0, 0);
    uint32_t world = pacd ? LD32(pacd + ACD_WORLD) : 0xffffffffu;
    uint32_t wsno = world != 0xffffffffu ? (uint32_t)gcall3(c, F_WORLD_SNO, world, 0, 0) : 0xffffffffu;
    int cur = wsno != 0xffffffffu ? (int)gcall3(c, F_RIFT_LEVEL, wsno, 0, 0) : -1;
    if (!pacd) return 0;
    if (want_pack) {  // a stop was reached one period ago: its fight now, the next move one period later
        want_pack = 0;
        tour_pack(c, acd, *stops, wsno, cur);
        return 1;
    }
    if (g_tour_rifts && !ow) { LOG("[tour] rifts need Adventure Mode: waypoints + packs only\n"); g_tour_rifts = 0; }
    if (!g_tour_rifts) { want_pack = 1; return 0; }
    uint64_t rs = tour_srv(c, 0x738);
    uint32_t fl = rs ? LD32(rs + RS_FLAGS) : 0;
    const char *bs = getenv("D3_TOUR_BETWEEN");  // waypoint stops between two rift runs (default 2)
    int nbetween = bs ? atoi(bs) : 2;
    switch (phase) {
    case 0:  // waypoint stops (the tour_step code), each with a pack
        if (between++ < nbetween) { want_pack = 1; return 0; }
        between = 0, phase = 1;
        // fall through
    case 1: {  // to a town: the first waypoint of an act (Adventure Mode towns have the obelisk)
        int w = -1;
        int32_t act = 0;
        for (int k = 0; k < 4 && w < 0; k++) {
            act = k_town_act[town_k++ % 4];
            for (uint32_t i = 0; i < n && w < 0; i++)
                if ((int32_t)LD32(rows + (uint64_t)i * WP_ROW) == act && tour_row_ok(c, rows, i, ow)) w = (int)i;
        }
        if (w < 0) { LOG("[tour] rift: no town waypoint\n"); phase = 0; return want_pack = 1, 0; }
        ++*stops;
        LOG("[tour] stop %d: rift run %d: town waypoint %d (act %d)\n", *stops, runs + 1, w, act / 100 + 1);
        if (!(g_cheats & D3C_GOD)) enable_god(c);
        gcall3(c, F_WARP_WP, acd, 0xffffffffu, (uint32_t)w);
        phase = 2, tries = 0;
        return 1;
    }
    case 2: {  // the obelisk: open a Nephalem Rift (or go into the one already open)
        if (!rs) { LOG("[tour] rift: no rift state\n"); phase = 0; return want_pack = 1, 0; }
        if (!(fl & 0x10)) {
            uint32_t ob = tour_find_obelisk(c, world);
            if (ob == 0xffffffffu) {
                if (++tries < 2) return 1;  // (the town may still be loading)
                LOG("[tour] rift: no obelisk in world %#x\n", wsno);
                if (++town_fail >= 4) { LOG("[tour] rift: no town with an obelisk: rifts off\n"); g_tour_rifts = 0; }
                phase = 1;
                return 1;
            }
            town_fail = 0;
            if (fl & 0x7e) {
                LOG("[tour] rift: busy (flags %#x)\n", fl);
                if (++tries < 3) return 1;
                phase = 0;
                return want_pack = 1, 0;
            }
            if (!(fl & 1)) gcall3(c, F_RIFT_VOTE, ob, pl, 0);
            gcall3(c, F_RIFT_ACCEPT, 0xffffffffu, pl, 0);
            fl = LD32(rs + RS_FLAGS);
            LOG("[tour] rift: vote + accept at obelisk %#x -> flags %#x, tier %d, obelisk %#x, portal %#x\n", ob, fl,
                (int32_t)LD32(rs + RS_TIER), LD32(rs + RS_OBELISK), LD32(rs + RS_PORTAL));
        } else {
            LOG("[tour] rift: one is open already (flags %#x, portal %#x)\n", fl, LD32(rs + RS_PORTAL));
        }
        phase = 3, tries = 0;  // (in one period: the rift scripts set up its levels meanwhile)
        return 1;
    }
    case 3: {  // into level 1 through the rift's portal (0x77b040, as joining an open rift does)
        uint32_t portal = rs ? LD32(rs + RS_PORTAL) : 0xffffffffu;
        if (!(fl & 0x10) || portal == 0xffffffffu || !gcall3(c, F_ACDGET, portal, 0, 0) ||
            (gcall3(c, F_PLAYER_ODD, pl, 0, 0) & 1)) {
            if (++tries < 3) return 1;
            LOG("[tour] rift: can't go in (flags %#x, portal %#x)\n", fl, portal);
            phase = 0;
            return want_pack = 1, 0;
        }
        tour_rift_levels(c);
        ++*stops;
        LOG("[tour] stop %d: rift run %d: into the rift (portal %#x)\n", *stops, runs + 1, portal);
        if (!(g_cheats & D3C_GOD)) enable_god(c);
        gcall3(c, F_RIFT_ENTER, pl, 0, 0);
        phase = 4, tries = 0, from = -1, fell_back = 0, boss_done = 0, want_pack = 1;
        return 1;
    }
    case 4: {  // the next level through this level's exit portal (as clicking it)
        if (cur < 1) {
            if (++tries < 2) return 1;  // (still loading)
            LOG("[tour] rift: the hero isn't in a rift level (world %#x)\n", wsno);
            phase = 0, runs++;
            return want_pack = 1, 0;
        }
        uint64_t df = tour_srv(c, 0x6e8);
        uint32_t count = df ? LD32(df + DF_COUNT) : 0;
        uint32_t to = cur < 10 && (!count || (uint32_t)cur < count) ? (uint32_t)gcall3(c, F_RIFT_WORLD, cur + 1, 0, 0)
                                                                     : 0xffffffffu;
        uint64_t portal = to != 0xffffffffu ? tour_find_portal(c, world, to) : 0;
        if (cur == from) {  // the portal didn't take the hero on: by world SNO (PlayerWarpToWorld's core), once
            if (fell_back || to == 0xffffffffu) { LOG("[tour] rift: stuck at level %d\n", cur); phase = 0, runs++; return want_pack = 1, 0; }
            portal = 0;
        }
        if (!portal && (to == 0xffffffffu || !count)) {  // last level (or no level list and no exit portal)
            if (g_tour_boss && !boss_done) { boss_done = 1; tour_boss(c, acd); return 1; }
            LOG("[tour] rift run %d: done at level %d (%u levels set up, next world %#x)\n", runs + 1, cur, count, to);
            phase = 0, runs++;
            return want_pack = 1, 0;  // (the waypoint stop now takes the hero out)
        }
        ++*stops;
        if (portal) {
            LOG("[tour] stop %d: rift run %d: level %d -> %d through portal ACD %#x\n", *stops, runs + 1, cur, cur + 1,
                LD32(portal));
            gcall3(c, F_USE_PORTAL, portal, pacd, 0);
        } else {
            LOG("[tour] stop %d: rift run %d: level %d -> %d by world SNO %#x (%s)\n", *stops, runs + 1, cur, cur + 1, to,
                cur == from ? "the portal didn't work" : "no exit portal found");
            fell_back = 1;
            c->x[3] = 10, c->x[4] = 0;
            s_set(c, 0, 0.0f);
            gcall3(c, F_WARP_WORLD, acd, to, 0xffffffffu);
        }
        if (cur != from) fell_back = portal ? 0 : 1;
        from = cur, want_pack = 1;
        return 1;
    }
    }
    return 0;
}

static void tour_step(Cpu *c, uint64_t addr) {
    extern uint64_t renderer_present_count(void);
    extern uint64_t SDL_GetTicks(void);
    static long start = -1;
    static uint32_t secs = 20;
    static int any, busy, stops, last = -1, lap, listed, diag_done;
    static uint64_t next_ms, diag_end;
    static uint32_t h_addr[24], h_n[24];
    if (busy) return;  // (the game functions called below enter hooks on this thread too)
    if (start < 0) {
        const char *e = getenv("D3_TEST_TOUR");
        start = e ? atol(e) : 0;
        const char *p = e ? strchr(e, ':') : NULL;
        if (p) { secs = (uint32_t)atol(p + 1); p = strchr(p + 1, ':'); }
        for (; p; p = strchr(p + 1, ':')) {  // options after the seconds, any order: any, packs, rifts, boss
            if (!strncmp(p + 1, "any", 3)) any = 1;
            else if (!strncmp(p + 1, "packs", 5)) g_tour_packs = 1;
            else if (!strncmp(p + 1, "rifts", 5)) g_tour_rifts = g_tour_packs = 1;
            else if (!strncmp(p + 1, "boss", 4)) g_tour_boss = 1;
            else if (!strncmp(p + 1, "cube", 4)) g_tour_cube = 1;
        }
        if (secs < 3) secs = 3;
        if (start) LOG("[tour] on: from frame %ld, a step every %u s%s%s%s%s\n", start, secs, any ? " (any hook)" : "",
                       g_tour_packs ? ", monster packs" : "", g_tour_rifts ? ", Nephalem Rifts" : "",
                       g_tour_boss ? ", Rift Guardian" : "");
    }
    if (!start || (long)renderer_present_count() < start) return;
    if (addr == MAIN + F_INITWORLD || addr == MAIN + F_GAME_ERROR) return;  // (not inside a world's setup / the error report)
    uint64_t now = SDL_GetTicks();
    if (!diag_done) {  // which hooked functions run on the server thread, and how often (is the tour fed often enough?)
        if (!diag_end) diag_end = now + 10000;
        if (now < diag_end) {
            uint32_t a = (uint32_t)(addr - MAIN);
            int i = 0;
            while (i < 24 && h_addr[i] && h_addr[i] != a) i++;
            if (i < 24) h_addr[i] = a, h_n[i]++;
        } else {
            char buf[512];
            int len = 0;
            for (int i = 0; i < 24 && h_addr[i] && len < (int)sizeof buf - 40; i++)
                len += snprintf(buf + len, sizeof buf - len, " %#x x%u", h_addr[i], h_n[i]);
            LOG("[tour] server-thread hooks in the first 10 s:%s\n", len ? buf : " none");
            diag_done = 1;
        }
    }
    if (!next_ms) next_ms = now + 2000;
    if (now < next_ms) return;
    int late = now > next_ms + 2000ull * secs;
    // (main+0x961510: the server handles the client's messages - where the game itself warps a player to the waypoint
    // the map asked for - every frame; from a system call instead the world wasn't always set up: a crash)
    if (addr != MAIN + F_WAIT && addr != MAIN + F_SRV_MESSAGES && !any && !late) return;
    // (spawns not inside a script's Wait: 0x936170 would give the monsters to that script)
    if ((g_tour_packs || g_tour_rifts) && addr == MAIN + F_WAIT && !late) return;
    busy = 1;
    static Cpu saved;  // (the hooked function this runs at the entry of gets its own registers back)
    saved = *c;
    next_ms = now + 1000ull * secs;
    uint64_t t = gcall3(c, F_WP_TABLE, 0, 0, 0);
    uint64_t rows = t ? LD64(t) : 0;
    uint32_t n = t ? (uint32_t)LD64(t + 8) : 0;
    int ow = (int)(gcall3(c, F_OPEN_WORLD, 0, 0, 0) & 1);
    uint64_t pl = gcall3(c, F_PLFIRST, 0, 0, 0);
    uint32_t acd = pl ? LD32(pl + 4) : 0xffffffffu;
    if (!rows || !n || n > 512) {
        LOG("[tour] no waypoint list (%#llx, %u)\n", (unsigned long long)t, n);
    } else if (acd == 0xffffffffu || !gcall3(c, F_ACDGET, acd, 0, 0)) {
        next_ms = now + 1000;  // (no hero in the game yet: again in 1 s)
    } else {
        if (!listed) {
            listed = 1;
            LOG("[tour] %u waypoints (%s):\n", n, ow ? "Adventure Mode" : "story mode");
            for (uint32_t i = 0; i < n; i++) {
                uint64_t r = rows + (uint64_t)i * WP_ROW;
                LOG("[tour]   %u: act %d flags %#x world %#x level area %#x\n", i, (int32_t)LD32(r), LD8(r + 4),
                    LD32(r + 8), LD32(r + 0xc));
            }
        }
        if (g_tour_cube) { tour_cube(c, acd, rows, n, ow); goto done; }
        if ((g_tour_packs || g_tour_rifts) && tour_extra(c, pl, acd, rows, n, ow, &stops)) goto done;
        int w = -1;
        for (uint32_t k = 1; k <= n && w < 0; k++) {
            uint32_t i = (uint32_t)(last + (int)k) % n;
            uint64_t r = rows + (uint64_t)i * WP_ROW;
            if (LD32(r + 8) == 0xffffffffu) continue;  // (no world)
            if (ow ? !(LD8(r + 4) & 2) : !(LD8(r + 4) & 1)) continue;  // (not offered in this mode)
            if (!ow && !(gcall3(c, F_WP_ACTIVE, gcall3(c, F_GAMEGLOBALS, 0, 0, 0), i, 0) & 1)) continue;
            w = (int)i;
        }
        if (w < 0) {
            LOG("[tour] no usable waypoint\n");
        } else {
            if (w <= last) lap++;
            last = w;
            uint64_t r = rows + (uint64_t)w * WP_ROW;
            int32_t act = (int32_t)LD32(r);
            stops++;
            LOG("[tour] stop %d: waypoint %d (act %d, world %#x, level area %#x; lap %d, via %#llx%s)\n", stops, w,
                act >= 0 && act <= 400 ? act / 100 + 1 : act, LD32(r + 8), LD32(r + 0xc), lap + 1,
                (unsigned long long)(addr - MAIN), late && addr != MAIN + F_WAIT && addr != MAIN + F_SRV_MESSAGES ? ", late" : "");
            if (!(g_cheats & D3C_GOD)) enable_god(c);
            uint32_t ok = (uint32_t)gcall3(c, F_WARP_WP, acd, 0xffffffffu, (uint32_t)w) & 1;
            if (!ok) LOG("[tour] stop %d: the game refused waypoint %d\n", stops, w);
        }
    }
done:
    *c = saved;
    busy = 0;
}

// The game's mapped memory in the log: a line each time it passes another 256 MB (a slow climb over a session shows a
// leak; the "Out of Memory Error" report says where it ended). D3_MEM_LOG=<seconds>: also a line that often.
static void d3_mem_watch(void) {
    extern uint64_t kernel_phys_mapped(int *pieces);
    extern uint64_t SDL_GetTicks(void);
    static uint64_t high, last_ms;
    static long every = -1;
    // (GitHub #47: a line every 10 minutes by default too, with the PC's side - a long session's log shows what grew)
    if (every < 0) every = getenv("D3_MEM_LOG") ? atol(getenv("D3_MEM_LOG")) : 600;
    uint64_t now = SDL_GetTicks();
    if (now - last_ms < 1000) return;
    int pieces;
    uint64_t m = kernel_phys_mapped(&pieces);
    bool step = m >= high + (256ull << 20);
    static uint64_t last_log;
    if (step || (every > 0 && now - last_log >= (uint64_t)every * 1000)) {
        if (step) high = m & ~((256ull << 20) - 1);
        last_log = now;
        char pc[160] = "";
#ifdef _WIN32
        extern void plat_mem_info(uint64_t *priv, uint64_t *heap, uint64_t *commit, uint64_t *limit);
        uint64_t pv, hp, cm, lm;
        plat_mem_info(&pv, &hp, &cm, &lm);
        snprintf(pc, sizeof pc, "; process %llu MB (C heap %llu MB), PC commit %llu of %llu MB", (unsigned long long)(pv >> 20),
                 (unsigned long long)(hp >> 20), (unsigned long long)(cm >> 20), (unsigned long long)(lm >> 20));
#endif
        LOG("[mem] the game has %llu MB mapped (%d pieces) at %llu s%s\n", (unsigned long long)(m >> 20), pieces,
            (unsigned long long)(now / 1000), pc);
    }
    // D3_HEAP_LOG=<seconds> (GitHub #28: "Unable to allocate 4467520 bytes" after 20 min in a town, 2.6 GB mapped as
    // always): the game's heap manager (main+0x1a50690; its allocator main+0xa36e20 takes heap +0x58 when none is
    // given, and calls +0x60 to free memory before giving up) and that default heap, as raw words, to see what grows
    static long heap_every = -1;
    static uint64_t heap_last;
    if (heap_every < 0) heap_every = getenv("D3_HEAP_LOG") ? atol(getenv("D3_HEAP_LOG")) : 0;
    if (heap_every > 0 && now - heap_last >= (uint64_t)heap_every * 1000) {
        heap_last = now;
        uint64_t mgr = M64(0x1a50690);
        if (mgr) {
            char b[1400];
            int o = 0;
            uint64_t h = LD64(mgr + 0x58);
            for (int i = 0; i < 24 && o < (int)sizeof b - 20; i++) o += snprintf(b + o, sizeof b - o, " %llx", (unsigned long long)LD64(mgr + 8 * i));
            LOG("[heap] %llu s mgr %llx:%s\n", (unsigned long long)(now / 1000), (unsigned long long)mgr, b);
            if (h) {
                o = 0;
                for (int i = 0; i < 40 && o < (int)sizeof b - 20; i++) o += snprintf(b + o, sizeof b - o, " %llx", (unsigned long long)LD64(h + 8 * i));
                LOG("[heap] %llu s default %llx (vt %llx):%s\n", (unsigned long long)(now / 1000), (unsigned long long)h,
                    (unsigned long long)LD64(h), b);
                // (GitHub #29/#30: the asset arena - the heap object main+0x10c6080 that the asset caches pass to the
                // allocator; its allocate main+0x6c13e0 works on *main+0x11572d0 through main+0x6c0bc0)
                {   // (GitHub #29) the page arena's budget / asked / mapped / blocks and the alias region's free space
                    extern uint64_t kernel_alias_free(uint64_t *largest);
                    uint64_t pa = M64(0x1a50660), big = 0, fr = kernel_alias_free(&big);
                    if (pa)
                        LOG("[heap] %llu s page arena: budget %llu MB, asked %llu MB, mapped %llu MB in %u blocks; alias free "
                            "%llu MB, largest gap %llu MB\n", (unsigned long long)(now / 1000),
                            (unsigned long long)(LD64(pa + 0x18) >> 20), (unsigned long long)(LD64(pa + 0x20) >> 20),
                            (unsigned long long)(LD64(pa + 0x28) >> 20), (unsigned)LD32(pa + 8),
                            (unsigned long long)(fr >> 20), (unsigned long long)(big >> 20));
                }
                uint64_t ar = M64(0x11572d0);
                if (((ar >= 0x7100000000ull && ar < 0x7300000000ull) || (ar >= MAIN && ar < MAIN + 0x2000000)) && !(ar & 7)) {
                    o = 0;
                    for (int i = 0; i < 40 && o < (int)sizeof b - 20; i++) o += snprintf(b + o, sizeof b - o, " %llx", (unsigned long long)LD64(ar + 8 * i));
                    LOG("[heap] %llu s asset arena %llx:%s\n", (unsigned long long)(now / 1000), (unsigned long long)ar, b);
                    for (int i = 0; i < 4; i++) {  // (its first four words: the allocator objects main+0x6c0bc0 is given)
                        uint64_t hh = LD64(ar + 8 * i);
                        if (hh < 0x7100000000ull || hh >= 0x7300000000ull || (hh & 7)) continue;
                        char w[700];
                        int q = 0;
                        for (int j = 0; j < 24 && q < (int)sizeof w - 20; j++) q += snprintf(w + q, sizeof w - q, " %llx", (unsigned long long)LD64(hh + 8 * j));
                        LOG("[heap]   arena[%d] %llx:%s\n", i, (unsigned long long)hh, w);
                    }
                } else LOG("[heap] %llu s asset arena pointer %llx\n", (unsigned long long)(now / 1000), (unsigned long long)ar);
                // (GitHub #29/#30: the out-of-memory requests come through main+0x6c5bd0, which passes the heap at
                // *main+0x114b8e8 to its pool object's allocate - log that heap as raw words too)
                uint64_t ph = M64(0x114b8e8);
                if (ph >= MAIN && ph < 0x7300000000ull && !(ph & 7)) {
                    uint64_t hp = LD64(ph);
                    o = 0;
                    for (int i = 0; i < 24 && o < (int)sizeof b - 20; i++) o += snprintf(b + o, sizeof b - o, " %llx", (unsigned long long)LD64(ph + 8 * i));
                    LOG("[heap] %llu s pool heap ptr %llx -> %llx:%s\n", (unsigned long long)(now / 1000),
                        (unsigned long long)ph, (unsigned long long)hp, b);
                    if (hp >= 0x7100000000ull && hp < 0x7300000000ull && !(hp & 7)) {
                        o = 0;
                        for (int i = 0; i < 24 && o < (int)sizeof b - 20; i++) o += snprintf(b + o, sizeof b - o, " %llx", (unsigned long long)LD64(hp + 8 * i));
                        LOG("[heap] %llu s pool heap %llx (vt %llx):%s\n", (unsigned long long)(now / 1000),
                            (unsigned long long)hp, (unsigned long long)LD64(hp), b);
                    }
                }
            }
        }
    }
    last_ms = now;
}

// No amiibo Cooldown (GitHub #22): the server's check (main+0x2c9bb0) waits <minutes> * 60 s after the last use of
// each kind (the account's nfp_default_time / nfp_goblin_time), the minutes read through main+0x1150b40 (other amiibo)
// and main+0x1150b48 (Loot Goblin): kept at 0 while the cheat is on, so the time since the last use is always enough
static void amiibo_cooldown(void) {
    static bool logged;
    for (int i = 0; i < 2; i++) {
        uint64_t p = M64(0x1150b40 + 8 * i);
        if (p < MAIN || p >= MAIN + 0x2000000 || (p & 3)) continue;
        if (!logged) LOG("[d3mods] amiibo cooldown (%s): %u minutes -> 0\n", i ? "Loot Goblin" : "other amiibo",
                         *(volatile uint32_t *)(uintptr_t)p);
        *(volatile uint32_t *)(uintptr_t)p = 0;
    }
    logged = true;
}

// Save before quitting (GitHub #43: "the Blacksmith and the Mystic are back at level 1 every time"). The game saves the
// account (artisans, stash), profile and hero when the hero enters a new area and when the player quits to the main
// menu - not on a timer: closing the window (or PC Settings' Quit to Desktop / Restart Game) ended the game at once,
// and everything since the last new area was lost. Now the quit first asks the game for the save its own Quit makes
// (main+0x221570: main+0x4afb0(player, 0x40000) - the account, profile and hero, as a save job for its file-writer
// thread), on the game's main thread (d3_mods_pump), and waits (at most ~10 s) for that save to be committed.
// PC Settings' Quit to Title Screen too (runtime/ui/menu.mm, before the reboot).
enum { F_SAVE_PLAYER = 0x04afb0, F_PLAYER_BY_INDEX = 0x520360, SAVE_ON_QUIT = 0x40000 };
static _Atomic int g_quit_save;  // 1: asked (the window's thread), 2: done (the game's main thread)
static void quit_save_pump(Cpu *c) {
    // D3_TEST_QUIT_AT=<frame>: close the window then (hidden test runs have none to close). <frame>:restart: as the
    // settings menu's Restart Game (the new copy closes itself at its frame 1500)
    static long test_at = -1;
    if (test_at < 0) test_at = getenv("D3_TEST_QUIT_AT") ? atol(getenv("D3_TEST_QUIT_AT")) : 0;
    extern uint64_t renderer_present_count(void);
    if (test_at > 0 && (long)renderer_present_count() >= test_at) {
        test_at = 0;
        bool restart = strstr(getenv("D3_TEST_QUIT_AT"), ":restart") != NULL;
        LOG("[quit] test: %s\n", restart ? "Restart Game" : "closing the window");
        if (restart) {
            extern void rt_restart_on_quit(void);
            SDL_setenv_unsafe("D3_TEST_QUIT_AT", "1500", 1);
            rt_restart_on_quit();
        }
        SDL_Event q;
        SDL_zero(q);
        q.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&q);
    }
    if (atomic_load(&g_quit_save) != 1) return;
    static Cpu saved;
    saved = *c;
    for (uint32_t i = 0; i < 4; i++)  // (the local players; main+0x520360: the player with that index, or none)
        if (gcall3(c, F_PLAYER_BY_INDEX, i, 0, 0)) gcall3(c, F_SAVE_PLAYER, i, SAVE_ON_QUIT, 0);
    *c = saved;
    atomic_store(&g_quit_save, 2);
}
// pump: keep the window's events flowing while waiting (not from inside a window message: d3_save_before_shutdown)
static void save_before_quit(bool pump) {
    if (!game_is_d3() || getenv("D3_NO_QUIT_SAVE")) return;
    static _Atomic bool busy;
    if (atomic_exchange(&busy, true)) return;
    extern unsigned fs_save_commits(void);  // services/fs.c
    unsigned jobs0 = g_save_jobs, commits0 = fs_save_commits();
    uint64_t t0 = SDL_GetTicks();
    atomic_store(&g_quit_save, 1);
    while (atomic_load(&g_quit_save) != 2 && SDL_GetTicks() - t0 < 2000) { if (pump) SDL_PumpEvents(); SDL_Delay(5); }
    if (atomic_exchange(&g_quit_save, 0) != 2) {
        LOG("[quit] the game did not answer: quitting without saving\n");
        atomic_store(&busy, false);
        return;
    }
    unsigned jobs = g_save_jobs - jobs0;
    if (!jobs) { LOG("[quit] nothing to save (not in a game)\n"); atomic_store(&busy, false); return; }
    while (fs_save_commits() - commits0 < jobs && SDL_GetTicks() - t0 < 10000) { if (pump) SDL_PumpEvents(); SDL_Delay(5); }
    unsigned done = fs_save_commits() - commits0;
    LOG("[quit] saved the game first: %u of %u save%s written in %llu ms\n", done < jobs ? done : jobs, jobs,
        jobs == 1 ? "" : "s", (unsigned long long)(SDL_GetTicks() - t0));
    atomic_store(&busy, false);
}
void d3_save_before_quit(void) { save_before_quit(true); }
// Windows shutting down, restarting or signing out with the game open (polish pass): Windows sends the window
// WM_ENDSESSION and ends the process soon after it returns - the SDL quit event never got handled, so nothing since
// the last new area was saved. Called from inside that message (platform/windows.c plat_on_session_end).
void d3_save_before_shutdown(void) {
    if (!game_is_d3()) return;
    LOG("[quit] Windows is shutting down / signing out: saving the game first\n");
    save_before_quit(false);
}

// Autosave (polish pass; GitHub #47: a crash after 2 hours of farming lost the last 5-10 minutes). The game saves only
// when the hero enters a new area and on its own Quit, so a crash, a killed process or a power cut lost everything since
// the last new area - in one long bounty, Vision or rift level that can be a lot. Every D3_AUTOSAVE_MIN minutes of play
// (default 5, 0 = off) the save the game's own "save every player" makes (main+0x7ef90: main+0x4afb0(player, 0x20000)).
// Not 0x40000, the Quit's flag: after that one main+0x4b174 sets player+0xdd1c and the game makes no more saves.
enum { SAVE_AUTO = 0x20000 };
static void autosave_pump(Cpu *c) {
    static double every_ms = -1;
    if (every_ms < 0) every_ms = (getenv("D3_AUTOSAVE_MIN") ? atof(getenv("D3_AUTOSAVE_MIN")) : 5.0) * 60000.0;
    if (every_ms <= 0 || atomic_load(&g_quit_save)) return;
    static uint64_t last;
    uint64_t now = SDL_GetTicks();
    if (!last || (double)(now - last) < every_ms) { if (!last) last = now; return; }
    last = now;
    static Cpu saved;
    saved = *c;
    unsigned jobs0 = g_save_jobs, players = 0;
    for (uint32_t i = 0; i < 4; i++)
        if (gcall3(c, F_PLAYER_BY_INDEX, i, 0, 0)) { players++; gcall3(c, F_SAVE_PLAYER, i, SAVE_AUTO, 0); }
    *c = saved;
    if (players) LOG("[save] autosave: %u save%s queued (%llu ms)\n", g_save_jobs - jobs0, g_save_jobs - jobs0 == 1 ? "" : "s",
                     (unsigned long long)(SDL_GetTicks() - now));
}

// Camera zoom-out (GitHub #49; PC Settings > Video > Camera zoom-out, settings d3_zoom 100..140, live). From Diablo III
// Mobile's dm/host/hle_d3_zoom.c (GPL-2.0, same game build): the gameplay camera's place comes from the Observer assets,
// not code. Every frame the camera copies the asset's eye offset V0 (+0x30) and look-at offset V1 (+0x3c) relative to
// the hero (main+0x26c0f0). V0 = V1 + (V0_orig - V1) x k moves the camera back along its own line: same pitch, same
// framing, same FOV. consoleObserver 0x42d, consoleObserverRetro 0x42f, console_wide 0x433, console_wide_retro 0x434;
// scripted cameras and the PC observer 0x42c (the server's view radius) are left alone. Lookups are the game's own fast
// paths done as plain reads (GlobalSNOGet main+0x4e5f50, SNOGet main+0x6c4a40; NULL = not loaded yet). An asset that
// was reloaded (its V0 is no longer what we wrote) counts as the new original. About once a second, at once on a change.
enum { ZD_GOT_GLOBALS = 0x114a840, ZD_GLOBALS_SNO = 0x1100, ZD_GOT_MGR = 0x114cdf0, ZD_GOT_SNO_COUNT = 0x11572e8,
       ZD_GOT_SNO_INDEX = 0x11572f0, ZD_GLOBALSNOGET = 0x4e5f50, ZD_SNOGET = 0x6c4a40, ZD_COPY = 0x26c0f0 };
static const uint32_t k_zd_globalsnoget[8] = {0x3100041f, 0x540000e0, 0xb0006328, 0xf9442108, 0xf9488108, 0xf9400108, 0x8b20d108, 0xb9400900};
static const uint32_t k_zd_snoget[17] = {0xf0005488, 0xf9417508, 0xb9400108, 0x6b01011f, 0x540001c9, 0xf0005488, 0xf9417908, 0xf9400108,
    0xb8615908, 0x3100051f, 0x54000100, 0xf9401009, 0xf9409129, 0x92404508, 0xab081128, 0x54000060, 0xf9400500};
static const uint32_t k_zd_copy[16] = {0xb9401408, 0xb9004668, 0xb9401c08, 0xb9004e68, 0xb9401808, 0xb9005268, 0xb9403008, 0xb9005668,
    0xb9403408, 0xb9005a68, 0xb9403808, 0xb9005e68, 0xb9403c08, 0xb9006268, 0xb9404008, 0xb9006668};  // main+0x26c124..: the asset's +0x14..+0x40
static const struct { uint32_t id; const char *name; } k_zd_obs[] = {
    {0x42d, "consoleObserver"}, {0x42f, "consoleObserverRetro"}, {0x433, "console_wide"}, {0x434, "console_wide_retro"}};
enum { ZD_NOBS = sizeof k_zd_obs / sizeof k_zd_obs[0] };
static struct { uint8_t *data; float v0[3], dist, last[3]; int have, logged; } g_zd[ZD_NOBS];

static uint64_t zd_r64(uint64_t a) { return a ? *(const volatile uint64_t *)(uintptr_t)a : 0; }
static uint32_t zd_sno(uint32_t id) {
    uint64_t g = zd_r64(MAIN + ZD_GOT_GLOBALS), q = g ? zd_r64(g + ZD_GLOBALS_SNO) : 0, t = q ? zd_r64(q) : 0;
    return t ? *(const volatile uint32_t *)(uintptr_t)(t + (uint64_t)id * 16 + 8) : 0;
}
static uint8_t *zd_data(uint32_t sno) {
    if (!sno || sno == 0xffffffffu) return NULL;
    uint64_t cntp = zd_r64(MAIN + ZD_GOT_SNO_COUNT), idxp = zd_r64(MAIN + ZD_GOT_SNO_INDEX), mgrp = zd_r64(MAIN + ZD_GOT_MGR);
    uint64_t mgr = mgrp ? zd_r64(mgrp) : 0;
    if (!cntp || !idxp || !mgr || sno >= *(const volatile uint32_t *)(uintptr_t)cntp) return NULL;
    uint64_t arr = zd_r64(idxp);
    if (!arr) return NULL;
    uint32_t i = ((const volatile uint32_t *)(uintptr_t)arr)[sno];
    if (i == 0xffffffffu) return NULL;
    uint64_t t = zd_r64(mgr + 0x20), tab = t ? zd_r64(t + 0x120) : 0;
    if (!tab) return NULL;
    uint8_t *d = (uint8_t *)(uintptr_t)zd_r64(tab + (uint64_t)(i & 0x3ffff) * 16 + 8);
    return d && *(const volatile uint32_t *)d == sno ? d : NULL;
}
static void zoom_pump(void) {
    static int state;  // 0 not checked, 1 ok, -1 not this build
    static unsigned polls;
    static int applied = 100;
    if (state < 0) return;
    if (!state) {
        if (memcmp((const void *)(uintptr_t)(MAIN + ZD_GLOBALSNOGET), k_zd_globalsnoget, sizeof k_zd_globalsnoget) ||
            memcmp((const void *)(uintptr_t)(MAIN + ZD_SNOGET), k_zd_snoget, sizeof k_zd_snoget) ||
            memcmp((const void *)(uintptr_t)(MAIN + ZD_COPY + 0x34), k_zd_copy, sizeof k_zd_copy)) {
            LOG("[d3zoom] the game's camera lookups are not where they were expected: Camera zoom-out not available\n");
            state = -1;
            return;
        }
        state = 1;
    }
    int pct = g_settings.d3_zoom < 100 ? 100 : g_settings.d3_zoom > 140 ? 140 : g_settings.d3_zoom;
    if (pct == applied && ++polls % 60) return;
    if (pct != applied) LOG("[d3zoom] camera zoom-out %d%%\n", pct);
    applied = pct;
    if (pct == 100) {  // (never changed: the assets stay untouched)
        int any = 0;
        for (int n = 0; n < ZD_NOBS; n++) any |= g_zd[n].have;
        if (!any) return;
    }
    const float k = (float)pct / 100.0f;
    for (int n = 0; n < ZD_NOBS; n++) {
        uint32_t sno = zd_sno(k_zd_obs[n].id);
        uint8_t *d = zd_data(sno);
        if (!d) continue;
        float *v0 = (float *)(d + 0x30), *v1 = (float *)(d + 0x3c), *dist = (float *)(d + 0x2c);
        if (d != g_zd[n].data || !g_zd[n].have || memcmp(v0, g_zd[n].last, sizeof g_zd[n].last)) {  // first seen / reloaded
            float dx = v0[0] - v1[0], dy = v0[1] - v1[1], dz = v0[2] - v1[2], len2 = dx * dx + dy * dy + dz * dz;
            if (!(len2 > 100.0f && len2 < 4000000.0f)) {
                if (!g_zd[n].logged++) LOG("[d3zoom] observer %#x %s: eye offset not plausible, left alone\n", k_zd_obs[n].id, k_zd_obs[n].name);
                continue;
            }
            g_zd[n].data = d, g_zd[n].have = 1, g_zd[n].dist = *dist;
            memcpy(g_zd[n].v0, v0, sizeof g_zd[n].v0);
            if (!g_zd[n].logged++)
                LOG("[d3zoom] observer %#x %s: eye (%.2f, %.2f, %.2f) look-at (%.2f, %.2f, %.2f) distance %.1f\n", k_zd_obs[n].id,
                    k_zd_obs[n].name, v0[0], v0[1], v0[2], v1[0], v1[1], v1[2], *dist);
        }
        for (int i = 0; i < 3; i++) v0[i] = v1[i] + (g_zd[n].v0[i] - v1[i]) * k;
        *dist = g_zd[n].dist * k;
        memcpy(g_zd[n].last, v0, sizeof g_zd[n].last);
    }
}

void d3_mods_pump(Cpu *c) {
    init();
    quit_save_pump(c);
    autosave_pump(c);
    zoom_pump();
    d3_mem_watch();
    if (g_cheats & D3C_AMIIBO) amiibo_cooldown();
    if (!g_season && !g_buffs && !g_cr) return;
    static int state;  // 0 not checked yet, 1 ok, -1 refused
    static unsigned polls;
    if (state < 0) return;
    if (state == 0) {
        if (++polls < 30) return;  // (the game's static constructors build the XVars early; a moment after the first polls)
        bool ok = M32(F_BOOL_SET) == 0xf81d0ff5u && M32(F_U32_SET) == 0xf81d0ff5u;
        if (ok && g_season)
            ok = xvar_ok(V_SEASON_NUM, GOT_VT_U32, "Num") && xvar_ok(V_SEASON_STATE, GOT_VT_U32, "State") &&
                 xvar_ok(V_SEASON_OVR, GOT_VT_BOOL, "OverrideEnabled");
        for (int i = 0; ok && i < D3_BUFF_COUNT; i++)
            if (g_buffs >> i & 1) ok = xvar_ok(k_buffs[i].var, GOT_VT_BOOL, k_buffs[i].name);
        if (ok && g_buffs)
            ok = xvar_ok(V_EV_ENABLED, GOT_VT_BOOL, "CommunityEventEnabled") &&
                 xvar_ok(V_EV_SEASONONLY, GOT_VT_BOOL, "CommunityEventSeasonOnly");
        if (ok && g_cr) ok = M64(GOT_CR_ENABLED) == MAIN + V_CR_ENABLED && xvar_ok(V_CR_ENABLED, GOT_VT_BOOL, "ChallengeRiftEnabled");
        if (!ok) {
            if (polls < 600) return;  // (try for ~10 s)
            LOG("[d3mods] the game's season XVars are not where they were expected: season / buffs off\n");
            state = -1;
            return;
        }
        state = 1, polls = 0;
        LOG("[d3mods] XVars found: season %d, buffs %#x, Challenge Rift %d on\n", g_season, g_buffs, g_cr);
    } else if (++polls % 300) {
        return;  // (~5 s at 60 polls a second)
    }
    if (g_cr) set_bool(c, V_CR_ENABLED, 1);  // (d3hack PatchBase: XVarBool_Set(&g_varChallengeRiftEnabled, true, 3))
    if (g_season) {
        set_u32(c, V_SEASON_NUM, (uint32_t)g_season);
        set_u32(c, V_SEASON_STATE, 1);  // (in progress)
        set_bool(c, V_SEASON_OVR, 1);
    }
    if (g_buffs) {
        bool community = false;
        for (int i = 0; i < D3_BUFF_COUNT; i++)
            if (g_buffs >> i & 1) {
                set_bool(c, k_buffs[i].var, 1);
                community |= k_buffs[i].community != 0;
                if (!strcmp(k_buffs[i].key, "eggworld")) M32(V_EGG_FLAG) = 1;
            }
        if (community) {
            volatile int64_t *t0 = (volatile int64_t *)(uintptr_t)(MAIN + V_BUFF_START);
            volatile int64_t *t1 = (volatile int64_t *)(uintptr_t)(MAIN + V_BUFF_END);
            if (!*t0 || !*t1 || *t1 <= *t0) *t0 = 1, *t1 = INT64_MAX;  // (the buff window, unset offline: always)
            set_bool(c, V_EV_SEASONONLY, 0);
            set_bool(c, V_EV_ENABLED, 1);
        }
    }
}
