// User settings (larecomp.ini next to the executable's working directory), edited from the in-game menu.
#pragma once
#include "cosmetic_colour.h"
#include <stdbool.h>

enum { ASPECT_UNLOCKED = 0, ASPECT_ORIGINAL = 1 };
enum { RES_MATCH = 0, /* 1..8 = 1x..8x */ RES_DYNAMIC = 9, RES_Q75 = 10, RES_Q25 = 11, RES_Q50 = 12,
       RES_P720 = 13, RES_P1440 = 14 };  // (Diablo III menu: 720p / 1080p (1x) / 1440p / 4K (2x))
// (11 was 67% of the display: larecomp.ini "67%" now loads as RES_Q75)
enum { UPSCALE_BILINEAR = 0, UPSCALE_METALFX = 1 /* macOS */, UPSCALE_FSR1 = 2 /* Windows: AMD FSR 1 */ };
#ifdef __APPLE__
#define UPSCALE_SHARP UPSCALE_METALFX  // each OS's non-bilinear upscaler (the default)
#else
#define UPSCALE_SHARP UPSCALE_FSR1
#endif
enum { AA_OFF = 0, AA_SMAA = 1 };
enum { PROMPTS_AUTO = 0, PROMPTS_NINTENDO = 1, PROMPTS_XBOX = 2, PROMPTS_PLAYSTATION = 3, PROMPTS_KEYBOARD = 4 };
// Which face button confirms in our own menus (runtime/ui/pad_nav.mm); the game's input is never affected
enum { MENU_CONFIRM_GAME = 0, MENU_CONFIRM_CONTROLLER = 1 };
enum { DISPLAY_WINDOWED = 0, DISPLAY_BORDERLESS = 1, DISPLAY_EXCLUSIVE = 2 };
enum { TIMER_POS_LEFT = 0, TIMER_POS_RIGHT = 1 };  // the run timer's corner (bottom left / right)
enum { CHAOS_LETTERS_OFF = 0, CHAOS_LETTERS_EXPLORED = 1, CHAOS_LETTERS_MAP = 2 /* explored, all with the Map */ };
// System language served to the game (runtime/services/am.c GetDesiredLanguage, services/hid_set.c GetLanguageCode):
// the game picks its text language from it, as it would from the Switch's own system setting. LANG_AUTO follows the
// host locale ($LC_ALL / $LC_MESSAGES / $LANG); the rest are the codes of the languages the game has text for.
enum { LANG_AUTO = 0, N_LANGUAGES = 12 };
extern const char *const g_language_codes[N_LANGUAGES];  // what the game is told: "ja", "en-US", "es", ...
extern const char *const g_language_names[N_LANGUAGES];  // for the menu ("Auto", "Japanese", ..., "Spanish")

typedef struct {
    int aspect;          // ASPECT_*: unlocked = fill the window (wider/taller views), original = 16:9 with bars
    bool fullscreen;     // (display_mode != DISPLAY_WINDOWED, kept for the code that only asks "full screen?")
    int display_mode;    // DISPLAY_*: windowed, borderless (full screen at the desktop's mode), exclusive full screen
    int res_mode;        // RES_MATCH, 1..4 (N x the Switch's 1080p), RES_DYNAMIC, RES_Q75/50/25 (share of the display)
    bool res_auto;       // never chosen: the default for this GPU (settings_resolve_defaults); saved as "auto"
    int upscaler;        // UPSCALE_*: how a lower internal resolution reaches the window (MetalFX: macOS, FSR 1: Windows)
    bool upscaler_auto;  // never chosen: the default for this GPU (settings_resolve_defaults); saved as "auto"
    int antialias;       // AA_*: anti-aliasing of the game image before it is scaled to the window
    int sharpen;         // 0 off .. 10 strongest: AMD RCAS on the final game image (Diablo III, the tester 2026-11-14)
    int game_fxaa;       // Diablo III: the game's own FXAA pass (1 on, 0 off: crisper; exec.c)
    int frame_rate;      // Diablo III: frames a second the present paces to (60 / 120 / 240; nvn/objects.c)
    int hd_textures;     // Diablo III: upscaled replacements from the hdtex folder (runtime/nvn/vulkan/textures.c)
    int d3_zoom;         // Diablo III: camera zoom-out in percent, 100..140 (100 = the Switch's; hle/d3_mods.c zoom_pump, GitHub #49)
    int gtao;            // Diablo III: ambient occlusion added over the world (0 off, 1 low, 2 high; nvn/vulkan/exec.c gtao_*)
    float volume;        // master volume, 1 = 100%
    float music_volume;  // (Diablo III) the game's Music channel group, 1 = its own level (hle/d3_volume.c)
#define D3_MUSIC_BASE 3.0f  // (Diablo III) "Extra Music Volume" 100% = the Music group at 3x (the tester's pick: 2x on 2026-11-15,
                            // then 150% of that on 2026-11-16)
    float effects_volume;  // (Diablo III) its sound effects, 1 = 60% of the game's own (with the output at 150%)
    bool reverb;         // room reverb effect
    bool movie_audio;
    int sound_mono;      // 0 stereo, 1 mono (both speakers the same; the tester 2026-11-15)
    int d3_season;       // (Diablo III mods, hle/d3_mods.c) offline season: 0 off, 14..40
    unsigned d3_buffs;   // season buffs / events: bit mask (bit 31: the season's own theme)
    unsigned d3_cheats;  // cheats: bit mask (D3C_*)
    int d3_loot;         // legendary drops: D3L_* (0 = the game's own)
    int d3_move, d3_atk; // movement / attack speed in percent (100 = the game's own)
    int d3_xp, d3_gold;  // experience / gold multipliers (1 = the game's own; GitHub #22)
    int d3_mats;         // crafting materials multiplier (1 = the game's own; GitHub #26)
    int d3_amiibo;       // the virtual amiibo the amiibo Portal reads: 0 none, 1 Loot Goblin, 2 another amiibo (GitHub #22)
    int d3_stash;        // stash size in slots the cheat raises it to (0 = off; the game's own buys go 60..350; GitHub #22)
    bool show_fps;
    bool dpad_move;      // the d-pad (and arrow keys) move Link like the stick
    bool key_stick_smooth;  // keyboard sticks turn smoothly instead of jumping (runtime/hle/input.c key_stick_*)
    int voice_language;     // Diablo III voice language: 0 Auto (an installed voice pack), else the game's locale index (hle/d3_voice.c)
    bool key_wheel_steps;   // stick keys step slot by slot through the inventory's equipment wheels (input.c d3_wheel_*)
    bool rumble;         // controller vibration from the game (runtime/hle/input.c)
    int rumble_strength; // its intensity, percent (25 / 50 / 75 / 100)
    bool controller_light; // the controller's light bar shows Link's health (runtime/led.h, hle/input.c)
    bool bg_input;       // controllers keep working while the window isn't in front (SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS)
    bool move_360;       // analog movement in any direction (the game snaps the stick to 8): runtime/hle/qol.c
    bool blur_removal;   // no tilt-shift blur at the top / bottom of the screen
    bool hide_hero_icon; // no Hero Mode icon on the HUD
    bool mirror_mode;    // the world mirrored left to right (Gameplay tab): renderers + runtime/hle/input.c
    int language;        // LANG_AUTO or an index into g_language_codes: the game's text language
    int prompts;         // PROMPTS_*: button glyphs (auto = follow the controller SDL reports): runtime/nvn/texpatch.c
    int menu_confirm;    // MENU_CONFIRM_*: game layout (right confirms, bottom goes back) or the controller's convention
    bool inv_keys;       // randomizer: show every dungeon's keys on the pause menu's Items page
    bool tracker;        // randomizer: check tracker on the pause menu's Map page
    int tracker_filters; // its filter bar (runtime/ui/tracker_overlay.mm bits), -1 = the defaults; no menu row
    int chaos_letters;   // CHAOS_LETTERS_*: room-shuffle doorway letters on the dungeon map
    bool aspect_asked;   // the start screen's one-time "authentic 16:9 or unlocked?" question was answered
    bool menu_tip_seen;  // the start screen's one-time "how to open the menu" note was shown (first PLAY ever)
    bool onedrive_kept;  // the start screen's OneDrive warning (Windows) was answered with Keep here
    // cheats (runtime/ui/cheats.mm), applied every frame while a save is loaded
    bool cheat_hearts;   // health kept full
    bool cheat_ammo;     // bombs / arrows / magic powder kept full (for the bags Link owns)
    bool cheat_rupees;   // rupees kept at 9999
    bool cheat_hookshot; // hookshot latches onto any surface (Gameplay tab; runtime/hle/hookshot.c; seeds made with it: always)
    bool no_buff_drops;  // no Guardian Acorns / Pieces of Power (Gameplay tab; runtime/hle/qol.c; seeds made with it: always)
    // difficulty (runtime/ui/difficulty.mm)
    float diff_damage;   // damage taken multiplier (1 = normal)
    float walk_speed;    // Link's walking speed multiplier (1 = normal; Gameplay tab, runtime/hle/qol.c)
    bool walk_speed_dungeons;  // walk speed also indoors: houses, caves, dungeons (Gameplay tab, under Walk speed)
    bool diff_ohko;      // any hit kills
    bool diff_hero;      // Hero Mode flag forced on in the loaded save (2x damage, no recovery hearts)
    // cosmetics (Cosmetics tab, runtime/ui/menu.mm), live, never part of a seed: colour rows of the shared palette
    // (runtime/cosmetic_colour.h; Default = the game's own, for the tunic also the seed's)
    CosColour tunic, hearts;  // runtime/nvn/texpatch.c (tunic map, heart tints)
    CosColour hair, shield;   // runtime/nvn/recolour_link.c
    CosColour skin;           // runtime/nvn/texpatch.c skin_apply
    CosColour leaves, grass;  // the overworld's foliage, runtime/nvn/recolour_seasons.c
    CosColour sand;           // the beaches, the desert, the sandy south (recolour_seasons.c)
    int enemy_colours;        // 0 Off, 1 Random per seed, 2 Random every load (runtime/nvn/recolour_enemies.c)
    int screen_filter;        // 0 Off, 1 Game Boy, 2 Game Boy Color, 3 Grayscale (runtime/nvn/screen_filter.h)
    // speedrun (Gameplay tab; runtime/hle/run_timer.c, runtime/livesplit.c)
    bool timer;            // the in-game run timer in the corner (game time: level loads don't count)
    int timer_pos;         // TIMER_POS_*: which bottom corner it sits in
    bool livesplit;        // drive LiveSplit (its Server component) over TCP: start, splits, game time
    char livesplit_host[64];  // host:port of the LiveSplit Server ("localhost:16834")
    char rando_seed[128];  // active randomizer seed (rando/<name>/), empty = vanilla
    char player_name[33];  // the player's name in the game (its user profile nickname, services/acc.c); empty = the PC's user name
    char rando_options[48];  // the Randomizer tab's New seed options: a seed ID without its random part (empty = defaults)
} Settings;


enum { N_ENEMY_COLOUR_MODES = 3, N_SCREEN_FILTERS = 4 };
extern const char *const g_screen_filters[N_SCREEN_FILTERS];  // (the menu's names)
extern const char *const g_enemy_colour_modes[N_ENEMY_COLOUR_MODES];  // (the menu's names)

extern Settings g_settings;

void settings_load(void);
void settings_save(void);
// At device init: the defaults that depend on the GPU. integrated (Vulkan: an integrated GPU; never on macOS): plain
// bilinear upscaling instead of the sharp upscaler, whose pass at the window's size costs as much as the game's frame
// there (UHD 770: FSR 1 + SMAA 8 ms of GPU per frame at 1080p, 20 ms at 4K), and Dynamic resolution instead of Match
// display. A player's own choice is kept. Anti-aliasing is off by default everywhere. LARECOMP_INTEGRATED=0/1 (test):
// treat the GPU as dedicated / integrated.
void settings_resolve_defaults(bool integrated);
// (Diablo III, the tester 2026-11-15) the image settings the Video tab no longer shows, fixed at what looked best at 6K / 8K:
// AMD FSR 1, sharpening 10, SMAA, the game's own blur off; frame rate at most 120. Called once the game is known and
// again when the GPU is (whichever comes last wins nothing: the same values). No-op for other games.
void settings_apply_game_fixed(void);
extern int g_default_upscaler;  // UPSCALE_*: what the menu shows as the default
extern int g_default_res_mode;  // RES_*: likewise
// An integrated GPU (as settings_resolve_defaults was told): the fixed 1x renders 1280x720 there, what the game itself
// picked on such a GPU (runtime/nvn/output_scale.c)
extern bool g_gpu_integrated;
extern int g_gpu_vram_mb;  // (the graphics card's own memory, set before settings_resolve_defaults; 0: unknown)
// The language code to serve the game ("es", "en-US", ...): the setting, or the host locale for LANG_AUTO
const char *settings_language(void);
// That code's name for the menu ("Spanish")
const char *settings_language_name(void);
