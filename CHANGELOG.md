# Changelog

What changed in each release of Diablo III Recomp (Windows). The newest is at the top.

## Unreleased
- RecompLauncher support: the launcher asks for your NSPs and prod.keys, sets the game up without a window and starts
  it. Started from RecompLauncher, the game keeps everything it makes (the unpacked game, saves, settings, logs) in the
  launcher's data folder for it (`recompdata`) instead of `data`: a game set up before in `data` is set up again
  there, and your saves can be copied over from `data\save`. Started by itself, nothing changed.

## v1.3.27 (2026-12-05)
- **Challenge and Reward popups show their picture and text again with the Fast Gem Upgrades cheat on.** Since
  v1.3.18 that cheat ended every one-time animation of the interface at once, so the popups at the bottom of the
  screen (Challenge done, Reward unlocked: sigils, shapes, accents...) only showed the empty gold frame. Now only the
  gem upgrade window's animations are sped up; every other animation runs as usual. (#50)
- New: PC Settings > Video > Camera zoom-out (100-140%): moves the camera back to show more around the hero, at the
  same angle; the interface keeps its size. 100% is the Switch's camera, about 120% is as far as the PC version's.
  Works at once, no restart. (#49)
- After updating, the first start builds the game code again, once (only the changed part: quick).
- Also has everything in v1.3.26 below.

## v1.3.26 (2026-12-04)
- **Memory no longer climbs during long sessions.** Diablo III hands memory back all the time, but those pages stayed
  with the game, so its RAM use grew by about 1 GB every half hour of rifts until a PC with 8-16 GB ran out (the
  crash in #47). Memory the game hands back now goes back to Windows. In a 40-minute rift test the game grew by
  0.2 GB instead of 0.8 GB (what is left is the game filling its own asset cache, which has a limit).
- **Autosave every 5 minutes.** The game itself only saves when you enter a new area and when you quit, so a crash,
  a closed process or a power cut lost everything since then (#47 lost 5-10 minutes). It now also saves every 5
  minutes of play (the same save the game makes itself, takes about 1 ms).
- **Shutting down, restarting or signing out of Windows with the game open now saves first.** Before, Windows closed
  the game without a save, and everything since the last new area (skills, items, artisans) was lost.
- **PC Settings changes are kept when you close the game with the menu still open.** They were only saved when the
  menu closed. larecomp.ini is also written so that a crash in the middle of saving can no longer leave it empty.
- lasrecomp.log no longer fills with the game's once-a-second microphone check (about 25,000 lines in 2 hours).
- No game code rebuild: updating is quick.
- Also has everything in v1.3.25 below.

## v1.3.25 (2026-12-04)
- Fixed a crash when the PC's memory runs out after a long session (seen after almost 2 hours of farming a goblin
  Vision with hundreds of items): the graphics thread used a memory request that had failed. It now skips that
  step and writes "OUT OF MEMORY" in lasrecomp.log, with how much memory the game and the whole PC were using. (#47)
- lasrecomp.log now notes the game's and the PC's memory use every 10 minutes, so a long session's log shows what
  grew.
- No game code rebuild: updating is quick.
- Also has everything in v1.3.24 below.

## v1.3.24 (2026-12-04)
- New: **PC Settings > Video > Ambient Occlusion** (Off / Low / High, off by default). Adds soft shadows where
  things meet: along the bottom of walls, in corners, around rocks, under characters. The Switch version draws no
  ambient occlusion of its own, so this is added on top of the world, before fire, spells and glows are drawn (they
  don't get darker). It uses the GTAO shaders from the SanctuaryPort project (GPL-2.0). Low: lighter, tighter
  shadows. High: darker, wider. Costs some speed. (#40)
- No game code rebuild: updating is quick.
- Also has everything in v1.3.23 below.

## v1.3.23 (2026-12-04)
- **amiibo Portal item no longer comes back.** Since v1.3.16 a hero without an amiibo Portal item gets one, but the
  check only looked in the bag. A portal kept in the stash wasn't seen, so a new one was added at every start. The
  check now also looks in the stash and on the hero. Extra copies you already have can be dropped or kept. (#46)
- No game code rebuild: updating is quick.
- Also has everything in v1.3.22 below.

## v1.3.22 (2026-12-03)
- Mods: **Transmog Ethereal Items** now really works. Ethereal items carry a second "no transmog" mark that the
  Mystic also checks, so their look list stayed empty. With the mod on, an ethereal weapon such as Bartuc's
  Cut-Throat now lists looks at the Mystic and can take one. (#40)
- **Skill button names on the Skills page** now match the HUD. With an Xbox or PlayStation controller, the ring of
  skills named the triggers and bumpers the menu way (a skill on the right bumper showed "LT"), while the HUD named the
  button that really uses it in play ("RB"). The ring now shows the button used in play too. (#44)
- **After updating, the first start builds the game code again, once** (only the changed part: quick).
- Also has everything in v1.3.21 below.

## v1.3.21 (2026-12-03)
- **Linux / Steam Deck (Proton) with an Intel GPU:** the game now runs with the same graphics setup as on Intel GPUs on
  Windows, where the white patches over the ground never showed: game memory goes to the GPU in small pieces, the
  same depth format, and no page write tracking over memory the Linux driver imported (as the Linux build does).
  Other GPUs under Proton (not NVIDIA) also skip that tracking now. (#37)
- No game code rebuild: updating is quick.
- Also has everything in v1.3.20 below.

## v1.3.20 (2026-12-03)
- **Closing the game no longer loses progress.** The game saves when your hero enters a new area and when you quit to
  the main menu. Closing the window (or PC Settings > Quit to Desktop, Quit to Title Screen, Restart Game) ended it at
  once, so anything since the last new area was lost, like training the Blacksmith or the Mystic. Now the game first
  saves, the same way its own Quit does (takes a moment). (#43)
- **Linux / Steam Deck (Proton):** building the game code no longer stops with "manifest_create Unexpected" on some
  Proton versions. Under Wine / Proton the build now skips the zig compiler's cache step that fails there. (#37)
- If the game started itself a second time at start (rare), closing it now closes that copy too, instead of leaving it
  running in the background.
- **After updating, the first start builds the game code again, once** (only the changed part: quick).
- Also has everything in v1.3.19 below.

## v1.3.19 (2026-12-03)
- Mods: **Transmog Any Hand Look** - everything held in the hands (one- and two-handed weapons, shields, off-hands,
  quivers) shares one pool of looks at the Mystic: a shield can look like a sword, a dagger like an axe. (#40)
- Mods: **Transmog Ethereal Items** - ethereal items can take other looks at the Mystic and give theirs, like any
  legendary. (#40)
- Mods: **Unlock All Cosmetics** now also learns every transmog look.
- **After updating, the first start builds the game code again, once** (only the changed part: quick).
- Also has everything in v1.3.18 below.

## v1.3.18 (2026-12-03)
- Mods: **Fast Gem Upgrades** no longer leaves the skill buttons' A / X / Y / B / RB / RT letters dark after you change
  a skill. The cheat sped up every menu animation, not only the gem upgrade, and animations longer than a second got
  stuck halfway. Now they finish at once. (#41)
- **After updating, the first start builds the game code again, once** (only the changed part: quick).
- Also has everything in v1.3.17 below.

## v1.3.17 (2026-12-02)
- **PC Settings > Quit:** "Quit to Desktop" is back right under "Quit to Title Screen", and "Restart Game" is now last.
  Restart Game had taken Quit to Desktop's old place, so quitting the usual way started the game again. (#39)
- The log now notes which button prompt style the game's prompt pictures were drawn in, and when they stop being
  redrawn (to track down skill buttons losing their prompts, #39).
- No game code rebuild: updating is quick.
- Also has everything in v1.3.16 below.

## v1.3.16 (2026-12-02)
- **amiibo Portal for every hero:** the game only takes an amiibo through the "amiibo Portal" item, and heroes from
  some saves (for example ones brought over from a Switch) had none. Now a hero without one gets it in the bag (third
  bag tab) when you start playing, as long as PC Settings > Mods > amiibo Portal isn't Off. Use it in town and the
  Loot Goblin opens the portal to The Vault. (#38)
- No game code rebuild: updating is quick.
- Also has everything in v1.3.15 below.

## v1.3.15 (2026-12-01)
- Mods: **Free Kanai's Cube** - Augment Ancient Item works with fewer than 3 gems again. Gems picked up with the
  Legendary Drops "Ancient" / "Primal" modes before v1.3.8 were marked as ancient themselves, so the cube took the gem
  as the item to augment and said "Conversion failed". Now the first ancient item in the cube is the one augmented. (#31)
- Fixed (v1.3.14): with Free Kanai's Cube on, after a transmute the cube window could hang with no buttons (B did
  nothing). (#31)
- **After updating, the first start builds the game code again, once** (only the changed parts: quick).
- Also has everything in v1.3.14 below.

## v1.3.14 (2026-12-01)
- **Japanese voice pack:** the game knows 20 voice languages, not the 15 the voice pack support looked for. Japanese
  (and Turkish, Polish, Portuguese (Portugal) and one more Chinese, "ztCN") voice packs are now found, used and
  offered in PC Settings > Audio > Voice language. A pack in a language that still isn't known is named in the log. (#36)
- DLC files without a ticket inside (some dumps have none) are now recognized by the add-on ID in their file name.
- Mods: with **Free Kanai's Cube** on, the log notes each cube item's stack size when you transmute (to track down a
  rare "Conversion failed", #31).
- No game code rebuild: updating is quick.
- Also has everything in v1.3.13 below.

## v1.3.13 (2026-12-01)
- **Voice packs just work:** an installed voice pack is now used automatically - no file editing. The Switch version
  only switches voices through a hidden setting its menus never show, so the game kept using English (US) voices.
  New: PC Settings > Audio > "Voice language" (Auto = your voice pack's language if one is installed, else English
  (US); or pick a language). It shows which voice packs are installed and applies the next time the game starts. (#35)
- No game code rebuild: updating is quick.
- Also has everything in v1.3.12 below.

## v1.3.12 (2026-12-01)
- **The game code builds much faster:** about 9 minutes instead of 52 for a first start on a test laptop (i7-14650HX),
  less on a fast desktop. A few giant game functions took up to 45 minutes each to compile; the code generator now
  writes them in a shape the compiler handles quickly (same behaviour in the game), and reads more of the game's
  jump tables directly. Updates only recompile the parts of the game code they change.
- Keyboard: in the inventory's hero tab and follower tab, the stick keys now step through the equipment wheel slot by
  slot: Right = next slot clockwise, Left = counterclockwise, Up / Down = the slot across; holding a key keeps
  stepping. Item lists, other menus and controllers work as before. PC Settings > Controls > "Keyboard steps through
  equipment wheel" turns it off. (#31)
- **After updating, the first start builds the game code again, once** (now about 9 minutes on a laptop).
- Also has everything in v1.3.11 below.

## v1.3.11 (2026-12-01)
- Game code build: a safety net in the code generator made some big game functions very slow to compile (one alone
  took about 45 minutes on a test laptop). It now stays only where it's really needed, and the game code is split
  so that later updates only recompile the parts a new version really changes. This first rebuild still takes
  about as long as before; the next updates should be much quicker.
- Mods: **Free Kanai's Cube** now also covers gems: a recipe that needs 3 gems (Augment Ancient Item) works with fewer,
  and the gems you have aren't used up. (#31)
- **After updating, the first start builds the game code again, once.**
- Also has everything in v1.3.10 below.

## v1.3.10 (2026-11-30)
- Controller: L1 / R1 no longer switch to the wrong layout when a window opens. If a shoulder button was still held
  as a vendor, the inventory or another window opened (for example right after a Teleport on R1), the next stick
  movement turned it into "next tab", so the tab moved right by itself and the shoulders seemed swapped. Each
  shoulder button now keeps the layout it was pressed in until you let go of it. (#33)
- No game code rebuild this time: the update starts right away.
- Also has everything in v1.3.9 below.

## v1.3.9 (2026-11-30)
- Mods: **Free Kanai's Cube** now also works when you have none of the materials. Before, it only kept them from being
  taken, so with too few of them the cube still said "Missing core ingredients". Item ingredients (the legendary to
  reforge, the items for the portal recipes) are still needed and work as before. (#31)
- **After updating, the first start builds the game code again, once.**
- Also has everything in v1.3.8 below.

## v1.3.8 (2026-11-30)
- Fixed: the game could stop with "Out of Memory" ("Unable to allocate ... bytes") when entering a rift, taking a
  bounty or loading a new area, after a while of play. Memory itself wasn't short: the game places each piece of game
  data it loads in its own spot of a fixed address range, and that range (4 GB on PC so far) got so cut up that
  there was no gap left for the next big piece. The range is now 8 GB. (#28, #29, #30)
- Fixed: "Guaranteed Legendaries" made every drop in the game legendary. Monster, chest and cache drops are normal again;
  the cheat is meant for Kadala's gambles only (Kanai's Cube recipes always make a legendary anyway). (#31)
- Fixed: "Legendary Drops": Always Ancient now still lets Primals drop at the game's own chance, only real legendaries
  get the Ancient / Primal rank (not gems, materials or low-level items), and No Primal also covers the season's first
  greater rift 70 primal. (#31)
- Fixed: buffs without artwork (most of the offline event buffs from the Mods tab) no longer fill the buff bar with
  empty green boxes; the buffs still work and the real buffs and procs show again. (#31)
- Mods: new cheats **Items Don't Wear Out** and **Altars Need No Ingredients** (Season 28's Altar of Rites). (#22)
- **After updating, the first start builds the game code again, once.**

## v1.3.7 (2026-11-28)
- Mods: new cheat **No amiibo Cooldown**: the amiibo Portal works again at once instead of once a day. (#22)
- If the game stops with "Out of Memory", the log now also says which of the game's memory pools ran out and how full
  it was, to find the cause of a rare crash after long sessions. (#28)
- Also has everything in v1.3.6 below. Coming from v1.3.3 or older, the first start builds the game code again, once.

## v1.3.6 (2026-11-28)
- The **amiibo Portal** works now, without a real amiibo: using it reads a virtual amiibo you pick in
  PC Settings > Mods > **amiibo Portal**. **Loot Goblin** (the default) opens the golden portal to The Vault; **Other
  amiibo** summons a Champion pack (outside town). Once a day each, as on the Switch. Before, the portal waited for an
  amiibo that could never be scanned. (#22)
- Also has everything in v1.3.5 below. Coming from v1.3.3 or older, the first start builds the game code again, once.

## v1.3.5 (2026-11-28)
- Fixed: the main menu froze for about 1.5 seconds each time Challenge Rifts was picked on the game mode page, and
  holding down seemed to skip Challenge Rifts. The game itself kept running: the screen waited for a hero that only
  comes after a loading screen. The screen now waits only after real loading screens. (#22)
- Mods: **Materials Multiplier**: crafting materials and Death's Breath you get (picked up, salvaged, from caches),
  x2 up to x10,000. (#26)
- Fixed: Experience Multiplier, Gold Multiplier and Bigger Stash were not saved, so a choice made in the Mods tab was
  lost when the settings were saved again (they only apply after a restart). They are saved now.
- Also has everything in v1.3.4 below. Coming from v1.3.3 or older, the first start builds the game code again, once.

## v1.3.4 (2026-11-28)
- Fixed: the game could close by itself, with no error, right after one of its scripts hit an error (seen at the end
  of the Jar of Souls event in the Cemetery of the Forsaken, Act 1). The game catches those script errors and goes on,
  as on the Switch, but the step back into the game after the catch was broken on Windows. Any event or quest whose
  script hit an error could end the same way. (#25)
- **After updating, the first start builds the game code again, once.**
- Also has everything in v1.3.3 and v1.3.2 below.

## v1.3.3 (2026-11-28)
- Fixed: switching to Challenge Rifts on the main menu could freeze the game for a moment and drop the frame rate for
  about a second on some graphics cards (seen on a GTX 1060 at 4K). The game no longer rebuilds its screen images when
  the driver only hints that they could be better at the same size. The log now says why whenever it does. (#22)
- Keyboard: with the smooth stick, pressing up and then right quickly (or any big change of direction) no longer moves
  one more step the old way in menus. The new direction now counts at once. (#22)
- Also has everything in v1.3.2 below. Coming from v1.3.1 or older, the first start builds the game code again, once.

## v1.3.2 (2026-11-28)
- Controller: a skill on R1 / RB (such as Strafe) no longer jumps to L2 / LT for a moment in a fight. Holding A on
  something you can act on turned the shoulders over to the menus' layout until A was let go. (#23)
- Fixed: with the keyboard, walking could turn very slowly and late in fights (for example Zoltun Kulle's Soulstone
  Chamber): attacking made the game look like a menu was open, and the stick keys turned at menu speed. Controller
  buttons that moved around mid-fight (#23) had the same cause. (#24)
- Mods: **Bigger Stash**: the stash grows to 20 to 400 slots more than the 20 a new account starts with, without
  buying it. It never shrinks, so the space stays on your account. (#22)
- Mods: **Experience Multiplier** and **Gold Multiplier**: x2 up to x10,000 (gold you pick up; not what vendors pay).
  (#22)
- Mods: **Unlimited Challenge Rift Rewards**: every Challenge Rift you beat in time earns its reward cache, not only
  the first one each week (needs Challenge Rift Offline). (#22)
- Mods: **Keep Heroes Across Seasons**: seasonal heroes of an earlier season play on as seasonal heroes of the season
  you pick, with the seasonal stash, instead of being offered Rebirth. (#22)
- Keyboard: the stick keys now turn smoothly between directions, like yuzu's "Emulate analog with keyboard input"
  (in play too). In the Inventory and Skills menus they turn slower: hold S, add A or D, and let go of both keys when
  the slot you want is lit. PC Settings > Controls > Smooth keyboard stick turns it off. (#20)
- **After updating, the first start builds the game code again, once.**

## v1.3.1 (2026-11-28)
- Faster on older CPUs: the game's 3D models now stay on the graphics card between frames instead of being copied
  there again for every draw. Busy places such as towns with many characters used to slow down on 4-core CPUs even
  with the GPU half idle; in New Tristram the renderer now spends about 40% less CPU time, and its vertex work is
  about 10 times smaller. Thanks to the player who profiled it and found the cause.
- Also has everything in v1.3.0 below: keyboard key-cap button icons, and the smooth key stick in menus. (#20)

## v1.3.0 (2026-11-28)
- Keyboard: in the game's menus, hold one direction key and add a second one to turn the stick slowly toward it; let
  go of the second key to stop. Every equipment slot in the Inventory circle (and every skill choice) can now be
  picked from the keyboard. Walking works as before. (#20)
- **Button icons: Keyboard** (PC Settings > Controls): the game shows your keys as key caps instead of controller
  buttons. On Auto it shows the keys while you play with the keyboard and the controller's buttons once you use the
  controller again. (#20)

## v1.2.7 (2026-11-28)
- If the game stops with its own error (such as "Out of Memory"), the log now says the error, where it came from and
  how much memory the game was using, so a report with the log shows what happened.

## v1.2.6 (2026-11-27)
- Challenges are in the pause menu too, so you can check your progress without leaving the game. (#16)
- Mods: new cheat **No Rift Close Timer**: a rift closes as soon as you turn it in at Orek, without the 30-second
  "Nephalem Rift closes in" wait before the obelisk works again. (#15)
- Mods: new cheat **Unlock All Cosmetics**: every wing, pet, pennant and portrait frame is learned when you enter a
  game, and they stay on your account. (#15)
- Cosmetics the Switch version never had a picture for show their category's emblem instead of the pink
  "i need an icon" box, and their description says they are only included in the PC version.
- Settings that only take effect at a start (Mods, the game blur filter): closing the settings menu after changing
  one asks **Restart Now** or **Later**; Restart Now closes the game and starts it again.
- PC Settings > Quit has **Restart Game**: closes the game and starts it again.
- **After updating, the first start builds the game code again, once.**

## v1.2.5 (2026-11-27)
- Mods: All Difficulties now also opens Torment VII-XVI in Game Settings (they stayed "locked until level 70"). (#15)
- Mods: Auto Pickup now picks up gear and gems too, not only gold and materials. (#15)
- Season buffs: the Anniversary buffs show a name under Status Effects instead of "!!Missing!!". (#15)
- **After updating, the first start builds the game code again, once.**

## v1.2.4 (2026-11-26)
- Fixed a crash later in the game when the game's scripts hit an error (seen in Act 5). The v1.2.1 fix kept a spot for
  every place the scripts were called from and ran out of spots after a few minutes of play.

## v1.2.3 (2026-11-26)
- Text is readable again at Internal resolution 720p (letters were missing pixels and looked broken).

## v1.2.2 (2026-11-26)
- Fixed rare black rectangles in some areas (seen in the desert and swamp maps). The v1.2.0 dye fix read two other
  colour tables of the game wrong; all three are read right now.

## v1.2.1 (2026-11-25)
- Fixed a crash when the game's scripts hit an error (seen at the start of Act 4).

## v1.2.0 (2026-11-25)
- Starts on more graphics drivers: it no longer asks for Vulkan features the driver doesn't have (Proton on ARM /
  Adreno failed at launch). (#10)
- A crash no longer says "your game files are incomplete" (that check counted another game's files).

## v1.1.0 (2026-11-24, release v2026.11.24)
- **Mods** in PC Settings > Mods: offline seasons 14-40 with the Season Journey and seasonal heroes, season buffs and
  events, every cheat from d3hack moved to this game version (god mode, no cooldowns, instant crafting, movement and
  attack speed, always ancient / primal, auto pickup and more) and Challenge Rift offline. All off by default. Thanks
  to d3hack and Diablo III Mobile (credits in the README). (#4)
- **Open source under the GPL version 2** (it was "view only" before).
- **Voice packs:** your own voice pack NSPs in the `data` folder are unpacked once and the game can use that language.
- **Fixes:**
  - Nintendo button prompts now show the white A / B icons. (#6)
  - Controller layout set to Xbox now shows Xbox prompts with any controller.
  - The name keyboard can type Cyrillic, Greek and accented letters. (#5)
  - The Challenges entry (achievements) is back on the More page offline. (#3)
  - RB / LB switch tabs in menus again, at vendors and artisans too. (#2)
  - Dyes show their real colours (they read the wrong colours, with black blocks). (#2)
  - Xbox and other controllers without a touchpad: View opens the game menu (Options, Change Difficulty); PC
    Settings open with View + Menu together. (#2)
  - Ultrawide (21:9, 32:9) screens: the game stays 16:9 with black bars instead of stretching. (#8)
- **After updating, the first start builds the game code again, once** (a progress window, like the first setup).
  Your saves and settings stay.

## v1.0 (2026-11-18, release v2026.11.18)
- First public release: the game from the title screen on, couch co-op, resolutions up to 8K with FSR 1 and SMAA,
  60 / 120 fps, PlayStation and Xbox button prompts, PC Settings in the game's own style, offline play.
