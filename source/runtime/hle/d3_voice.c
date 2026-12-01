// Diablo III voice packs just work (GitHub #35; the tester 2026-12-01: "cant you just fix this so that it WORKS?").
//
// The Switch version takes its voice language from one line of its settings file, prefs.dat:
// `SelectedAudioLocale "2"`. The number is an index into the game's locale table (built at main+0xa4b960, names at
// 0x7001a63cec + 0x0c, 16 bytes each): 0 Invalid, 1 Global, 2 enUS, 3 enGB, 4 enSG, 5 esES, 6 esMX, 7 frFR, 8 itIT,
// 9 deDE, 10 koKR, 11 ptBR, 12 ruRU, 13 zhCN, 14 zhTW, 15 trTR, 16 plPL, 17 ptPT, 18 jpJP, 19 ztCN (GitHub #36: only
// 0-14 were known, so the Japanese pack was never seen). The game writes "2" (enUS, the voices in the base game) and its
// menus never offer to change it, so an installed voice pack was never used.
//
// A voice pack (setup unpacks it to <data folder>\dlc\<add-on id>\romfs.bin) holds <locale>_<part>.cpk files at its
// root (UK English: enGB_Act1.cpk ...). So: the packs' locales are read from their file tables, and whenever the game
// reads prefs.dat its SelectedAudioLocale value is rewritten in the read data (services/fs.c) to
//  - Audio > "Voice language" (g_settings.voice_language: 0 Auto, else a locale index) when that language is
//    available (enUS always; others when their pack is installed),
//  - else (Auto, or a language with no pack) the first installed pack's language, or enUS when there is none.
// The file is read by offset, so the text keeps its length: when the number's length changes (e.g. "2" -> "10"), a
// float value elsewhere in the file gets one trailing zero more or less ("1.000000" -> "1.00000"), which reads the same.
// Applies from the game's next start (it reads the file once, at start). D3_VOICE_OFF=1: the file as it is.
#include <dirent.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../hle.h"
#include "../paths.h"
#include "../settings.h"

extern bool game_is_d3(void);

#define D3_LOCALES 20
static const char *const g_codes[D3_LOCALES] = {"", "", "enUS", "enGB", "enSG", "esES", "esMX", "frFR", "itIT",
                                                "deDE", "koKR", "ptBR", "ruRU", "zhCN", "zhTW", "trTR", "plPL",
                                                "ptPT", "jpJP", "ztCN"};
static const char *const g_names[D3_LOCALES] = {"", "", "English (US)", "English (UK)", "English (Singapore)",
                                                "Spanish (Spain)", "Spanish (Latin America)", "French", "Italian",
                                                "German", "Korean", "Portuguese (Brazil)", "Russian",
                                                "Chinese (Simplified)", "Chinese (Traditional)", "Turkish", "Polish",
                                                "Portuguese (Portugal)", "Japanese", "Chinese (ztCN)"};

static int g_pack_n = -1, g_packs[16];  // installed packs' locales, in folder order

#ifdef _WIN32
#define seek64(f, o) _fseeki64(f, o, SEEK_SET)
#else
#define seek64(f, o) fseeko(f, (off_t)(o), SEEK_SET)
#endif
static uint64_t rd64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

// a RomFS image's language: the <locale> of its root <locale>_*.cpk files (0: none found)
static int romfs_locale(const char *path, char unknown[5]) {  // (unknown: the first <xxXX>_*.cpk code not in the table)
    unknown[0] = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t h[0x50];
    int loc = 0;
    if (fread(h, 1, sizeof h, f) == sizeof h && rd64(h) == 0x50) {
        uint64_t mo = rd64(h + 0x38), ms = rd64(h + 0x40);
        uint8_t *m = ms && ms < (1u << 24) ? malloc(ms) : NULL;
        if (m && !seek64(f, (long long)mo) && fread(m, 1, ms, f) == ms) {
            for (uint64_t o = 0; o + 0x20 <= ms && !loc;) {
                uint32_t nl = rd32(m + o + 0x1c);
                if (o + 0x20 + nl > ms) break;
                const char *nm = (const char *)m + o + 0x20;
                if (nl > 9 && nm[4] == '_' && !memcmp(nm + nl - 4, ".cpk", 4)) {
                    for (int i = 2; i < D3_LOCALES; i++)
                        if (!memcmp(nm, g_codes[i], 4)) { loc = i; break; }
                    if (!loc && !unknown[0]) memcpy(unknown, nm, 4), unknown[4] = 0;
                }
                o += 0x20 + ((nl + 3) & ~3u);
            }
        }
        free(m);
    }
    fclose(f);
    return loc;
}

static void scan_packs(void) {
    if (g_pack_n >= 0) return;
    g_pack_n = 0;
    if (!game_is_d3() || getenv("D3_NO_DLC")) return;
    char dir[1200];
    snprintf(dir, sizeof dir, "%s/dlc", rt_data_root());
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d)) && g_pack_n < 16) {
        if (strlen(e->d_name) != 16 || strspn(e->d_name, "0123456789abcdefABCDEF") != 16) continue;
        char img[1500];
        snprintf(img, sizeof img, "%s/%s/romfs.bin", dir, e->d_name);
        char unknown[5];
        int loc = romfs_locale(img, unknown);
        if (loc > 2) {
            g_packs[g_pack_n++] = loc;
            LOG("[voice] voice pack %s: %s (%s)\n", e->d_name, g_names[loc], g_codes[loc]);
        } else if (unknown[0]) {
            LOG("[voice] DLC %s: voices for a language this version doesn't know (\"%s\"): not used\n", e->d_name, unknown);
        }
    }
    if (d) closedir(d);
}

static bool pack_has(int loc) {
    for (int i = 0; i < g_pack_n; i++)
        if (g_packs[i] == loc) return true;
    return false;
}

// the voice language the game gets: a locale index (2 enUS ...)
int d3_voice_locale(void) {
    scan_packs();
    int s = g_settings.voice_language;
    if (s == 2 || (s > 2 && s < D3_LOCALES && pack_has(s))) return s;
    return g_pack_n ? g_packs[0] : 2;
}

// for the Audio tab: the installed packs' languages ("" when none)
const char *d3_voice_packs_text(void) {
    static char buf[256];
    scan_packs();
    buf[0] = 0;
    for (int i = 0; i < g_pack_n; i++)
        snprintf(buf + strlen(buf), sizeof buf - strlen(buf), "%s%s", i ? ", " : "", g_names[g_packs[i]]);
    return buf;
}

// `Key "<digits>.<digits>"` value at the start of a line in [p, end) with at least `zeros` trailing zeros (and one
// digit left after the point); returns the closing quote's position, or NULL
static char *float_value_end(char *p, char *end, int zeros) {
    for (char *s = p; s < end; s++) {
        if (s != p && s[-1] != '\n') continue;
        char *q = memchr(s, '"', (size_t)(end - s));
        char *nl = memchr(s, '\n', (size_t)(end - s));
        if (!q || (nl && q > nl)) continue;
        char *v = q + 1, *c = v;
        if (c < end && *c == '-') c++;
        char *dig = c;
        while (c < end && *c >= '0' && *c <= '9') c++;
        if (c == dig || c >= end || *c != '.') continue;
        char *fr = ++c;
        while (c < end && *c >= '0' && *c <= '9') c++;
        if (c >= end || *c != '"' || c - fr < 2) continue;
        int z = 0;
        for (char *t = c - 1; t > fr && *t == '0'; t--) z++;  // (keeps at least one digit after the point)
        if (z >= zeros) return c;
    }
    return NULL;
}

void d3_voice_prefs_read(const char *path, uint64_t addr, int64_t off, int64_t size, bool whole) {
    if (!game_is_d3() || size <= 0 || getenv("D3_VOICE_OFF")) return;
    size_t pl = strlen(path);
    if (pl < 9 || strcmp(path + pl - 9, "prefs.dat")) return;
    char *p = (char *)(uintptr_t)addr, *end = p + size;
    static const char key[] = "SelectedAudioLocale \"";
    const size_t kl = sizeof key - 1;
    char *val = NULL;
    for (char *s = p; s + kl < end; s++)
        if ((s == p || s[-1] == '\n') && !memcmp(s, key, kl)) { val = s + kl; break; }
    if (!val) return;
    char *ve = val;
    while (ve < end && *ve >= '0' && *ve <= '9') ve++;
    if (ve >= end || *ve != '"' || ve == val || ve - val > 3) return;
    int cur = atoi(val), want = d3_voice_locale();
    if (cur == want) {
        LOG("[voice] voice language %s (%s), as in prefs.dat\n", want < D3_LOCALES ? g_names[want] : "?", g_codes[want]);
        return;
    }
    char num[8];
    int nl = snprintf(num, sizeof num, "%d", want), ol = (int)(ve - val), d = nl - ol;
    if (d && (!whole || off)) {
        LOG("[voice] prefs.dat read in parts: voice language left at %d\n", cur);
        return;
    }
    // the new text in a copy: the value, and (length change) one float's trailing zeros the other way
    char *n = malloc((size_t)size + 8);
    if (!n) return;
    if (!d) {
        memcpy(val, num, (size_t)nl);
    } else {
        char *fe = float_value_end(p, end, d > 0 ? d : 0);
        if (!fe) {
            LOG("[voice] no room in prefs.dat for voice language %d: left at %d\n", want, cur);
            free(n);
            return;
        }
        // build: [p, val) num [ve, end) with the float at fe shortened by d (d > 0) or lengthened by -d zeros
        char *o = n;
        for (char *s = p; s < end;) {
            if (s == val) { memcpy(o, num, (size_t)nl); o += nl; s = ve; continue; }
            if (s == fe) {
                if (d > 0) o -= d;                          // (drop d trailing zeros already copied)
                else for (int i = 0; i < -d; i++) *o++ = '0';  // (add zeros before the closing quote)
            }
            *o++ = *s++;
        }
        if (o - n != size) {
            LOG("[voice] prefs.dat rewrite came out %lld bytes (not %lld): left at %d\n", (long long)(o - n), (long long)size, cur);
            free(n);
            return;
        }
        memcpy(p, n, (size_t)size);
    }
    free(n);
    LOG("[voice] voice language %s (%s): SelectedAudioLocale %d -> %d (Voice language: %s)\n", g_names[want],
        g_codes[want], cur, want, g_settings.voice_language ? g_names[g_settings.voice_language < D3_LOCALES ? g_settings.voice_language : 2] : "Auto");
}
