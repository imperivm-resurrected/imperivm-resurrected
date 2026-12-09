# Themes (#96): what to try in the game

The engine's screens are painted by the DLL with GDI and WIC, and nothing here could run them. What was **built and unit-tested** is listed in the pull request; this page is what a person has to **look at in the game**, and what a broken theme looks like. Nothing below has been done.

## Set up

1. Copy a package with a theme to `<game>\mods\`: `sdk/examples/theme-example` (gold on night blue, a logo, an isotype, a backdrop, all plain shapes), or the Caesar Mod of the `community-mods` pull request (`themes/caesar`).
2. Open the **Additional content** manager, enable the package in your profile (a package that is installed but not in the active profile offers no theme).
3. **Options > Game > Interface > Theme**. The row is only there when an active package has a theme. Pick one: the colours change under the open screen at once. **Cancel** puts back the theme you had; **Apply** or **OK** keeps it (`[Game] Theme=<package id>/<theme id>` in `imperivm-mod.ini`).
4. Open `Logs\imperivm\imperivm-mod.log` and look for the lines tagged `ui` and `options` (below).

## What to look at

For each screen, first without a theme and then with one. Without a theme it has to be exactly as before this change (the defaults are pinned by `tests/test_palette.cpp`, but the painting is not).

| Screen | What should be different with a theme | What would be wrong |
|---|---|---|
| **Main menu** | The theme's logo where the brand's logotype is (or the brand's, with the theme's name in the accent colour under the tagline when the theme has no logo); its isotype in the place of the brand's; the chevron and the badges in the accent. The list and the tagline do not move. The picture behind it is the theme's backdrop when the theme has one (`kThemeMenuBackdrop` is on), under a dark scrim over the list; a theme without a backdrop keeps the game's own picture. | A logo cut off or over the list; the list text unreadable; the menu region wider than before (only in the `kBeside` variant). |
| **Options** | The palette and the backdrop. The *Theme* row is in the *Interface* card, after *Language*. | The row missing with an active package that has a theme. Text unreadable. |
| **Additional content** | The palette. | A card in the old colours. |
| **Rooms, lobby, skirmish room** | The palette, the backdrop under the cards, the team colours of the room are **not** changed. | Player colours changed. |
| **League, ranked, tournaments** | The palette. The ranks and emblems are pictures: not changed. | |
| **Saves, profile, credits, help (F1), battles and campaigns** | The palette and the backdrop. | |
| **Conquest picker** | The palette around the map. The map itself and its tint are the conquest's. | The map tinted by the theme. |
| **In-match windows** (Esc menu, diplomacy, objectives F8, chat, performance panel) | The palette only; they have no backdrop. The chat and the panel keep some fixed colours (below). | A window in the old colours that is not in the known gaps. |
| **Fonts** (a theme with `fonts`) | The titles in the theme's display face, the text in its body face. | The default faces with a theme that names others (see the log lines). |

Also try: picking a theme, **Cancel**; picking one, **OK**, restart, and the theme is there on the first screen; a profile without the package (the default look shows, the choice is kept: choose the first profile again and it comes back); two players with different themes in one room (nothing in the room, the lobby or the result should differ); a 4K or a small window (the logo and the backdrop scale with the screen).

## The main menu with a mod enabled (found in the first run of #97)

The main menu screen is always the game's, and a theme is the only way a mod shows itself on it. Files and patches of a package for it are ignored. **Caesar Mod 1.1.1** is the case to try, because its `MAINMENU.INI` and `MENUBACK.INI` patches bring back the old tips box, a credits line, a title and a marble picture.

1. Caesar enabled in the profile, **Theme: Default** (clear `[Game] Theme=` in `imperivm-mod.ini`, or pick *Default* and **OK**), restart. The main menu has to be **exactly the same as with no mod**: the game's dark picture, the brand's isotype and logotype, the list in the grey and white text. **Nothing from Caesar**: no marble or bust, no Tips box (text, *Next*, *Help*), no gold *IMPERIVM* title, no yellow credits line, no *Caesar Mod 1.1.1* line bottom right. Compare it with a screenshot with the mod disabled.
2. The log has, once for each patch, `content: main menu: the 2 patches of caesar-mod-civs to the game's main menu screen are skipped (menuini/mainmenu.ini, menuini/menuback.ini)...`, and no `patch: (caesar-mod-civs) menuini/mainmenu.ini applied` or `menuini/menuback.ini applied`. `(Imperivm Resurrected) menuini/mainmenu.ini applied` stays (the game's own *Imperivm League* and *Additional content* texts). If the game's dialog still shows a tips control the log says `main menu: the game's dialog showed the control 0x..., which the menu does not paint; hidden`: report it, it means something got through.
3. Pick **Caesar** in **Options > Game > Interface > Theme**: the main menu shows what the theme defines: its backdrop (dimmed toward the list so the letters read), its logo or its name under the tagline, the palette. Pick **Default** again and it is the default look again. **Tinted logo (#102):** with Caesar's own `logo.png`/`isotype.png` taken out of the package (or a theme with only an `accent`), the isotype and the logotype on the main menu and the isotype on the full screens must be bronze, not red, with the bust and the white letters untouched; with the files back in, the theme's own show; with **Default**, the red logo is exactly as before. The Options screen has the bronze accents and the backdrop.
4. The other menus still get the mod's patches as before: *Options*, *Load game*, the multiplayer pages and the rooms look as they did with the mod (Caesar's buttons and frames), and the buttons of the main menu all work (single player, multiplayer, load, additional content, quit).
5. Contrast with Caesar's theme: on **Options** (and *Load game*, *Multiplayer*, *Additional content*), the title, the tabs (DISPLAY, SOUND...) and the caption line under it read over the light marble: they stand on a dark band at the top that fades out under the caption line. The disabled rows (*Palette*, *Colors*) stay dim on purpose. With the **default** look and the brand's dark backdrop the top of the screens is exactly as before (no band).
6. `kThemeMenuBackdrop` is on: with Caesar picked, the list reads over the theme's backdrop (the scrim is as strong over the menu's column as the picture needs, none where it is dark, and fades out over about 320 px (1080p) to its right; see *The scrim follows the picture* below). Tell the maintainer if any letter is hard to read.
7. **A mod that ships its own whole main menu (fix/menu-art-leak):** profile with **AsvrMod VII** (`DATA\INTERFACE\MENU\MAINMENU.INI` and `MENUBACK.INI` loose, with `CurrentLang\GENERALS.bmp` and `titulo3.bmp`), then the same with **Greek 1.8** and **CGWAR**; **Theme: Default**, restart. The main menu is the same as with no mod: no panorama of generals, no *AsvrMod VII: Ancient Generals* caption, no green Tips box, no green *Imperivm League* button on the right. Look at the first frames after starting the game and after **Options > Game > Interface > Theme** (the hot switch), and when coming back from a sub screen (Options, Load game, Credits, Help): none of the mod's art at any moment. The log has no `main menu: the game's dialog showed the control 0x1053`; it has one `main menu: a content pack's mods/asvrmod-vii-civs/data/interface/menu/mainmenu.ini is not used, the game's is` per file. The other menus keep the mod's buttons and frames (*Options*, *Load game*: Asvr's `menures\button.bmp`, `frame.bmp`).

## What a broken theme looks like

The theme is never fatal: whatever is wrong is left as the default look, and the log says why. Lines of the channel `ui` unless said:

- `theme <key> is not loaded (its package is not in the mounted profile, or has no such theme): the default look is used`: the saved choice has no package behind it right now. Not an error.
- `theme: <key> (<name>)` and `theme: the default look`: a theme was applied, or taken off. `options` has `theme: <key>` when **Apply** or **OK** saved one.
- `theme <key>: theme.json is empty, over 64 KB or not a JSON object; the colours stay the default`.
- `theme <key>: theme.json: <what>`: an unknown key or colour name, or a colour that is not `#rrggbb` (that one is ignored, the rest applies).
- `theme <key>: <file> is over 16 MB; the default is used`, `theme isotype/logo/backdrop is unreadable or over 4096 pixels; the brand's is used`: a picture that cannot be read. The brand's takes its place.
- `theme <key>: the typeface file <file> is missing or is not a font; the default typefaces are used`.
- In the content manager, a package's card lists `Theme "<id>" ignored: ...` for a bad `themes` entry (id, folder, overlap).

A theme that **looks** broken but logs nothing is a design problem: colours that are valid and unreadable (`validate-mod.js` warns about contrast), or a family name that is not the font's own (it warns when the file does not declare it).

## What is known not to follow a theme

Everything here is **proven by reading the code** unless it says *predicted*.

- **Colours written as `RGB(...)` outside the palette**: 149 lines at this commit (`grep "RGB(" src`, without the palette): 16 in `chatui_view.cpp`, 10 in `profileui_view.cpp`, 10 in `mpui_paint_ranked.cpp`, 9 in `modui_paint.cpp`, and so on. Of the literal ones, 26 are near-black surfaces (the chat's black outline, the skeleton shimmer in `fullscreen.cpp:282`, the performance panel's bands at `overlay_paint.cpp:28`). None was changed: a literal that equals no palette colour would change the default look if it became one, and "no theme = today's pixels" is a rule of this change. Each is a decision (which token does it belong to), not a mechanical fix.
- **Typefaces other than the brand's**: `controlsui.cpp:834` and `modui_spectator.cpp:365` ask for Segoe UI by name; `zoomview.cpp:818` and `game/controls.cpp:1738` draw on the game's own picture with the face `render.cpp` picks (`kFontUi`, read each frame) but keep each font they make by size, so they keep the face they first made (*predicted*, not checked). They write on the game's picture, not on a screen of the DLL.
- **Pictures drawn once with the colours of their time** (*predicted*, not checked): a screen that keeps a painted bitmap until something changes it may show the old colours until it repaints. The premultiplied league bitmaps are pictures, not themed. `game/controls.cpp:1710` keeps the key caps as images.
- **A screen that keeps its own fonts** is made again when the theme's typefaces change (`g_fontGeneration`), for the ones of `uikit.h`, the chat, the main menu and the help links. Any other cache of fonts by scale only (none found by search) would keep the old face.
- **Sizes**: a typeface with other proportions than Archivo or League Gothic can wrap or cut a label that fits today. Nothing measures this.

## The two layout variants of the main menu

Both are one constant in `src/ui/mainmenuui_view.cpp`, `kThemeLogo`:

- `kReplace` (default): the theme's logo is fitted in the box of the brand's logotype, its isotype in the box of the brand's isotype. The list and the tagline do not move whatever the proportions of the pictures. The brand's name disappears from the menu while a theme with a logo is chosen.
- `kBeside`: the brand's art stays, and the theme's logo (or isotype) stands to the right of the logotype, 360 wide. The menu's painted region grows by 416 units of the 1080p layout.

And `kThemeMenuBackdrop` (on): the theme's backdrop replaces the game's own menu picture, with the scrim of `src/ui/scrim.h` over the menu's column (as strong as the picture needs, up to 86 % of the page colour, fading out over 320 px of the 1080p layout to the right of it).

## The scrim follows the picture

Nothing here is proved without the game: the unit tests (`tests/test_scrim.cpp`) prove the contrast of the text over any picture, not how the fade looks. At 4K and at 1080p:

| Case | What must be seen |
|---|---|
| **CGWAR, main menu** | The picture is light on the left (the lit wall) and dark on the right. The scrim is on the left, under the list and the logo, and thins out toward the dark right with **no visible vertical edge** (before: a dark column with a visible side). The list, the tagline and the logo read. |
| **Asvr, main menu** (the strip moves) | The scrim stays the same while the panorama moves (it does not pulse or step as a bright general passes), and has no visible edge on the right of the column nor at the frame of the strip's `rect`. The list reads over every general. |
| **Caesar, main menu** (light marble) | As strong as before (about the 86 %): the list reads as it did. The edge to the right of the column is softer than before: a gradient, not a line. |
| **Options of CGWAR, Asvr and Caesar** | The title, the tabs and the caption line read; below the caption line the band fades with **no visible lower edge**; where the picture is dark at the top (CGWAR's right) there is no band to see. |
| **A white-ish test theme** (a `backdrop.jpg` of light grey or white, no other change) | Main menu and Options: still readable, at the old 86 %; the dimmest text (the tagline, the caption line) reads. |
| **A black test theme** | No scrim at all: the picture is as it is, with no darker column. |
| **A bright spot** (a small white patch of a test picture behind one menu item) | The text over the patch still reads; the scrim is stronger around it and no stronger far away. |
| **Hot switch** (Options > Game > Interface > Theme: CGWAR, Caesar, Default, Asvr, back) | Each menu and header has the scrim of its picture at once; no frame with the previous theme's scrim over the new picture; Default has none. |
| **Resize and full screen** (drag the window, Alt+Enter, 1080p, 1440p, 4K) | The scrim is the same in share at every size (about the same part of the screen) and has no edge; no stutter while dragging (the picture is measured again from memory for each size: a few ms). |
| **The menu's submenu opening and closing** | The scrim does not change while it opens (it is measured for the widest the column gets). |
| **Minimised and back, a screen over the main menu (Asvr strip)** | The still frame of the strip has the same scrim as the moving one. |

## Backdrop consistency

With a theme chosen, every screen of the DLL stands on **that theme's backdrop** (or the brand's dark map when the theme has none). One place decides it (`src/ui/fullscreen.cpp`, `PrepareBackdrop`, rules in `src/ui/backdropsource.h`): the theme's picture is read once per theme file and scaled once per size, a picture that does not read falls back to the brand's once (a log line) and stays there until the file or the theme changes.

**What to navigate**, first with **Caesar** (Options > Game > Interface > Theme), then with **Default**: main menu > Single player > back > Multiplayer > Rooms > back > Options (every tab) > back > Additional content > back > Help > back > Load game > back > Credits > back > Editor entry > back. Do it also with the mouse moving fast and with the keyboard, and once with a 4K or a resized window.

**What you should never see** with Caesar chosen, not even for one frame:

- The game's own menu picture behind the main menu (the main menu paints the theme's backdrop and the logo from the first frame of a new dialog, before its rows are read; the rows join them a moment later).
- The brand's dark map, or a flat dark page, on Options, Saves, Multiplayer, Content, Profile, Credits, Controls, Battles, Conquest.
- The theme's backdrop flashing out and back when a screen opens or closes, or a hitch of a fraction of a second each time you enter Multiplayer or Rooms (the content packages are scanned again there; the backdrop is no longer read again for that).

**Known and by design**: the game's **own** screens (campaign and scenario pickers, loading, briefings) are not painted by the DLL and keep the game's picture; the in-match windows (Esc menu, F1 help, options and saves over a running game, diplomacy, objectives) have no backdrop. With the **Default** look the main menu shows the game's own picture and the full screens the brand's.

**Log lines to send if you do see it** (set the log level to debug; `ui` channel). Send the lines from a few seconds before:

- `theme: <key> (<name>)` / `theme: the default look` / `theme <key> is not loaded ...`: which look was applied when.
- `screen backdrop WxH`: a picture was read (once per theme file).
- `theme backdrop is unreadable or over 4096 pixels; the brand's is used`, `screen backdrop: brand/backdrop-map.jpg is missing ...`: a failed read.
- `backdrop source=<theme|brand|flat|game> screen=<name>`: when a screen first paints, and each time what it stands on changes. With Caesar chosen every line must say `theme`; a `brand`, `flat` or `game` there is the bug, and the screen name says where. (`game` is only expected for `main menu` with a theme that has no backdrop.)

## A scrolling main menu (`scroll`, feat/theme-scroll)

Built and unit-tested only (`tests/test_scroll.cpp`: the offset, wrap, speed, scale, clock jumps, NaN/infinity and hostile `theme.json`; `tests/test_themes.js`: the validator). Nothing below has been done in the game. The theme to try is the Asvr one of the community-mods pull request #72 (`themes/asvr`: `scroll.jpg` from the original's `GENERALS.bmp`, `"scroll": {"speed": 30}`); the original to compare is AsvrMod VII's own main menu (30 pixels a second at 1024x768, the panorama going left).

| Case | What should happen | What would be wrong |
|---|---|---|
| **Asvr theme chosen, main menu** | The panorama of generals moves left, smoothly, at about 42 pixels a second at 1080p (the same share of the screen as the original at 768: a general crosses the screen in about 20 seconds). The list reads over it (the scrim is the same as on any theme). | Jerky steps (judder at 30 fps is expected a little: say if it is more than the original's); a speed that changes with the frame rate; the picture stretched. |
| **The wrap seam** | After about 4.5 minutes at 1080p (11520 px of strip at 42 px/s) the strip comes round with no jump and no flash. Set `speed` to 1000 in a copy to see it in seconds. | A visible line or jump where the last general meets the first: the strip's own edges (the image must be seamless), or a bug in the join: say which. |
| **Other screens** | Open Options, Load game, Multiplayer, Help, Additional content, Credits: nothing moves on them (their backdrop is the still `backdrop.jpg`), and back on the main menu the strip is where it was, not jumping. | A moving picture on any screen but the main menu; a jump on return. |
| **CPU and GPU idle** | With another theme, or with none, the main menu costs what it did (`logs` and Task Manager the same as the build without this change). With the Asvr theme the cost is one 30 fps stream of the menu's own size; compare at 1080p and 4K, a window and fullscreen. | A core pinned at 100 % on any other theme; a cost that grows over minutes (leak). |
| **Hot switch while it scrolls** | Options > Interface > Theme: Asvr to Default and back, Asvr to another theme: the strip stops at once, no stale frame, no crash; back to Asvr it starts again at a new place. Log: `main menu: scrolling backdrop 8192x768 at 30 px/s` once per switch. | The old strip showing under the new theme; a hitch of more than a fraction of a second; the log line repeating. |
| **Resize and fullscreen while it scrolls** | Drag the window larger and smaller, toggle fullscreen (Alt+Enter), change the resolution: the strip keeps filling the window, scaled to its height, with no black bars or garbage. A short hitch for the new size is expected (the first frame at a size scales the whole window once). | Black or stale columns; the strip too small or tiled twice; a crash. |
| **Minimised** | Minimise for a minute and restore: the strip is where it was (it does not run while minimised), CPU idle while minimised. | The strip far from where it was; CPU busy while minimised. |
| **A rect (`scroll.rect`): parchment and frame still, the picture inside moves** | The Asvr theme of community-mods with `"rect"`. Main menu at **16:9 (1920x1080), ultrawide (3440x1440) and 4:3 (1024x768)**, windowed and fullscreen: the backdrop (parchment, Latin letters, golden columns, dark panel for the menu) does not move; only the panorama inside the frame moves left; its edge never covers the frame's inner border and nothing shows outside it. Resize the window with the menu open and toggle fullscreen (Alt+Enter): the moving part stays inside the frame at every size, the panorama keeps its height (the frame's), no stale columns. Switch the theme (Asvr to Default and back): the strip stops at once, comes back inside the frame. Log: `main menu: scrolling backdrop 8192x768 at 30 px/s inside the backdrop's rect`. | The strip over the whole window; a gap or overlap at the frame's border at some size; the panorama squashed or stretched; the picture moving while the frame moves too; a stale frame after a resize. |
| **A bad rect** | `"rect": [0, 0, 0, 1]` or `"rect": "x"`: log `theme.json: scroll.rect: expected [x, y, width, height]...`, the main menu shows the backdrop still. `"rect": [-1, 0, 3, 1]`: warning, cut to the picture. | A strip over the whole window; a crash. |
| **Older DLL** | With the build before this change and the same theme: the main menu shows `backdrop.jpg` still, the log says `theme.json: scroll: unknown key, ignored`. | A failure to load the theme. |
| **A broken strip** | A `scroll.jpg` of 20000x100 or that is not a picture: the log says `theme scroll picture is unreadable or over the limits...`, the main menu shows `backdrop` still. `speed` 99999 or `"fast"`: a `theme.json: scroll.speed` warning, a speed of 1000 or 30. | A crash; a blank menu. |
