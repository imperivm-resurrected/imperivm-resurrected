# Menu skins after the UI redesign (#55): as decided and built

What this is: the decision record of issue #55 (*a package carries its menu skin as an optional layer the player chooses*, written 2026-10-31, rewritten 2026-11-09, when the menus were the game's own screens). 1.2.0 redrew them. This document began as a prediction at `ddd7b471`; it now reads as the **current state** at `158aaf6c` (the tip of `origin/dev-villoh`, with PRs #57, #97, #103 and #104 in it). File:line references are at that commit unless a line says otherwise.

Marks, each claim carries one:
- **proven** = by reading the code or the files.
- **tested in game** = the maintainer ran it (the main menu with Caesar active, themes, the brand tint, the Help row and Tips). Taken from the maintainer's report; no log or screenshot is attached to this document.
- **unknown** = nobody has looked, with what to check.

**predicted** (a reading that only the game can confirm) is still used for the screens nobody has run. Nothing was changed on GitHub issues #55 and #56 by this document; their state is in §6.

## 0. What changed, in seven lines

1. **The plan was wrong about the main menu, and the game showed it.** It said the game's main-menu INIs and old art were "loaded but covered". In the first in-game run (PR #97) Caesar's old menu leaked through: the marble picture, the Tips box, the gold title, the credits line (**tested in game**). Cause, **proven**: a content pack's *patches* to `mainmenu.ini` and `menuback.ini` were applied to the hidden dialog and brought back pieces the game keeps commented out. Fix: `IsMenuShellFile` now covers the INIs **and** the pictures `MenuBackground*`, `Logo*`, `Menu_16_9`, `Menu_4_3` (`src/mods/menuart.cpp:392`); a content pack's loose copy is passed over (`mods_mount.cpp:43`, `vfs.cpp:982`) and its patches to the screen are skipped when the patch folder is read (`patchwalk.cpp:33`, log at `patch.cpp:87`). Main menu immunity: **tested in game**.
2. Every other menu screen is still drawn by the DLL **over** the game's dialog, which stays open and covered underneath (`src/ui/optionsui.cpp:746-770`, `src/game/*.h`). That those dialogs are covered is **proven**; that no pixel of a patched one shows is **predicted**, and the main menu is the reason to doubt it (§1).
3. **The look of the DLL screens now has a theming seam**, built and tested in game. The palette is no longer `constexpr`: `pal::` colours are `inline COLORREF` variables written by the render thread once a frame (`src/ui/uikit.h:108-117`, `theme::Apply` called at `src/app/render.cpp:579`), the typeface names are variables too (`uikit.h:137-140`), and the art is read by absolute path with WIC (`src/ui/brandart.cpp:29`), reloaded when `theme::Serial()` changes (`mainmenuui_view.cpp:161`, `fullscreen.cpp:179,216`). A package declares `themes` in `mod.json`; the player chooses in **Options > Game > Interface > Theme** (`optionsui_view.cpp:468-471`, stored in `[Game] Theme`, `core/config.h:82`). §2.2.
4. **#56 is fixed in code, still open.** `OpenSizedTemplate` opens the base template through `OpenImpl` (`vfs.cpp:681`), PR #57; `sdk/CHANGELOG.md:49` lists it under *Unreleased*. It needs one in-game check with a mod that patches `template.ini` (**unknown** until then). Only the message boxes and covered dialogs read that template, so the player-visible reach is small (§4.1).
5. **#55 is closed as superseded.** Its narrow, still-real part lives in **#96** (themes, open). Decisions already taken: the DLL screens are permanent (no "classic menus" switch); the ports keep their dead menu files for now (§3).
6. **Tips are live.** The main menu's **Help** row opens the full help screen, decoupled from the engine's dialog, with **Tips** as a page (PR #104, issue #101 closed; `mainmenuui.cpp:263-266,316`). The old question "does `tips.xml` show anywhere" is answered: yes, in Help > Tips (**tested in game**). A unit page opened from the menu shows no numbers (class registry), a known limit.
7. **What was decided is D, the hybrid, leaning on theme packs**: no skin layer (A, not built); the shell of the main menu is always the game's; a theme is how a mod shows itself on the DLL's screens. The SDK clean-up, the validator's dead-file warning, the phantom clash choices and the port clean-up were **not** done (§5).

## 1. Inventory: every screen the player sees

"Drawn by": **DLL** = the DLL paints it over a dialog of the game that stays underneath; **engine** = the game paints it from its INI and BMPs. "Reaches it today" = whether a file or a patch of a mod changes what the player sees on that screen. Marks as in the intro; the screens other than the main menu keep the marks they had when the plan was written (nothing of them was run), and the main menu's lesson (below the table) applies to them.

The names of the game's INIs and the code that opens each come from the research export (`imperivm-iii-research/export/strings.tsv`, the address in the second column is the function that opens it).

| Screen | Drawn by | Files it reads that a mod could replace | Reaches it today |
|---|---|---|---|
| **Main menu** and its **single player** submenu | DLL (`mainmenuui_view.cpp`). The game's dialog (`menuini/mainmenu.ini`, opened at `006d8c50`) is kept to take its buttons by id, hide them and read their labels (`TakeButtons`, `mainmenuui.cpp:134`); the pieces of it nobody should see (tips box, `kStrayIds`) are hidden by id (`mainmenuui.cpp:63-67`). If no button is found the DLL gives up and the game's own show (`Fail`, :87) | `menuini/mainmenu.ini`, `menuini/menuback.ini`, `CurrentLang/MenuBackground*.bmp`, `Logo*.bmp`, `Menu_16_9.bmp`, `Menu_4_3.bmp` (also in `Local/<lang>/` and `ui/menu/`), `ui/menu/*.bmp` | **Loose files: no**, passed over (`IsMenuShellFile`, `menuart.cpp:392`; `mods_mount.cpp:43`, `vfs.cpp:982`; log `main menu: a content pack's X is not used, the game's is`). **Patches: no**, a content pack's are left out when its patch folder is read (`patchwalk.cpp:33`; log `main menu: the N patches of <mod> ... are skipped`, `patch.cpp:87`). **Theme: yes**, its backdrop, logo, isotype and palette (§2.2). Both **tested in game** (Caesar active, PR #97). The plan said the old files were "loaded but covered" and that patches "change the buttons"; the first run showed Caesar's marble picture, Tips box, gold title and credits line over the menu (§0.1) |
| **Options** (Video, Sound, Game, Controls tab) | DLL, full screen from the menu, window in a match (`optionsui.cpp:746-770`, `optionsui_view.cpp`); the game's dialog (`menuini/gameoptions.ini`, `006e73c0`) does the work | `menuini/gameoptions.ini`, `ui/menu/*` | Patch: to the hidden dialog only. Files: covered |
| **Help** (F1 in a match, the **Help** row of the main menu outside one) | DLL window over the game's help (`gameini/Help/Help.ini`, `006bb7f0`); from the main menu the same screen opens with no engine dialog behind it (`mainmenuui.cpp:263-266,316`, PR #104). It lays out `currentlang/help.xml` and the pictures the game gives it (`helpui.cpp`, `src/game/helpdialog.h:19`) and **Tips** as the last page (`game/tipsfiles.cpp`, `helpui.cpp:88`) | `currentlang/help.xml` or `local/<lang>/help.xml`, `ui/help/*.bmp`, `currentlang/tips.xml` or `local/<lang>/tips.xml` | **Yes, a real route**: the document, the pictures and the tips come through the game's file system, so a mod's `help.xml`, its pictures and its `tips.xml` show (`sdk/languages.md:93,104,178-190`). **Tested in game** (tips, Help row). Known limit: a unit page opened from the menu shows no numbers (the class registry is only loaded in a match), **proven** by reading |
| **Credits** | DLL over `menuini/CreditsMenu.ini` (`006ca9a0`); text from `currentlang/credits.txt` merged with the mods' credits (`credits.cpp:80`, `vfs.cpp:1020`) | `currentlang/credits.txt`, `local/<lang>/credits.txt` | **Yes** (text). Layout, background: no |
| **Saves** (load, save) | DLL (`savesui.cpp`, full screen / window); game's `menuini/LoadGame.ini` (`006f3cc0`), `SaveGame.ini` | `menuini/LoadGame.ini`, `SaveGame.ini` | To the hidden dialog only |
| **Profile** ("Change player"), **Statistics** | DLL (`profileui.cpp`, full screen); game's `menuini/profile.ini` (`006ed570`), `Statistics.ini` | `menuini/profile.ini`, `ui/menu/profileicons/*` (Caesar ships six) | To the hidden dialog. Whether the DLL shows the game's rank icons: **unknown**, check the profile screen with Caesar active |
| **Multiplayer**: lobby, rooms, league, tournaments | DLL (`mpui_*.cpp`, full screen); game's `menuini/mpmenu.ini` (`006e1980`), `MPGameMenu.ini`, `MPChat.ini`, `ob_*.ini` (`Ob_login`, `Ob_halloffame`..., the online services of the original game, dead) | `menuini/mpmenu.ini`, `mpgamemenu.ini`, `ui/menu/b1f..b10f.bmp` (the lobby information pages), `ui/menu/bonuses.bmp`, `scouts.bmp` | To the hidden dialogs only. No source file names `b1f` or `bonuses.bmp`: the room paints its bonus column as text (`mpui_paint_room.cpp:339-346`), so the pages and the bonus pictures are dead (**proven** that nothing in `src/` loads them; **predicted** that the game's own never shows) |
| **Skirmish room** | DLL (`SkirmishRoom`, `mpui_internal.h:678`, same screen as the lobby) | as above | as above |
| **Great Battles / campaigns / adventures** (pre-adventure) | DLL (`battlesui.cpp`, full screen) over `menuini/PreAdventureMenu.ini` (`006e9440`); covers by `ModArtFile` from `imperivm-resurrected\<folder>` (`battlesui.cpp:263`) and the game's own `Image(e.path + ".bmp")` (`greatbattles.cpp:387-396`) | `CurrentLang/AdventureDefault.bmp` (no reader in `src/`), the adventure's own `.bmp` | The adventure's picture: yes. `AdventureDefault.bmp`: **predicted dead** (the engine dialog that read it is covered) |
| **Conquest picker and map** | DLL (`conquestui_view.cpp`, full screen): it draws the map from `global.bmp` and `territories.bmp` of the conquest, tinted by `RebuildTintedBitmap`'s rule (`conquestui_view.cpp:371-445`); the game's `menuini/ConquestGame.ini` (`006c8d90`) stays under it and takes the clicks (`game/conquest.h`) | `menuini/ConquestGame.ini`, `CurrentLang/ConquestDefault.bmp`, the conquest's own `global.bmp`, `territories.bmp`, `ConquerBackground.bmp` | `ConquestDefault.bmp`: **yes** (`greatbattles.cpp:390`). The conquest's maps: yes. The INI layout (Caesar's fix for a label hidden under the info panel, `extras/caesar-mod-civs/NOTES.md:96`): **predicted gone**, the DLL does not use the INI's rectangles |
| **Conquest victory** | DLL (`conquestui_view.cpp`, `conquestui.h`) over `menuini/conquestvictory.ini` (`00749fd0`) | the INI | Hidden dialog only |
| **Game menu** (Esc in a match), **Paused**, **end game menu** | DLL window (`gamemenuui.cpp`) over `menuini/gamemenu.ini` (`006cee70`), `Paused.ini` (`0051eb70`), `endgamemenu.ini` (`006cd5e0`) | the INIs | Hidden dialog only. The end screens of a match: `mpui_paint_result.cpp`, `adventureresult.cpp` |
| **Objectives** (F8), **Diplomacy** (F5), **Chat** | DLL windows over `Notes.ini`, `Diplomacy.ini`, `IngameChat.ini` (`objectivesui.cpp`, `diplomacyui.cpp`, `chatui.cpp`) | the INIs | Hidden dialogs only |
| **Additional content** (the content manager), update, support, league drop/search | DLL only; there is no game dialog behind (`modui*.cpp`, `updateui.cpp`, `support.cpp`) | none | No |
| **In-match HUD: command bar, info bar, selection panels, queues, minimap frame** | **Engine**, from `gameini/cmdbar/*.ini` and `gameini/infobar/*.ini` (`cmdbar<Race>.ini`, `infobar_<race>.ini`, `frames.ini`, `empty_<race>.ini`, opened at `005e80c0`, `006b29c0`, `006cc5b0`) and `gameres/cmdbar/**`, `gameres/infobar/**`. The DLL widens the bars on big screens (`vfs.cpp:489-530`, `OpenBarArt`, `OpenBarIni`) and paints key plates, health bars and the quick icons over them (`game/controls.h`, `chatui.h`). Minimap frame: **unknown** (a `MiniMap.ini` string is in the exe; no code of ours touches it) | `gameini/cmdbar/*`, `gameini/infobar/*`, `gameres/cmdbar/**`, `gameres/infobar/**`, `data/interface/cmdbar/frames.ini` | **Yes**: loose files (a civilization's own names, `CMDBARGREECE.BMP`; the game's names, a ruleset's class 2), and patches (always applied: `patchwalk.cpp:16-19`) |
| **Loading screens** | No picture of their own: the screen keeps the last frame until the match is painted (`game/loadcurtain.cpp:11-30`). The game's splash (`splash.ini`, `endsplash1/2.ini`) is switched off at start (`hooks/tweaks.cpp:537-539`, `kShowSplash`) | `splash.ini`, `endsplash*.ini` | No (**proven** for the splash). Tips on a loading screen: no code of ours draws them, **unknown** whether the game does; `sdk/languages.md` now says tips are a page of the help |
| **Editor** | **Engine** (`editorini/**`, `editorres/**`, the `Adv*.ini` dialogs) behind *Editor* of the main menu (0x1008, `mainmenuui.cpp:45`) | `data/interface/editor/**`, `ui/editor/**` | **Yes**. The Greek ports patch `ITEMICONS.INI` and `UNITICONS.INI` of the editor's combos |
| **Message boxes** (`okmsgbox`, `YNMsgBox`, `confirm`, `TransErr`) | **Engine** where the game opens them (15 callers of `TransErr`, 6 of `okmsgbox`). The DLL has its own boxes for its screens (`ModUiAsk`) | `menuini/okmsgbox.ini`, `menuini/confirm.ini`, `ui/menu/*` frames and buttons through `template.ini` | **Yes, the only menu art a player can still see from the game's own set** (**predicted**: which boxes still show, **unknown**; check by provoking one, e.g. a failed load) |

**The lesson of the main menu.** "Hidden dialog, loaded and covered" was a reading, and for the main menu the game refuted it. The same reading is still all that backs the rows above for options, saves, profile, lobby, conquest and the rest: a patch of a mod can bring back a piece of the engine's dialog there too, and nobody has looked (§6, open). What each of those dialogs hides is the DLL's job (`mainmenuui.cpp` hides by id; the others take their buttons), not something a mod's patch is stopped from changing.

What the table says: of the "menu skin" of #55 (INIs, `UI\MENU` art, backgrounds, logos, lobby pages), what is left on screen is the **message boxes**, the **editor** and the **HUD**. The last two are not the menus the issue was about.

## 2. What a "skin" can still mean, and what was built

### 2.1 (a) The game's engine-drawn screens: real, tiny, not built
Message boxes and the editor. A skin layer (`skins/<id>/`) for them would carry `menuini/okmsgbox.ini`, `confirm.ini`, `template.ini` and the `ui/menu` buttons and frames, for screens the player meets a few times. **Decided: not built** (option A, §5). `template.ini` is what lets them follow the screen size (`vfs.cpp`, `OpenMenuTemplate`, `NameTemplateBySize`).

### 2.2 (b) The theme of the DLL screens: decided, built, tested in game
What exists (PR #97, tint in #103). Everything here is **proven** by reading unless marked:
- **Declaration.** `mod.json` `themes`: a list of `{id, path}`, `path` inside `themes/` (`src/mods/themes.h`: `ThemeDecl`, `ThemeResolve`, `IsThemePath`; read in `mods_manifest.cpp:235`). The folder `themes/<id>/` holds `theme.json` (an `accent`, colours by the names of `core/palette.h`, typefaces), `logo.png`, `isotype.png`, `backdrop.jpg` or `.png`, `.ttf` files; every file is optional (`themes.h`: `kThemeFile`...). The plan's sketch had `backdrop-map.jpg`, `logotype-light.png` and a short token list; the built format is smaller in names and wider in tokens.
- **Cosmetic only.** A theme is never mounted into the game's file system and never counts as gameplay: its files are left out of the package's loose files (`mods_manifest.cpp:386`), the gameplay hash, the lobby's mods line and the room key (`tests/test_themes.cpp`). This settles the §4.4 worry about a `skins/` folder being scanned as root files.
- **Choice is the player's.** *Theme* combo in Options > Game > Interface (`optionsui_view.cpp:468-471`), shown only when an active package has a theme; stored as `<package id>/<theme id>` in `[Game] Theme` (`core/config.h:82`), not in `ModProfile`. A key whose package is not loaded is kept and not used, with a log line (`ui/theme.cpp:282`).
- **Default at start.** With a mod enabled and no theme chosen, the default look shows (the main-menu immunity above; **tested in game**).
- **Hot-applied.** `theme::Apply()` runs on the render thread at the start of each frame that draws the interface (`app/render.cpp:579`) and is the only writer of the `pal::` colours and typeface names (`uikit.h:105-117,137-140`); painters reload art on `Serial()`. **Tested in game** (changes under the open screen, Cancel puts it back).
- **Main menu.** The chosen theme's backdrop shows on the main menu (`kThemeMenuBackdrop` on, `mainmenuui_view.cpp:46,458`) with a scrim for legibility (`ui/scrim.h:22`; headers of the full screens too, `fullscreen.cpp:256`). **Tested in game.**
- **Tint (PR #103).** The brand's red logo and isotype are recoloured to the theme's accent at load time (`ui/brandtint.h`, `mainmenuui_view.cpp:176-184`) unless the theme ships its own picture. **Tested in game.**
- **Caesar's theme** is `community-mods` PR #71 (its state is not checked here). A neutral example is `sdk/examples/theme-example`; the format is in `sdk/themes.md`.
- **What a theme does not reach** (**proven**, see `docs/plans/themes-in-game-checklist.md`, "What is known not to follow a theme"): colours written as `RGB(...)` outside the palette (the checklist counts 149 lines at its commit; this tree has about 110 by a simpler count, so do not quote either as exact), the few typefaces asked by name (`controlsui.cpp`, `modui_spectator.cpp`), and everything the engine draws.
- **Still unknown:** the look on screens nobody opened with a theme (see the checklist's table), and whether a theme with very light art stays readable beyond the two screens tested.

### 2.3 (c) In-game interface art: real, and it is not a skin
Command bar, info bar, queue frames, icons: engine-drawn, mounted per race or per match (`sdk/rulesets.md` *Images*), covered by the classes of *Where art, sounds and texts go*: a civilization's own names are class 1 (root), the game's own names are class 2 (a ruleset). Patches to `data/interface/**` always apply (`patchwalk.cpp:16-19`; `sdk/rulesets.md:162`), **which includes the HUD's `cmdbar/frames.ini`**. The exemption comment still says "until the skins exist" (`patchwalk.cpp:16`, `rootrules.h:24`, `sdk/rulesets.md:134,162`): **not reworded yet** (§4.5, open question 9).

### 2.4 (d) Language-dependent files: the language's, not the skin's
`help.xml` (+ pictures), `credits.txt` and now `tips.xml` are read (§1) and belong to the language (`local\<language>\`, `sdk/languages.md:93-104`, answered in Asvr's port `extras/asvrmod-vii-civs/NOTES.md:245-258`). `tips.xml` is a page of the help screen: the game's own file first, then each active package's, merged (`sdk/languages.md:178-190`; **tested in game**). `RootIsMenuSkin` still lists `tips.xml` and `help.xml` among "menu skin" files (`rootrules.cpp:44`), which only keeps them out of "global in-game file in a root"; **proven**, harmless, to be reworded with §4.5.

### 2.5 Verdict by meaning

| Meaning | Verdict |
|---|---|
| (a) engine-drawn menu screens | Real, small (message boxes, editor). **Not built**, no demand |
| (b) DLL theme | Real. **Built** (#97, #103), tested in game; issue #96 stays open for the rest |
| (c) in-game interface art | Real, already has a home (root / ruleset). Not a skin |
| (d) language files | Real, belongs to the language; tips now show |
| Main menu INIs, patches and pictures | **Not a mod's.** Always the game's (#97); a theme is the way in. Tested in game |
| INIs and BMPs of options, saves, profile, lobby, conquest, adventures, credits | **Dead by reading** (loaded, covered), not run in game; see the lesson in §1 |

## 3. Per big mod

**Counts are from the plan's first reading and were not redone for this update** (they are of the local tree on that day; **proven** then, not re-checked now). Counted in `community-mods/ported/<id>/` on this machine (`ported/` of the big mods is not in git, `docs/BIG-MODS.md`: counts are of the local tree; where `extras/<id>/NOTES.md` says something else it is noted). Paths case-insensitive. "Menu INIs" = patches (`patches/menuini/*`, `patches/DATA/INTERFACE/MENU/*`) unless "whole". "Live" = still reaches a player's screen, from §1. Since #97 the main-menu INIs, their patches and the shell pictures (`MenuBackground*`, `Logo*`, `Menu_16_9`, `Menu_4_3`) are dead by rule, not by reading: the game ignores them and logs it (**tested in game** with Caesar).

| Port | Menu INIs | `UI/MENU` art | `CurrentLang` pictures | Language / help | Dead (shadowed or covered) | Live | Lost on the players' screens |
|---|---|---|---|---|---|---|---|
| greek-mod-1-8 | 2 (`DATA/INTERFACE/MENU/MAINMENU.INI`, `TEMPLATE.INI`) | 24 | 5 (`ADVENTUREDEFAULT`, `LOGO`, `MENUBACKGROUND`, `MENU_16_9`, `MENU_4_3`) + 4 in `old/` | `local/{italian,spanish}/CREDITS.TXT`, 34 in `ui/help` | all 24 art, 4 pictures that are shell or covered (`MENUBACKGROUND`, `MENU_*`), the 2 INIs (the path is `data/interface/menu/`, but the game opens `menuini/...`: a patch applies only under the exact name, `cgwar` NOTES.md:61; **unknown** whether it ever applied: look for `patch: ... menuini/mainmenu.ini applied` in a log) | credits, `ui/help` | Nothing new: the main menu has been the brand one since 1.2.0 (**predicted**) |
| greek-mod-2-3 | 13 | 24 | 5 + 4 in `old/` | credits 2, 34 `ui/help` | same | same | same |
| greek-mod-2-5-3 | 13 | 24 | 6 (+`CONQUERBACKGROUND`) + 3 in `old/` | credits 2, 34 | same, `CONQUERBACKGROUND` too | same | same |
| greek-mod-2-6-1 | 13 (12 `menuini` + `data/interface/menu/TEMPLATE.INI`) | 24 | 6 + 3 in `old/` | credits 2, 36 | same | same | same |
| greek-civilization-mod (4.2) | 20 | 28 | 6 (`...Imperivm`, `menu_16_9`, `ConquerBackground`...) | `currentlang/credits.txt`, `Local/english/{HELP,TIPS}.XML`, 38 `ui/help` | all but the language files | credits, help, `ui/help`; `Local/english/TIPS.XML` unknown | same |
| cgwar | none | 0 | 3 (`MENUBACKGROUND`, `MENUBACKGROUNDIMPERIVM`, `... ORIG`) | none | all 3 (`MENUBACKGROUND*` is the shell) | none | nothing |
| mci | none here (`NOTES.md:95,103` names `MPGAMEMENU.INI` and `UI/MENU/BONUSES.BMP`, `FOOD.BMP`, `PEOPLE.BMP`: **not in this tree**, re-check the package) | 0 | 3 (`GAMESPYBACKGROUND`, `MENUBACKGROUND`, `MENUBACKGROUNDIMPERIVM`) | 55 `ui/help`; `local/spanish/{HELP,TIPS}.XML` per NOTES.md:96, **not in this tree** | `MENUBACKGROUND*`, `GAMESPYBACKGROUND` | `ui/help` | nothing |
| community-mod-civs | 11 (10 `menuini` + template) | 3 (`CHATBUTTON1-3`) | 1 (`CONQUESTDEFAULT`) + `UI/INTERFACE/{MENUMOD,MENUMOD2,MENUMODSASH,CURRENTLANG/ADVENTUREDEFAULT}.BMP` (4) + 30 lobby pages `Local/<lang>/UI/MENU/B1F..B10F.BMP` | 1 `ui/help` | the 11 INIs, `CHATBUTTON*` (chat is the DLL's, `chatui`), the 4 `UI/INTERFACE` pictures, the 30 pages (no reader, §1) | **`CONQUESTDEFAULT.BMP`** (`greatbattles.cpp:390`), `ui/help` | The mod's lobby information pages and menu art (it did show before 1.2.0; **predicted** gone now) |
| caesar-mod-civs | 15 (14 `menuini` + template) | 34 (25 replace the game's, 9 new: `MENUBACKGROUND`, `LOGO`, `ADVENTUREDEFAULT`, 6 `PROFILEICONS/*`) | 0 | `Local/english/{HELP,TIPS}.XML`, 140 `ui/help` | the INIs, 28 art files | help, `ui/help`, `Local/english/TIPS.XML` (unknown), `PROFILEICONS` (unknown) | The conquest layout fix (`NOTES.md:96`) is moot if the DLL draws the map (**predicted**). The risk of its `MAINMENU.INI` patch (it rewrites `[MainMenu Objects]` whole, `NOTES.md:102`) is gone: the patch is skipped (§0.1, **tested in game**). Its identity now goes through its theme (`community-mods` PR #71) |
| asvrmod-vii-civs | 2, **whole files** (`MAINMENU.INI`, `MENUBACK.INI`) | 20 | 5 (`CREDITS`, `GENERALS`, `MENUBACKGROUND`, `titulo`, `titulo3`) | `local/{spanish,english}/{HELP,TIPS}.XML`, 90 `ui/help` | both INIs and `MENUBACKGROUND` (shell: log line), the other pictures and art | `local/*/HELP.XML`, `ui/help`; `TIPS.XML` unknown | The one skin the maintainer saw **working in game** (2026-10-31, `NOTES.md:262`), before the redesign: the clearest loss, a main menu in the mod's look. Gone by rule since #97 (its `MAINMENU.INI`, `MENUBACK.INI` and `MENUBACKGROUND` are the shell); a theme can carry the look back (no Asvr theme exists, **unknown**) |
| imperivm-legacy | 14 | 2 (`BONUSES`, `SCOUTS`) | 6 (`ADVENTUREDEFAULT`, `CONQUESTDEFAULT`, `LOGO`, `MENUBACKGROUND`, `MENUDECORELCHE`, `MENUDECORSWORD`) | none | INIs, `BONUSES`, `SCOUTS`, 5 pictures | **`CONQUESTDEFAULT.BMP`** | menu decorations (`NOTES.md:68,106`, "the menu looks right", before the redesign) |
| mediterranevm-3-6 | 14 | 0 | 3 (`ADVENTUREDEFAULT`, `LOGO`, `MENUBACKGROUND`) | none | INIs, 3 pictures | none | menu panel and logo (`NOTES.md:43-52`, seen working 2026-11-01, before the redesign) |
| mediterranevm-alpha | none | 0 | 1 (`MENUBACKGROUND`) | none | all | none | nothing |
| greek-mod-terrains, la-reconquista-de-* | none | 0 | 0 | none | none | none | nothing |

What the table proves (counts of the first reading): the five Greek lines, Caesar, Asvr, Legacy and Mediterranevm 3.6 together carry **100 menu INI files, over 200 `UI/MENU` and `CurrentLang` pictures and 30 lobby pages** (summed from the table) that no screen shows. For the main menu's files that is now **tested in game**; for the rest it is **predicted**.

**Still shipped on purpose (decision: the ports keep their dead menu files for now).** Nothing was removed from any port. The files the game ignores or covers stay in the packages so that nothing changes for players while the rest is decided, and so a package still works on a build older than #97. The files that are **live** and must stay in any later clean-up: `CONQUESTDEFAULT.BMP` (`greatbattles.cpp:390`; Community and Legacy), `help.xml` and `ui/help/**`, `tips.xml` (now shown in Help > Tips), `credits.txt` in `currentlang/` and `local/<lang>/`, and Caesar's `PROFILEICONS` (**unknown**: whether the profile screen shows them). `menu_16_9.bmp`, `menu_4_3.bmp` and the `old/` pictures of the Greek ports are shell pictures now, so dead by rule. The ports' **menu INI patches other than the main menu's** still apply to the hidden dialogs (§4.2).

## 4. Interactions, as they stand

### 4.1 #56 (sized template patches ignored)
- **Fixed in code** (**proven**): `OpenSizedTemplate` calls `OpenImpl(base...)` (`vfs.cpp:681`), so the chosen file, patches and hidden files apply. PR #57 (merged 2026-11-02) said it had not been tried in game; `sdk/CHANGELOG.md:49` lists it under *Unreleased*. The issue is **still open**. Close it after one in-game run with a mod that patches `template.ini` (Greek 2.6.1): **unknown** until then.
- Which screens use `template-<w>x<h>.ini`: every menu INI opened under `menuini/` or `data/interface/menu/`, because `OpenMenuIni` renames `TmplIni=` when `MenusFollowScreen()` is true (`vfs.cpp`, `NameTemplateBySize`). That is the hidden dialogs of every DLL screen plus the message boxes; visible ones: the message boxes (**predicted**).
- **Interaction, predicted**: `MenusFollowScreen()` decides from `menuini/mainmenu.ini` and `menuini/template.ini` read through the game's file system. Since #97 the main-menu INI is the game's own (plus the game's built-in patches), never a mod's loose copy or patch, so a port whose main menu was "laid out in fixed pixels" (Mediterranevm, #56 text) no longer makes `MenuLayoutIsFixed` true. Check in game: log line `display: menu layout: ...` with Mediterranevm 3.6 active.

### 4.2 Per-pair *Use the files of X* (`ModOverlap`, `kUseFiles`): not changed
- Machinery: `ClashesOf` pairs, `choosable` when the pair shares cosmetic files only (`modclash.cpp:201`), applied at the next mount. It is still offered for menu files (the 24 `UI/MENU` buttons Greek 1.8 and Asvr share, `asvrmod-vii-civs/NOTES.md:274`) where the choice has no visible effect (**predicted**). Seam to close it: the `kClashCosmetic` classification (`modclash.cpp:22,106`). **Not built**; the pair is still `choosable` (`modclash.cpp:201`, **proven** unchanged).
- Themes do not touch this: their files are left out of the loose files (§2.2), so they never clash.

### 4.3 Rulesets and the hot switch
- Menu INIs, `commonini`, `data/interface` (except the bars, help, `ranks.xml` and the editor's, read each time: #59) and every `ui/` folder that is not a match's or the menu pictures stay **read once** (`HotSwapReadOnce`, `mods/hotswap.cpp`), so a layer with them restarts (`sdk/rulesets.md`). An engine-drawn skin could not hot-apply, one more reason for not building A.
- A **DLL theme does** hot-apply (§2.2, **tested in game**). A theme is not a ruleset: the host does not choose it.

### 4.4 Lobby and hash
- Themes are outside the gameplay hash, the lobby's mods line and the room key (§2.2; `tests/test_themes.cpp`). The choice is per player, in `[Game] Theme`, not in `ModProfile`. **Proven** by reading and by those tests; not tried between two PCs.
- The old worry (a `skins/` folder scanned as root loose files) is closed for `themes/` (`mods_manifest.cpp:386`). A `skins/` folder does not exist and is not planned.

### 4.5 The interface-patch exemption: open
`PatchWalk` still always applies patches under `data/interface/` (`patchwalk.cpp:16-19`), the comments still say "until the skins exist" (`patchwalk.cpp:16`, `rootrules.h:24`, `sdk/rulesets.md:134,162`) and `RootIsMenuSkin` is unchanged (`rootrules.cpp:39`). **Proven**. The exemption stays for HUD and editor as cosmetic; the wording is not updated yet. The main menu's patches are the one exception, handled before this (`patchwalk.cpp:33`). Decision left: question 9.

### 4.6 Content manager and Options
The player's choice is an **Options** row, *Game > Interface*, after *Language* (`optionsui_view.cpp:468-471`), only shown when an active package has a theme. The package's card lists `Theme "<id>" ignored: ...` for a bad declaration (`mods_manifest.cpp:247-257`). A "Theme: X" line on the card was not built (**proven** by absence; not asked for).

### 4.7 Validator, SDK, examples
- **Built with #97**: the validator checks a theme's declaration, `theme.json`, pictures (4096 px), font files and text contrast; `sdk/themes.md`, `sdk/examples/theme-example`, and `sdk/CHANGELOG.md:14-17`.
- **Not done**: `validate-mod.js:361` still warns "menu skin file in a ruleset layer: it belongs to a skin", `assetclass.js` still has `MENU_SKIN` (`:18`), and `sdk/rulesets.md:134,142,162,170` still promise a skin "that is not there yet". **Proven** by grep. No dead-file warning exists.
- Tests that exist: `tests/test_menuart.cpp`, `test_themes.cpp`, `test_themes.js`, `test_brandtint.cpp`, `test_tipsdoc.cpp`, `test_rootpatches.cpp`, `test_assetclass.js`. Whether `test_menuart.cpp` covers the new pictures was not read for this update.

## 5. Options: what was decided and built

| | A) skin layer for what is still engine-drawn | B) theme packs for the DLL UI | C) drop skins | D) hybrid |
|---|---|---|---|---|
| What | `skins/<id>/` for message boxes, editor, HUD frames | `themes/<id>/`: palette, art, typefaces, player's choice | the SDK says the menu is the DLL's | C for the menu files, B for identity |
| Outcome | **Not built.** Machinery for screens almost nobody sees, restart on every change | **Built** (#97, #103), tested in game, #96 open | Only partly: main menu shell yes, SDK wording and ports no | **This is what exists** |

### Decision record
1. **DLL screens are permanent.** No "classic menus" switch (maintainer). The only fallback is a failure (`mainmenuui.cpp:87`).
2. **#55 closed as superseded.** Narrow part: #96.
3. **The main menu's shell is always the game's, patches included** (#97): former question 5, decided yes. The risk it closes was real, not hypothetical (§0.1).
4. **A mod shows itself through a theme**, chosen by the player, default at start (#97), tinted logo (#103).
5. **The ports keep their dead menu files for now** (§3); the clean-up (old PR 5) is deferred, not cancelled.
6. **Tips are the language's and show in Help > Tips** (#104).
7. **Not decided**: how far a mod may recolour the UI (7), visual identity beyond the pilot (6), HUD patches (9), message boxes (10), loose pictures (11): §6.

### What was planned against what happened

| Old PR | Plan | State |
|---|---|---|
| 1 | `docs(sdk)`: retire the menu skin | **Partly.** Main menu and themes documented (`sdk/CHANGELOG.md:14-17`, `sdk/themes.md`); `rulesets.md` and the comments in §4.5 not reworded |
| 2 | validator warns on dead menu files | **Not done** (§4.7) |
| 3 | patches to the shell INIs follow the shell | **Done, wider than planned** (#97): INIs, patches and pictures. Main-menu immunity **tested in game** |
| 4 | dead paths are not choosable | **Not done** (§4.2) |
| 5 | ports drop dead files | **Deferred by decision** (§3) |
| 6 | themes (B) | **Done** (#97, #103); Caesar's theme is `community-mods` #71 |
| new | Help row with Tips | **Done** (#104), not in the plan |

## 6. Questions: answered and still open

### Answered

- 1. DLL screens permanent, no classic switch: **yes**.
- 2. #55: **closed as superseded**; narrow part in #96 (open).
- 3. #56: fixed in code (#57); **open until an in-game check** with a mod that patches `template.ini`.
- 4. Ports drop dead files: **not now**; they keep them (§3).
- 5. Patches to the main-menu INIs skipped: **yes** (#97).
- 8. Does `tips.xml` show anywhere: **yes**, Help > Tips (#104, #101 closed), tested in game. On a loading screen: still unknown (§1).

### Still open

- 6. **Does a mod's identity show on the DLL's main menu beyond the pilot?** **[visual]** Caesar's theme (backdrop, logo, palette) is the pilot. Other mods have none; Asvr's old main-menu look has no theme (**unknown**).
- 7. **How far may a mod recolour the UI?** **[visual]** Today `theme.json` accepts any palette name; the validator only warns on contrast. Suggested earlier: accent, logo, backdrop only. Not decided.
- 9. **Do the HUD INIs (`gameini/cmdbar`, `infobar`) keep their always-apply exemption?** Suggested: yes, reword it to "the HUD is cosmetic" (§4.5).
- 10. **Which message boxes does the game still show?** Provoke one (a failed load) with Asvr's `UI/MENU` active. If its buttons show, `UI/MENU` is live for that. **Unknown.**
- 11. **The loose pictures of the Greek ports** (`menu_16_9.bmp`, `menu_4_3.bmp`, `old/`): they are shell pictures by rule now, but nobody has checked whether they are the game's own pictures for another screen. Check the game's pak index (the one `sdk/rulesets.md:142` reads) before any removal.

## 7. What was and was not tried

- **Tested in game by the maintainer** (reported, not attached here): the main menu with Caesar active is the same as with no mod and logs the skipped patches; themes (choice in Options, hot-apply, default at start, the backdrop and scrim on the main menu); the brand tint; the Help row and Tips.
- **Proven by reading** at `158aaf6c`: every file:line above, the exemption wording (§4.5), the validator and `rulesets.md` still speaking of a skin (§4.7), `choosable` unchanged (§4.2), `OpenImpl` in #56's fix.
- **Not run by this update**: no DLL built (no Windows build here), no game started, no test run, no per-port count redone (§3 is from the first reading), `community-mods` not opened, no check of the state of PR #71. `node tools/check-sdk.js` and `node tools/check-conventions.js` were run on the branch after the rewrite and pass (they do not read this file's claims).
- **Unknown**: #56 with a mod that patches `template.ini`; whether the other dead dialogs leak the way the main menu did (the lesson in §1); message boxes (10); Asvr, Community and Legacy with themes; `PROFILEICONS`; tips on loading screens; the lobby between two PCs with a theme active.
