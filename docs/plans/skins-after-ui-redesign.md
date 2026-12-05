# Menu skins after the UI redesign (#55)

What this is: a plan, not code. Issue #55 (*a package carries its menu skin as an optional layer the player chooses*) was written on 2026-10-31 and rewritten on 2026-11-09, when the menus were the game's own screens. Since then 1.2.0 redrew them. This document checks what a "skin" can still mean, what the big mods ship for it, and what to build (or not). **Nothing here was run in the game.** Every file:line is at `ddd7b471` (the tip of the stacked #59 PRs, `feat/hot-switch-mp-recheck`). Three marks are used: **proven** = by reading the code or the files; **predicted** = a reading that only the game can confirm; **unknown** = nobody has looked, with what to check.

Nothing was changed on GitHub: no comment on #55 or #56.

## 0. What changed, in seven lines

1. Every menu screen a player walks through is now drawn by the DLL **over** the game's own dialog, which stays open and covered underneath and "does the work" (`src/ui/optionsui.cpp:746-770`, `src/game/options.h`, `src/game/credits.h`, `src/game/profiles.h`, `src/game/greatbattles.h`, `src/game/conquest.h`). The game's INIs and BMPs for those screens still load; nobody sees them (**proven** that they load and are covered; **predicted** that no pixel of them shows).
2. The main menu goes further: `IsMenuShellFile` makes `mainmenu*.ini`, `menuback*.ini` and `CurrentLang/MenuBackground*.bmp` always the game's (`src/mods/menuart.h:15-20`, `menuart.cpp:390-406`, `mods_mount.cpp:43`, `vfs.cpp:980`). **Patches** to the same files are not covered by that guard (`vfs.cpp:1022` runs `PatchHas` whatever `menuShell` says), so the rule is half applied (§2.3).
3. The look of the DLL screens has **no theming seam**: the palette and the typefaces are `constexpr` (`src/ui/uikit.h:104-123`, 3037 uses of `pal::` in 69 files), and the brand art is read from a fixed folder next to the exe with WIC, not through the game's file system (`src/ui/brandart.cpp:16-27`, `mainmenuui_view.cpp:326`, `fullscreen.cpp:172,195`), so no mod file can reach it (§2.2).
4. **#56 is fixed in the code.** `OpenSizedTemplate` now opens the base template through `OpenImpl` (`vfs.cpp:679`), merged as PR #57 on 2026-11-02, and the SDK changelog lists it under *Unreleased* (`sdk/CHANGELOG.md:44`). The issue is still open. What it fixed now only reaches dialogs that are covered (§4.1).
5. Of the thirteen big-mod ports checked, **none ships a menu file that is both live and a "skin"**. What they ship is dead (shadowed or covered), except a few files that are really read: `ConquestDefault.bmp`, `help.xml` and its pictures, `credits.txt` (§3).
6. The per-pair *Use the files of X* choice still lists shared menu files (the 24 `UI/MENU` buttons that Greek 1.8, Asvr, Caesar... share), where choosing has no visible effect (**predicted**, §4.2).
7. **Recommendation: D, the hybrid, leaning on C**: retire "menu skin" as a feature, tell modders and the ports what is dead, close the real gaps (patch guard, phantom clash choices), and keep "theme packs" for the DLL UI as a separate, later, maintainer-decided issue. Do not build A (§5).

## 1. Inventory: every screen the player sees

"Drawn by": **DLL** = the DLL paints it over a dialog of the game that stays underneath; **engine** = the game paints it from its INI and BMPs; **mixed** = both are visible. "Reaches it today" = whether a file or a patch of a mod changes what the player sees on that screen.

The names of the game's INIs and the code that opens each come from the research export (`imperivm-iii-research/export/strings.tsv`, the address in the second column is the function that opens it).

| Screen | Drawn by | Files it reads that a mod could replace | Reaches it today |
|---|---|---|---|
| **Main menu** and its **single player** submenu | DLL (`mainmenuui_view.cpp`, `Paint` at :322 on). The game's dialog (`menuini/mainmenu.ini`, opened at `006d8c50`) is kept to take its buttons by id, hide them and read their labels (`mainmenuui.cpp:128-146`, `Sync` :184) | `menuini/mainmenu.ini`, `menuini/menuback.ini`, `CurrentLang/MenuBackground*.bmp`, `Logo*.bmp`, `CurrentLang/tips.xml` (read by the main menu code, string `007e30dc`), `ui/menu/*.bmp` | **Loose files: no**, passed over (`mods_mount.cpp:43-48`, `vfs.cpp:980-1003`; log `main menu: a content pack's X is not used`). **Patches: yes, to the hidden dialog** (`vfs.cpp:1022`). It changes what the DLL draws only through the buttons: a patch that drops or renames a button drops or renames a row (`TakeButtons` skips a button that does not exist, :133; labels come from the dialog, :157,206). If none of the buttons is found the DLL gives up and the game's own buttons show over the patched layout (`Fail`, :81-93). The brand art and fonts: no (§2.2) |
| **Options** (Video, Sound, Game, Controls tab) | DLL, full screen from the menu, window in a match (`optionsui.cpp:746-770`, `optionsui_view.cpp`); the game's dialog (`menuini/gameoptions.ini`, `006e73c0`) does the work | `menuini/gameoptions.ini`, `ui/menu/*` | Patch: to the hidden dialog only. Files: covered |
| **Help** (F1) | DLL window over the game's help (`gameini/Help/Help.ini`, `006bb7f0`). It lays out `currentlang/help.xml` and the pictures the game gives it (`helpui.cpp:396-420`, `src/game/helpdialog.h:19`) | `currentlang/help.xml` or `local/<lang>/help.xml`, `ui/help/*.bmp` | **Yes, and it is the one real route**: the document and the pictures come through the game's file system, so a mod's `help.xml` and its pictures show (`sdk/languages.md:93,104`) |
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
| **Loading screens** | No picture of their own: the screen keeps the last frame until the match is painted (`game/loadcurtain.cpp:11-30`). The game's splash (`splash.ini`, `endsplash1/2.ini`) is switched off at start (`hooks/tweaks.cpp:537-539`, `kShowSplash`) | `splash.ini`, `endsplash*.ini` | No (**proven** for the splash; **unknown** whether `tips.xml` shows on a loading screen: `sdk/languages.md:93` says so, no code of ours draws it) |
| **Editor** | **Engine** (`editorini/**`, `editorres/**`, the `Adv*.ini` dialogs) behind *Editor* of the main menu (0x1008, `mainmenuui.cpp:45`) | `data/interface/editor/**`, `ui/editor/**` | **Yes**. The Greek ports patch `ITEMICONS.INI` and `UNITICONS.INI` of the editor's combos |
| **Message boxes** (`okmsgbox`, `YNMsgBox`, `confirm`, `TransErr`) | **Engine** where the game opens them (15 callers of `TransErr`, 6 of `okmsgbox`). The DLL has its own boxes for its screens (`ModUiAsk`) | `menuini/okmsgbox.ini`, `menuini/confirm.ini`, `ui/menu/*` frames and buttons through `template.ini` | **Yes, the only menu art a player can still see from the game's own set** (**predicted**: which boxes still show, **unknown**; check by provoking one, e.g. a failed load) |

What the table says: of the "menu skin" of #55 (INIs, `UI\MENU` art, backgrounds, logos, lobby pages), what is left on screen is the **message boxes**, the **editor** and the **HUD**. The last two are not the menus the issue was about.

## 2. What a "skin" can still mean

### 2.1 (a) The game's engine-drawn screens: real but tiny
Message boxes and the editor, as above. A skin layer (`skins/<id>/`) for them would carry `menuini/okmsgbox.ini`, `confirm.ini`, `template.ini` and the `ui/menu` buttons and frames, for screens the player meets a few times. **Real, small, hard to see.** `template.ini` is what lets them follow the screen size (`vfs.cpp:457-474`, `607-620`, `688-700`).

### 2.2 (b) The theme of the DLL screens: real, new, no seam today
- Colours: one namespace, `pal`, `constexpr COLORREF` (`uikit.h:104-117`). 3037 uses in 69 files, plus 134 literal `RGB(` outside it (16 in `chatui_view.cpp`, 10 in `profileui_view.cpp`, 10 in `mpui_paint_ranked.cpp`...), and one `constexpr` that builds on `pal` (`chatui_view.cpp:29`). The header says it is "the one place that defines the colours": true for 96 % of the uses.
- Typefaces: `pal::kFontBody` and the others, `constexpr`, and the five brand files loaded from `imperivm-resurrected\typefaces` with `AddFontResourceExW` (`uikit.h:119-123, 902-926`); fonts are cached for good by (face, size, scale) (`uikit.h:932-958`).
- Brand art: `isotype.png`, `logotype-light.png`, `backdrop-map.jpg` in `imperivm-resurrected\brand`, loaded once (`mainmenuui_view.cpp:322-329`, `fullscreen.cpp:172,195`). If the main menu's two files are missing it gives up and the game's buttons show (`mainmenuui.cpp:186-189`).
- None of it goes through the game's file system, so **no package file reaches it today** and a mod cannot rename it, patch it or hide it. A theme would be a DLL feature, not an engine layer.
- What it would take: make `pal::` values mutable (C++17 `inline` variables keep the 3037 call sites as they are; the one `constexpr` and the font tables change), reset the one-shot art flags and the font cache when the theme changes, and read the theme from a package folder with `LoadPicture` (WIC already reads any absolute path, `brandart.cpp:35-52`). It can **hot-apply**: the screens repaint every frame (`OptionsUiDraw` etc.); nothing the engine owns is involved (**predicted**; the caches to flush are the font cache and the one-shot art states, the premultiplied league bitmaps keep their own colours).
- A precedent for the choice being the player's alone and not in the profile: `[Game] AllyPalette` ("0 classic, 1 for colour blindness, 2 the player's own", `core/config.h:79`).

### 2.3 (c) In-game interface art: real, and it is not a skin
Command bar, info bar, queue frames, icons: engine-drawn, mounted per race or per match (`sdk/rulesets.md` *Images*), already covered by the classes of *Where art, sounds and texts go*: a civilization's own names are class 1 (root), the game's own names are class 2 (a ruleset). Patches to `data/interface/**` always apply (`patchwalk.cpp:16-19`; `sdk/rulesets.md:162`), **which includes the HUD's `cmdbar/frames.ini`**: the exemption was written "until the skins exist" and today it also covers live HUD files (§4.5).

### 2.4 (d) Language-dependent files: real, and already language's, not skin's
`help.xml` (+ pictures) and `credits.txt` are read (§1). `tips.xml`: the engine's main menu reads it and the DLL's main menu does not draw it, so on the main menu it is **predicted dead**; whether it shows on a loading screen is **unknown**. `sdk/languages.md:93-104` already treats them as language files (`local\<language>\`), with English lacking both. The issue's open question ("is `CurrentLang\TIPS.XML` part of a skin or of the language?") has the answer already in the SDK and in Asvr's port (`extras/asvrmod-vii-civs/NOTES.md:245-258`): **the language's**.

### 2.5 Verdict by meaning

| Meaning | Real? |
|---|---|
| (a) engine-drawn menu screens | Real, small (message boxes, editor) |
| (b) DLL theme | Real, **new**, needs a DLL seam; not what #55 describes |
| (c) in-game interface art | Real, already has a home (root / ruleset), not a skin |
| (d) language files | Real, belongs to the language |
| INIs and BMPs of main menu, options, saves, profile, lobby, conquest, adventures, credits, help screens | **Dead** (loaded, covered) |

## 3. Per big mod

Counted in `community-mods/ported/<id>/` on this machine (`ported/` of the big mods is not in git, `docs/BIG-MODS.md`: counts are of the local tree; where `extras/<id>/NOTES.md` says something else it is noted). Paths case-insensitive. "Menu INIs" = patches (`patches/menuini/*`, `patches/DATA/INTERFACE/MENU/*`) unless "whole". "Live" = still reaches a player's screen, from §1.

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
| caesar-mod-civs | 15 (14 `menuini` + template) | 34 (25 replace the game's, 9 new: `MENUBACKGROUND`, `LOGO`, `ADVENTUREDEFAULT`, 6 `PROFILEICONS/*`) | 0 | `Local/english/{HELP,TIPS}.XML`, 140 `ui/help` | the INIs, 28 art files | help, `ui/help`, `Local/english/TIPS.XML` (unknown), `PROFILEICONS` (unknown) | The conquest layout fix (`NOTES.md:96`) is moot if the DLL draws the map (**predicted**); **risk**: its `MAINMENU.INI` patch rewrites `[MainMenu Objects]` whole (`NOTES.md:102`): if it drops a button the DLL menu shows no row for it (**predicted**; check that *Additional content* and *Options* are in the menu with Caesar active) |
| asvrmod-vii-civs | 2, **whole files** (`MAINMENU.INI`, `MENUBACK.INI`) | 20 | 5 (`CREDITS`, `GENERALS`, `MENUBACKGROUND`, `titulo`, `titulo3`) | `local/{spanish,english}/{HELP,TIPS}.XML`, 90 `ui/help` | both INIs and `MENUBACKGROUND` (shell: log line), the other pictures and art | `local/*/HELP.XML`, `ui/help`; `TIPS.XML` unknown | The one skin the maintainer saw **working in game** (2026-10-31, `NOTES.md:262`), before the redesign: it is the clearest loss, a main menu in the mod's look (**predicted** gone now) |
| imperivm-legacy | 14 | 2 (`BONUSES`, `SCOUTS`) | 6 (`ADVENTUREDEFAULT`, `CONQUESTDEFAULT`, `LOGO`, `MENUBACKGROUND`, `MENUDECORELCHE`, `MENUDECORSWORD`) | none | INIs, `BONUSES`, `SCOUTS`, 5 pictures | **`CONQUESTDEFAULT.BMP`** | menu decorations (`NOTES.md:68,106`, "the menu looks right", before the redesign) |
| mediterranevm-3-6 | 14 | 0 | 3 (`ADVENTUREDEFAULT`, `LOGO`, `MENUBACKGROUND`) | none | INIs, 3 pictures | none | menu panel and logo (`NOTES.md:43-52`, seen working 2026-11-01, before the redesign) |
| mediterranevm-alpha | none | 0 | 1 (`MENUBACKGROUND`) | none | all | none | nothing |
| greek-mod-terrains, la-reconquista-de-* | none | 0 | 0 | none | none | none | nothing |

What the table proves: the five Greek lines, Caesar, Asvr, Legacy and Mediterranevm 3.6 together carry over **100 menu INI files, over 200 `UI/MENU` and `CurrentLang` pictures and 30 lobby pages** (summed from the table, not counted file by file) that no screen shows today (counts of the local tree; **predicted** for "no screen"). **What needs the maintainer in game**: activate each of Asvr, Caesar and Community in turn and open main menu, options, multiplayer room, conquest, adventures, a failed load (message box), the editor; compare with no mod. If one shows the mod's look, the file that did it goes in §1 as live.

## 4. Interactions

### 4.1 #56 (sized template patches ignored)
- **Fixed in code**: `OpenSizedTemplate` calls `OpenImpl(base...)` (`vfs.cpp:679`, comment at :678), so the chosen file, patches and hidden files apply. PR #57 (merged 2026-11-02) said it had not been tried in game. `sdk/CHANGELOG.md:44` lists it as *Unreleased*. Reachable: **no, as a bug**. Both entry points of the sized template are reached from `OpenImpl` (`vfs.cpp:953`, and `OpenMenuIni` at :1024 with the `TmplIni` rename at :617).
- Which screens still use `template-<w>x<h>.ini`: **every menu INI opened under `menuini/` or `data/interface/menu/`**, because `OpenMenuIni` renames `TmplIni=` (`vfs.cpp:607-620`, `NameTemplateBySize`) when `MenusFollowScreen()` is true. That is the hidden dialogs of every DLL screen, plus the message boxes. Visible ones: the message boxes only (**predicted**).
- **New interaction, predicted**: `MenusFollowScreen()` decides from `menuini/mainmenu.ini` and `menuini/template.ini` read through the game's file system (`vfs.cpp:464-468`, `hooks/gamefiles.cpp:16-26`). Since the shell guard, the first is the game's own (plus patches), not the mod's loose copy. A port whose loose main menu was "laid out in fixed pixels" (Mediterranevm, `#56` text) no longer makes `MenuLayoutIsFixed` true. So the message boxes of such a mod now get a template resized to the screen. Check in game: log line `display: menu layout: ...` with Mediterranevm 3.6 active.
- Verdict: close #56 after one in-game check, as fixed by #57.

### 4.2 Per-pair *Use the files of X* (`ModOverlap`, `kUseFiles`)
- Machinery: `ClashesOf` pairs, `choosable` when the pair shares cosmetic files only (`modclash.cpp:201`), `ModsChooseFiles` stores a `ModChoice` and removes per-file choices (`mods_order.cpp:441-457`), applied at the next mount (`ui/modui_actions.cpp:210-221`, restart). It is in `ModProfile` (`mods.h:228-234`) and in the shared profile code (`profilecode.cpp:147`).
- It keeps its job for textures, icons, unit looks. It is also offered for menu files (the 24 `UI/MENU` buttons Greek 1.8 and Asvr share, `asvrmod-vii-civs/NOTES.md:274`) where, with the redesign, the choice has **no visible effect** (**predicted**). Dead paths should not make a pair "choosable" or show in *Shared files*. Seam: the `kClashCosmetic` classification (`mods_order.cpp:366-375`).
- A skin layer (option A) would make this worse: a file in `skins/<id>/` and the same file in a root would both exist.

### 4.3 Rulesets and the hot switch
- Menu INIs, `gameini`, `commonini`, `editorini`, `data/interface` and every `ui/` folder that is not a match's are classed **read once**: `HotSwapReadOnce` (`mods/hotswap.cpp:170-180`), so a layer with them restarts (`sdk/rulesets.md:107`). **An engine-drawn skin cannot hot-apply** (windows built once, interface caches kept to exit, `sdk/rulesets.md` *Images*).
- A **DLL theme can** (§2.2).
- A skin is not a ruleset: the host does not choose it. A skin that holds gameplay files is a validator error either way.

### 4.4 Lobby and hash
- `skins/...` is not a gameplay path (`modrules.cpp:99-125`: only `rulesets/` leftovers count, :108-110), so a package with a skin folder keeps the same gameplay hash. The lobby line carries only gameplay packages and the active layer (`net/modlist.cpp`; `profilehash.cpp:11-25`). **Cosmetic stays out** of both: **proven**.
- The choice has to stay out of `ModProfile` (it is shared by code, `profilecode.cpp`): it is per player. Store it in `imperivm-mod.ini` like `[Mods] Profile` (`mods_problems.cpp:17-22`) or `[Game] AllyPalette`.
- One thing to watch: a `skins/` folder in a package root is scanned today as root loose files (`mods_manifest.cpp:285-304` carves out only the declared rulesets), so a skin folder would be counted and offered as overlap until the carve-out also knows skins.

### 4.5 The interface-patch exemption
`PatchWalk` always applies patches under `data/interface/` (`patchwalk.cpp:16-19`: `menuini/` is `data/interface/menu/` through `RootGamePath`), and `RootIsMenuSkin` exempts the skin files from "root global" (`rootrules.cpp:39-46`). Both comments say "until skins exist" (`rootrules.h:24`, `patchwalk.cpp:14-15`, `sdk/rulesets.md:134,162`). Under C or D they need new wording: menu = dead, HUD and editor = cosmetic and live, so the exemption stays but for HUD and editor, with a reason. Decision in §6.

### 4.6 Content manager
- Where a skin picker would go: the card of a package (`modui_paint.cpp:1280-1305`, notes and rulesets under it) for listing; the choice itself as an **Options** row, in the *Game* page's *Interface* group beside *Language* (`optionsui_view.cpp:466`), since it is per player and not per content profile. *Language* is a combo whose last argument is `true` (a restart); a theme would not need it.
- *Additional content* would need one line on the card: "Theme: X" (see §5 D).

### 4.7 Validator, SDK, templates, examples, changelog, `check-sdk`
- Validator: `sdk/tools/validate-mod.js:354` warns "menu skin file in a ruleset layer: it belongs to a skin (not the ruleset)", and `:378` leaves skin files out of the "global in-game file in a root" warning. Both use `MENU_SKIN` of `sdk/tools/lib/assetclass.js:18-50`. A list of "dead" paths belongs there.
- Guides to rewrite: `sdk/rulesets.md:134` (class 3), `:162`, the *menu skin* sentence at `:142`; `sdk/graphics.md` and `sdk/publishing.md:53` (*Graphics*: "menus, icons, fonts"), `sdk/languages.md:93-104` if `tips.xml` is confirmed dead.
- Examples and templates: none holds a skin today (`sdk/examples/*`, `sdk/templates/*`: `ruleset-assets-example` has "a button and a portrait" as class 2). Option A would add one of each; B one of each too.
- `check-sdk.js` checks layout, links and examples' READMEs, not content (`tools/check-sdk.js:1-25`); `check-examples.js` runs the validator on each example. `sdk/CHANGELOG.md` gets a line for any modder-visible change.
- Tests today: `tests/test_menuart.cpp`, `test_rootrules.cpp`, `test_rootpatches.cpp`, `test_assetclass.js` (these are the ones to extend).

## 5. Options

| | A) #55 reduced to what is still engine-drawn | B) theme packs for the DLL UI | C) drop skins | D) hybrid (recommended) |
|---|---|---|---|---|
| What | `skins/<id>/` layer as in #55, only for message boxes, editor, HUD frames | `themes/<id>/`: palette, brand art, typefaces, chosen by the player | Big mods ship nothing menu-related; the SDK says the menu is the DLL's | C now (cheap, unblocks the ports), B as a separate later issue if the maintainer wants it |
| Player gain | A mod's look on the screens that show it: a few boxes and the editor | A mod's identity on **every** screen the player sees | None (it already is not there) | None now; B later |
| Cost | M-L: manifest, mount seam, hash carve-out, UI, validator, SDK, restart on every change | L: mutable palette (3037 sites untouched), art and font seams, parser, UI, validator, SDK, design work | S + one pass over 13 ports | S now; B as listed below |
| Risk | Builds machinery for screens almost nobody sees; a restart per change; `template.ini` and `OpenMenuIni` already fragile | Visual design (contrast, readability, brand) is a maintainer decision; a mod could make the UI unreadable | A modder who wants a themed menu has nothing | Low |
| Gates the ports? | Yes, it would hold the port work until built | No | **No** | **No** |
| Where it hurts | #55's "no load order between skins" is still true, but there is nothing to order | Lobby/hash safe (cosmetic) | Greek, Caesar, Asvr, Legacy, Mediterranevm lose nothing the player sees now | Same as C |

### Recommendation: D

**Do now (C, three small PRs here, one pass in `community-mods`).** The ports stop shipping dead menu files, the SDK stops promising a skin, and the two holes that remain (patches to the shell INIs, phantom clash choices) are closed. **Keep B as its own issue**, written when the maintainer decides how a themed UI should look (§6). **Do not build A**: it would be the whole skin machinery, with a restart on every change, for message boxes and the editor.

**What B would look like (a sketch for the later issue, not for these PRs):**
- SDK format: `mod.json` `themes`: `[{ "id", "name", "description", "path" }]`, `path` inside `themes/` (same rules as `rulesets`: `id` lowercase letters, numbers, `-`, `_`, up to 24, `RulesetResolve` reused, `mods/rulesets.h`). Folder: `themes/<id>/theme.json` (token name → `#rrggbb` for a **short list** of tokens, e.g. `red`, `redText`, `redPressed`, `bg`, `panel`; the font file names), `isotype.png`, `logotype-light.png`, `backdrop-map.jpg`, `*.ttf`. Same names as `mod/brand` and `mod/typefaces`.
- Loader seam: **not** `MountProfileLayers` (`mods_mount.cpp:452-503`, which is the engine's file system): a DLL-side resolver `ModsActiveTheme()` that finds the package with `ModsFind` and the layer with `ModsFindLayer`'s pattern (`mods_mount.cpp:496`), then `LoadPicture(path)` and `AddFontResourceExW` from the absolute path (`brandart.cpp:16-52`, `uikit.h:902-926`). Needs `pal` to become mutable and `LoadBrandArt` / `LoadBrandFonts` / `BrandFont` to be re-run on change.
- UI: a *Theme* combo in Options > Game > Interface (`optionsui_view.cpp:466`), stored in `imperivm-mod.ini` (not in `ModProfile`); the package card says "Theme: X".
- Validator rules: unknown token = error, bad colour = error, contrast of text on `bg`/`panel` under 4.5:1 = warning (the header already says why `redText` exists, `uikit.h:111`), pictures over 4096 px = error (`brandart.cpp` limit), gameplay files in `themes/` = error, `themes/` is never a ruleset.
- Hash and lobby: untouched (cosmetic, `skins`-like paths are not gameplay, §4.4). Hot-apply: yes (§2.2).

**PR-by-PR for what is recommended now:**

| # | PR | What | Effort | Proven without the game by | Needs the maintainer in game |
|---|---|---|---|---|---|
| 1 | `docs(sdk)`: retire the menu skin | Rewrite `sdk/rulesets.md:134,142,162`, `rootrules.h:24`, `patchwalk.cpp:14` comments; say the menus are the DLL's and which files are dead and which are live; `sdk/CHANGELOG.md` line; `tips.xml` wording once §6.8 is answered | S | `check-sdk.js`, `check-conventions.js` | no |
| 2 | `feat(sdk)`: validator warns on dead menu files | `assetclass.js` splits `MENU_SKIN` into dead and live; `validate-mod.js` warns *dead since 1.2.0: no screen shows it* on a menu INI, `ui/menu/**`, shell pictures, lobby pages, `AdventureDefault`, `ConquerBackground`; **not** an error (old packages stay valid); `test_assetclass.js` | S | `test_assetclass.js`, `check-examples.js` | the dead list (§3) confirmed once |
| 3 | `fix(mods)`: patches to the shell INIs follow the shell | `vfs.cpp:1022`: skip `PatchHas` when `menuShell`; same for the `imperivm-resurrected\` override branch at :961-978; log once like `mods_mount.cpp:43-48`; `test_menuart.cpp` for the predicate | S | `test_menuart.cpp`, `test_rootpatches.cpp` | Caesar active: *Additional content* and *Options* rows are in the main menu |
| 4 | `fix(mods)`: dead paths are not choosable | `mods_order.cpp:366-375` / `modclash.cpp:201`: files on the dead list neither make a pair `choosable` nor show in *Shared files*; the saved choices stay valid | S-M | a new case in the existing clash tests (`test_rootrules.cpp`-style fixture) | open *Additional content* with Greek 1.8 + Asvr: no menu files offered |
| 5 | in `community-mods`: one commit per port (13 ports, mechanical) | Remove the dead files per §3 from `extras/` and the build tools (`tools/lib/caesar-menu.js`, `asvr-menu.js`, ...); keep `ConquestDefault.bmp`, `help.xml`, `ui/help`, credits; `NOTES.md` says what was dropped and why | M (13 small PRs, or one per family) | `validate-mod.js` shows 0 dead-file warnings; `shared-paths.js` shows the menu overlaps gone | before/after: the same screens look the same (they should) |
| 6 | later, separate: themes (B) | Issue first, design decision first, then the sketch above | L | unit tests for the parser and validator; the paint seam needs `uikit` tests | all of it: how a themed UI looks |

PRs 1-4 are independent of each other and of #59. They go on `main` (this branch is a stack of unreleased #59 PRs); PR 3 touches `vfs.cpp`, which the stack also touches, so rebase after the stack lands.

## 6. Open questions for the maintainer

Each with my suggested answer. Visual decisions are marked **[visual]** and are not decided here.

1. **Are the DLL screens permanent, with no "classic menus" switch?** Suggested: yes. I found no switch; the only fallback is a failure (`mainmenuui.cpp:81-93`). If you want a switch, skins (A) come back to life: the game's screens would show.
2. **Close #55 as superseded** and, if you want it, open a narrower *themes* issue (B)? Suggested: yes to both; nothing in #55's design survives as written.
3. **Close #56** as fixed by #57, after one in-game run with a mod that patches `template.ini` (Greek 2.6.1)? Suggested: yes.
4. **Do the ports drop their dead menu files now (PR 5)?** Suggested: yes, except the live list (`ConquestDefault.bmp`, `help.xml`, `ui/help`, credits). It makes each package smaller and stops the *Use the files of* noise.
5. **Patches to the main-menu INIs: skip them too (PR 3)?** Suggested: yes. A mod's `MAINMENU.INI` patch that drops a button silently removes a row of the DLL's menu (Caesar rewrites the whole list).
6. **Does a mod's identity show anywhere on the DLL's main menu?** (the Asvr and Caesar skins were the mods' faces) **[visual]** Suggested: no change now; if you want it, a small "playing: <profile>" line, designed by you.
7. **Should B exist at all, and how far may a mod recolour the UI?** **[visual]** Suggested: only the accent (the reds), the logo and the backdrop; neutrals and text stay the brand's for readability.
8. **Does `tips.xml` show anywhere** (main menu, loading)? Suggested: look once in game (Spanish game, a mod with tips); if nowhere, say so in `sdk/languages.md` and add it to the dead list.
9. **Do the HUD INIs (`gameini/cmdbar`, `infobar`) keep their always-apply exemption?** Suggested: yes, as cosmetic; reword it from "until skins exist" to "the HUD is cosmetic" (§4.5). The alternative, treating them like gameplay patches, would force every civilization that ships a bar into a ruleset.
10. **Which message boxes does the game still show** (§1)? Suggested: provoke one (a failed load) with Asvr's `UI/MENU` active and see whether its buttons show. If yes, `UI/MENU` is live for that, and PR 5 keeps those files in that one pack until you decide.
11. **The `menu_16_9.bmp`, `menu_4_3.bmp` and `old/` pictures** (Greek ports): nobody reads them; are they the game's own pictures for a screen we have not found? Suggested: check the game's pak index before removing them from the Greek ports (the same `Packs\*.pak` index `sdk/rulesets.md:142` reads).

## 7. Not tried

Nothing in this plan was run. No DLL was built (the Windows build is not available here), no game started, no test run. The counts are of `community-mods/ported/` on this machine; `extras/<id>/NOTES.md` disagrees in two places (MCI, §3), noted in the table. The inventory of the game's own screens comes from the exe's strings and from what `src/` hooks, not from seeing each one. What would settle most of the **predicted** and **unknown** marks is one session with Asvr, Caesar and Community active, going through §1 screen by screen and reading `imperivm-mod.log` for `main menu: a content pack's ... is not used`, `patch: ... applied` and `display: menu layout: ...`.
