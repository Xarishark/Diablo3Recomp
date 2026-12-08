# Diablo III: Eternal Collection - Switch static recompilation (PC)

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

A native PC port of the Nintendo Switch version of **Diablo III: Eternal Collection** (2.7.7). The game's ARM64 code is
translated ahead of time into C and compiled into a native program; the parts of the Switch it needs - its system
services, the NVN graphics API, audio output, controllers, saves - are reimplemented on the PC. Graphics run on
**Vulkan**; input, audio and windows on **SDL3**. Nothing is emulated at run time.

**No game files are or will be included.** The game is built from the player's own legally dumped copy on their own
machine.

**Save editor included:** each release also has **D3 Studio Recomp**, a save editor for this recomp and for Switch saves
(swap gear, find any item, transmog, sockets and gems, gold, paragon, stash space). Download
**D3StudioRecomp_v*.zip** from the [Releases](https://github.com/retrogameworld/Diablo3Recomp/releases) page; details in
[Save editor](#save-editor-d3-studio-recomp) below. Based on [D3StudioFork](https://github.com/god-jester/D3StudioFork) by jester.

## Screenshots

<p align="center">
<img src="docs/images/main_menu.jpg" alt="Main menu" width="49%"> <img src="docs/images/overlook_road.jpg" alt="Overlook Road" width="49%">
</p>

The save editor that comes with each release (see [Save editor](#save-editor-d3-studio-recomp) below):

![D3 Studio Recomp save editor](docs/images/save_editor.png)

## What's new in v1.3.27 (2026-12-05)
- New: the D3 Studio Recomp save editor, an extra download on the release page (based on jester's D3StudioFork).
- New: a bonus save (11 level-70 heroes) on the release page, and how to bring your Switch save over: see [Saves](#saves).
- Challenge and Reward popups show their picture and text again with Fast Gem Upgrades on. (#50)
- New: PC Settings > Video > Camera zoom-out (100-140%) shows more around the hero. (#49)
- (v1.3.26) Everything below.

### v1.3.26 (2026-12-04)
- Memory no longer climbs during long sessions (about 1 GB per half hour of rifts before). (#47)
- Autosave every 5 minutes, so a crash or power cut loses only a few minutes. (#47)
- Shutting down or restarting Windows with the game open saves first.
- PC Settings changes are kept when the game is closed with the menu open; larecomp.ini can't be left empty by a crash.
- (v1.3.25) Everything below.

### v1.3.25 (2026-12-04)
- Fixed a crash when the PC's memory runs out after a long session; the log now records memory use. (#47)
- (v1.3.24) Everything below.

### v1.3.24 (2026-12-04)
- New: PC Settings > Video > Ambient Occlusion (Off / Low / High): soft shadows in corners and under walls (GTAO from SanctuaryPort). (#40)
- (v1.3.23) Everything below.

### v1.3.23 (2026-12-04)
- amiibo Portal item: no new copy at every start when yours is in the stash. (#46)
- (v1.3.22) Everything below.

### v1.3.22 (2026-12-03)
- Mods: Transmog Ethereal Items works now (ethereal weapons list looks at the Mystic). (#40)
- Skills page: the skill ring names the same buttons as the HUD (a skill on RB no longer shows "LT"). (#44)
- The first start after updating builds the changed part of the game code (quick).
- (v1.3.21) Everything below.

### v1.3.21 (2026-12-03)
- Linux / Proton with an Intel GPU: same graphics setup as Intel on Windows (white patches over the ground). (#37)
- (v1.3.20) Everything below.

### v1.3.20 (2026-12-03)
- Closing the game (window, Quit to Desktop, Restart Game) saves first: no more lost artisan training. (#43)
- Linux / Proton: the game code build no longer fails with "manifest_create Unexpected". (#37)
- The first start after updating builds the changed part of the game code (quick).
- (v1.3.19) Everything below.

### v1.3.19 (2026-12-03)
- Mods: Transmog Any Hand Look (a shield can look like a sword) and Transmog Ethereal Items. (#40)
- Mods: Unlock All Cosmetics also learns every transmog look.
- The first start after updating builds the changed part of the game code (quick).
- (v1.3.18) Everything below.

### v1.3.18 (2026-12-03)
- Mods: Fast Gem Upgrades no longer leaves the skill buttons' letters dark after a skill change. (#41)
- (v1.3.17) Everything below.

### v1.3.17 (2026-12-02)
- PC Settings > Quit: "Quit to Desktop" is second again and "Restart Game" last (quitting started the game again). (#39)
- (v1.3.16) Everything below.

### v1.3.16 (2026-12-02)
- Every hero gets the amiibo Portal item if it had none (needed for the Loot Goblin portal to The Vault). (#38)
- No game code rebuild: updating is quick.
- (v1.3.15) Everything below.

### v1.3.15 (2026-12-01)
- Free Kanai's Cube: Augment Ancient works with fewer than 3 gems again; the cube no longer hangs after a transmute. (#31)
- The first start after updating builds the changed parts of the game code (quick).
- (v1.3.14) Everything below.

### v1.3.14 (2026-12-01)
- Japanese voice packs (and Turkish, Polish, Portuguese (Portugal)) are found and used. (#36)
- DLC files without a ticket inside are recognized by the ID in their file name.
- (v1.3.13) Everything below.

### v1.3.13 (2026-12-01)
- Voice packs are used automatically (no file editing); PC Settings > Audio > Voice language to choose. (#35)
- (v1.3.12) Everything below.

### v1.3.12 (2026-12-01)
- The game code builds much faster: about 9 minutes instead of 52 on a test laptop.
- Keyboard: the stick keys step through the inventory's equipment wheel slot by slot. (#31)
- The first start after updating builds the game code again, once.
- (v1.3.11) Everything below.

### v1.3.11 (2026-12-01)
- Later updates recompile only the parts of the game code they change (this one still rebuilds it once).
- Mods: Free Kanai's Cube also covers gems (Augment Ancient Item with fewer than 3 gems). (#31)
- The first start after updating builds the game code again, once.
- (v1.3.10) Everything below.

### v1.3.10 (2026-11-30)
- Controller: L1 / R1 no longer seem swapped after opening a window with a shoulder button held. (#33)
- No game code rebuild this time.
- (v1.3.9) Everything below.

### v1.3.9 (2026-11-30)
- Mods: Free Kanai's Cube now also works when you have none of the materials. (#31)
- The first start after updating builds the game code again, once.
- (v1.3.8) Everything below.

### v1.3.8 (2026-11-30)
- Fixed: "Out of Memory" stops when entering rifts, taking bounties or loading areas after a while of play. (#28, #29, #30)
- Fixed: Guaranteed Legendaries no longer makes every drop legendary; Legendary Drops options fixed; buffs without
  artwork no longer fill the buff bar with empty boxes. (#31)
- Mods: Items Don't Wear Out, Altars Need No Ingredients. (#22)
- The first start after updating builds the game code again, once.
- (v1.3.7) Everything below.

### v1.3.7 (2026-11-28)
- Mods: No amiibo Cooldown cheat. (#22)
- More details in the log after an "Out of Memory" stop. (#28)
- (v1.3.6) Everything below.

### v1.3.6 (2026-11-28)
- The amiibo Portal works without a real amiibo: Loot Goblin opens The Vault, another amiibo summons a Champion pack
  (PC Settings > Mods > amiibo Portal). (#22)
- (v1.3.5) Everything below.

### v1.3.5 (2026-11-28)
- Fixed: the main menu froze for a moment each time Challenge Rifts was picked. (#22)
- Mods: Materials Multiplier for crafting materials and Death's Breath (up to x10,000). (#26)
- Fixed: Experience / Gold Multiplier and Bigger Stash choices are now saved.
- (v1.3.4) Everything below.

### v1.3.4 (2026-11-28)
- Fixed: the game could close by itself when one of its scripts hit an error, for example at the end of the Jar of
  Souls event (Act 1, Cemetery of the Forsaken). (#25)
- The first start after updating builds the game code again, once.
- (v1.3.3) Everything below.

### v1.3.3 (2026-11-28)
- Fixed: a short freeze and frame drop when switching to Challenge Rifts on the main menu on some graphics cards. (#22)
- Keyboard: a quick change of direction (up, then right) no longer moves one more step the old way in menus. (#22)
- (v1.3.2) Everything below.

### v1.3.2 (2026-11-28)
- Controller: a skill on R1 / RB (such as Strafe) no longer jumps to L2 / LT for a moment in a fight. (#23)
- Keyboard: walking no longer turns very slowly and late in fights. (#24)
- Mods: Bigger Stash (up to 400 more slots), Experience and Gold Multipliers (up to x10,000), Unlimited Challenge Rift
  Rewards, Keep Heroes Across Seasons. (#22)
- Keyboard: the stick keys turn smoothly between directions, like yuzu's "Emulate analog with keyboard input". (#20)
- The first start after updating builds the game code again, once.
- (v1.3.1) Everything below.

### v1.3.1 (2026-11-28)
- Faster on older CPUs: the game's 3D models stay on the graphics card instead of being copied there for every draw,
  so busy towns with many characters no longer slow down on 4-core CPUs.
- (v1.3.0) Keyboard: key-cap button icons (PC Settings > Controls > Button Icons), and in menus a second direction key
  turns the stick slowly, so every Inventory equipment slot can be picked from the keyboard. (#20)
- (v1.2.7) If the game stops with its own error (such as "Out of Memory"), the log now says where it came from.
- (v1.2.6) Everything below.

### v1.2.6 (2026-11-27)
- Challenges are in the pause menu too: check your progress without leaving the game. (#16)
- Mods: new cheat No Rift Close Timer: a rift closes as soon as you turn it in at Orek, no 30-second wait. (#15)
- Mods: new cheat Unlock All Cosmetics: every wing, pet, pennant and portrait frame. (#15)
- Settings that need a restart now offer Restart Now when you close the settings menu, and Quit has Restart Game.
- The first start after updating builds the game code again, once.
- (v1.2.5) Mods: All Difficulties opens Torment VII-XVI, Auto Pickup takes gear and gems, Anniversary buffs have names. (#15)
- (v1.2.4) Fixed a crash later in the game when the game's scripts hit an error (seen in Act 5). The v1.2.1 fix could
  stop working after a few minutes of play.
- (v1.2.3) Text is readable again at Internal resolution 720p (letters looked broken).
- (v1.2.2) Fixed rare black rectangles in some areas (seen in the desert and swamp maps).
- (v1.2.1) Fixed a crash when the game's scripts hit an error (seen at the start of Act 4).

Earlier releases: see [CHANGELOG.md](CHANGELOG.md).

## Requirements
- **Your own copy of the game, as NSP files:** the Diablo III: Eternal Collection **base game** and the **2.7.7 update**
  (v1441792). Other versions of the game are not supported - the recompiled code is tied to that exact build, and the
  setup checks it.
- **Your own `prod.keys`**, dumped from your own Switch (firmware 22.5.0 or newer).
- **DLC (optional):** your own Diablo III DLC NSPs. The game then sees them as installed and unlocks their items.
- **Voice packs (optional):** your own Diablo III voice pack NSPs (free add-ons on the Switch). Put them in the `data`
  folder like the DLC: the next start unpacks their voices once, and the game then uses that voice language
  automatically (PC Settings > Audio > Voice language to change it).
- Windows 10/11 x64, a graphics card with Vulkan 1.3, a CPU with AVX2, and about 25 GB of free space for the setup.
- A controller is recommended (DualSense, DualShock 4, Xbox and others). The keyboard works too (WASD left stick,
  K / J / L / I for A / B / X / Y; change them in PC Settings > Controls), with key icons in the game if you choose
  Button icons: Keyboard.

## Setup
1. Put your base game NSP, your 2.7.7 update NSP, your `prod.keys` and (optionally) your DLC NSPs in the `data` folder,
   next to `Diablo3Recomp.exe`. File names don't matter.
2. Start `Diablo3Recomp.exe`. The first start unpacks the game and builds its code for your PC, with a progress
   window (about 5-20 minutes, once). Then the game starts.
3. After that your NSPs and `prod.keys` are moved to a folder named "Your game files (no longer needed)" next to the
   program, with a note: the game doesn't use them any more, so you can delete that folder or keep it as a backup.
   Your DLC stays installed (`data\dlc`).

Later starts go straight into the game.

## Updating to a new version
Everything of yours (saves, settings, the unpacked game, DLC and voice packs) is in the `data` folder, so you keep
that and replace the rest (GitHub #32):
1. Back up your `data\save` folder, just in case.
2. Download the newest release zip and unzip it to a new folder.
3. Move your old `data` folder into the new folder (replace its empty `data` folder).
4. Start `Diablo3Recomp.exe` from the new folder. When a version changes the game code, the first start builds it
   again once (the same progress window, about 5-20 minutes); you don't need your NSPs or `prod.keys` again.

Then you can delete the old folder. What changed in each version is in `CHANGELOG.txt` (and the "What's new" list
at the top of this page).

**The PC Settings menu's lettering:** free look-alike fonts are built in. If you also have Diablo III on PC, the setup
uses Diablo's own fonts from that install (found by itself in the usual places, or pick its folder in PC Settings >
Video > Menu fonts) - copied on your PC only.

## Saves
Your saves are in `data\save\save_0`: `account.dat`, `prefs.dat`, `profile.dat` and a `heroes` folder. The game
saves by itself (every 5 minutes, and when you close it).

**Bringing your Switch save over** (the recomp uses the same save format as the Switch):
1. Close the game and back up your `data\save\save_0` folder (copy it somewhere safe).
2. Export your save on the Switch with JKSV (pick Diablo III: Eternal Collection, make a backup, then copy that folder
   from the SD card to your PC). From an emulator: right-click the game and open its save data folder.
3. Copy the save's files (`account.dat`, `prefs.dat`, `profile.dat` and the `heroes` folder) into `data\save\save_0`,
   replacing the files there.
4. Start the game. It says the save is from a previous version of Diablo III: press Accept, then pick your hero with
   Switch Hero.

**Bonus save:** a finished save with 11 level-70 heroes of all 7 classes, paragon 20,000, Torment XVI unlocked, and
legendary gear on 10 of them. Download **Bonus_Save_retrogameworld.zip** from the
[Releases](https://github.com/retrogameworld/Diablo3Recomp/releases) page, back up your `data\save\save_0`, then put
the zip's `save_0` folder into `data\save` (replace the old one) and start the game as in step 4.

The name the main menu shows for you is your Windows user name. To show another one, close the game and add a line
`player_name = YourName` to `data\larecomp.ini`.

## What works
- The game from the title screen on: hero creation, the campaign and saves
- Couch co-op: extra controllers join from the main menu
- Internal resolution from native and 720p up to 8K; FSR 1 upscaling with sharpening; SMAA
- 60 fps (recommended) and 120 fps (experimental, see below)
- Borderless, exclusive full screen or windowed
- PlayStation, Xbox or Nintendo button prompts and controller pictures, chosen by the controller in use or in PC
  Settings > Controls
- PC Settings in the game's own style, from the main menu, the Share / PS button, or View + Menu on Xbox: video, audio (Extra Volume,
  Extra Music Volume, Stereo / Mono), controls - with the game's own menu sounds and highlight, made from your copy
- Offline play: online-only menus, Season / Leaderboard / store entries and "Not Signed In" messages are gone;
  "Exit Game" on the main menu

## Mods (PC Settings > Mods)
All off by default; changes apply after a restart. Back up your saves before trying them.
- **Offline seasons 14-40:** make seasonal heroes offline, with the Season Journey.
- **Season buffs and events:** the chosen season's own theme, or any of 20 buffs / events at once (Kanai's Powers,
  Ethereal Items, Double Treasure Goblins, Soul Shards, ...).
- **Cheats:** all difficulties, free Kanai's Cube, instant town portal, no cooldowns, instant crafting (identify,
  craft, enchant, cube), gem upgrades always work / faster / straight to level 150, infinite resource, extra greater
  rift orbs, the same legendary twice, easy kill damage, red damage numbers, drop any item, guaranteed legendaries
  from Kadala and the cube, any gem in any socket, auto pickup, god mode, the developers' debug flags, any item in any
  slot, no rift close timer (a rift closes as soon as you turn it in at Orek), unlock all cosmetics (every wing,
  pet, pennant and portrait frame; they stay on your account), unlimited Challenge Rift rewards (every Challenge Rift
  beaten in time earns its cache, not only the first each week), keep heroes across seasons (heroes of an earlier
  season play on as seasonal heroes of the season you pick, instead of being offered Rebirth).
- **Movement and attack speed:** 100% to 300%.
- **Experience and gold multipliers:** x2 to x10,000 (gold you pick up).
- **Bigger Stash:** 20 to 400 more slots than a new account's 20, without buying them. The stash never shrinks: the
  space stays on your account when this is set back to Normal. (The bag can't grow: the game has its 60 slots built
  in as a fixed 10 x 6 grid.)
- **Legendary drops:** always ancient, always primal, no primal or no ancient.
- **Challenge Rift offline:** the weekly Challenge Rift without servers (Game Settings > Mode > Challenge Rifts; the
  game unlocks it after a solo greater rift). It needs the rift files from d3hack, which are not included here: copy
  the files from d3hack's `examples/config/d3hack-nx/rift_data` folder (`challengerift_config.dat` and
  `challengerift_00.dat` ...) into a folder named `challenge_rifts` inside the `data` folder. A new rift every week.

## Known issues
- Mods: extra season buffs and events show as empty green frames in the buff bar. The buffs work; the game only has
  icon art for each season's own theme buff.
- **120 fps is experimental.** The game steps its world 60 times a second; at 120 fps moving characters can now and
  then show ghosting (a double image). The port detects it and corrects itself within about a second, but if it
  bothers you, use 60 fps (the default).
- A short stutter the first time a new effect appears (its shaders are prepared then and kept for next time), and
  short pauses while a new area loads.
- **Linux / Proton with an Intel GPU: white flickering patches over the ground** with Mesa 26.x (seen on CachyOS,
  Mesa 26.3.1). It's a bug in newer Mesa Intel Vulkan drivers (ANV); with Mesa 25.0.x the game draws fine. Workaround
  found by a player (#37), for Arch-based distros: download an older `vulkan-intel` (25.0.5 works) from
  https://archive.archlinux.org/packages/v/vulkan-intel/, extract it with
  `mkdir -p ~/mesa-test && bsdtar -xf vulkan-intel-*25.0.5*.pkg.tar.zst -C ~/mesa-test`, set `library_path` in
  `~/mesa-test/usr/share/vulkan/icd.d/intel_icd.x86_64.json` to the full path of
  `~/mesa-test/usr/lib/libvulkan_intel.so` (written out, `/home/yourname/...`, not `~`), check it with
  `VK_DRIVER_FILES=/home/yourname/mesa-test/usr/share/vulkan/icd.d/intel_icd.x86_64.json vulkaninfo --summary`
  (driverVersion = 25.0.5), then add that `VK_DRIVER_FILES=...` to the game's launch options before `%command%`.

## Planned
- Android (ARM64) build
- Local network play between PCs

## How it works (short)
- The game's code is lifted function by function to C. Its menus, text and a few behaviours are adjusted with small
  hooks (for example the PC Settings and Exit Game entries, text that mentions the console, button icons).
- Graphics: NVN calls become Vulkan, and the game's Maxwell GPU shaders are translated to SPIR-V.
- Audio: the game's 5.1 output is mixed to stereo (or mono); the music level is set on the game's own music channel.
- Button prompts: the game's prompt textures are redrawn at load time with PlayStation or Xbox symbols.
- 120 fps: the time handed to each frame is kept on the game's half-step grid, and the hero's on-screen motion is
  watched for the double-image pattern and corrected.

## Source code and license
The source code of this port is in the `source` folder. It is **open source under the GNU GPL version 2** (see
[LICENSE](LICENSE)): you may use, study, share and change it under the GPL's terms. The Mods (offline seasons, season
buffs, cheats) are derived from [d3hack](https://github.com/god-jester/d3hack) by god-jester through its 2.7.7 port in
[Diablo III Mobile](https://github.com/Desm0nt/diablo3-port), both GPL-2.0 - thanks! The parts from other projects keep
their own licenses - most importantly **LAS Recomp**, the base of this port, which is MIT (see `source/LICENSE`).

The source contains no game code, game files, keys or game assets: the game's code is generated on each player's PC
from their own copy.

## Save editor (D3 Studio Recomp)

A save editor for this recomp and for Switch saves comes with each release as an extra download, **D3StudioRecomp_v*.zip** on the [Releases](https://github.com/retrogameworld/Diablo3Recomp/releases) page.

- Unzip it anywhere. It's a portable folder, so its settings stay in a `data` folder next to the exe.
- Put the folder next to `Diablo3Recomp.exe`, or point it at your install with **Recomp Folder**, and it opens your save and finds the game's item pictures by itself.
- Swap weapons and armor, find any item and equip it, transmog and dye, add sockets and gems, edit gold, paragon and stash space. Every save is backed up before it's written.
- Switch saves work too (export them with JKSV, or use an emulator's save folder). The README.txt in the zip explains both ways.
- Made for Diablo III: Eternal Collection 2.7.7. Item names and pictures are read from your own game files, and save fields it doesn't know are kept as they are.

Close the game before you save changes.

Based on [D3StudioFork](https://github.com/god-jester/D3StudioFork) by jester, itself based on [D3Studio](https://github.com/Tonic-Box/D3Studio-Source) by TonicBox.

## Credits
- **d3hack** by god-jester (GPL-2.0) and **Diablo III Mobile** by Desm0nt (its 2.7.7 port; GPL-2.0) - the Mods and Video > Camera zoom-out
- **SanctuaryPort** by CaduGimenes (GPL-2.0-or-later) - the GTAO shaders behind Video > Ambient Occlusion
- **LAS Recomp**, a static recompilation of The Legend of Zelda: Link's Awakening for Switch (MIT) - the base this
  project is built from
- **Ryujinx** (MIT) - references for the audio renderer and the shader decoder
- **hactool** by SciresM (ISC) - unpacks your NSPs (with a small change to read them in place)
- **zig** (MIT) - the compiler the setup builds the game code with on your PC
- **Marcellus SC** and **EB Garamond** (SIL Open Font License) - the built-in PC Settings fonts
- Dear ImGui, SDL3, FFmpeg (from MSYS2; some parts under the GPL), the Vulkan SDK and other libraries under their own
  licenses

Diablo is a trademark of Blizzard Entertainment. Nintendo Switch is a trademark of Nintendo. This project is not
affiliated with or endorsed by Blizzard Entertainment or Nintendo.
