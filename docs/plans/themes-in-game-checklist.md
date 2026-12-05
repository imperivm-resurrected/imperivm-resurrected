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
| **Main menu** | The theme's logo where the brand's logotype is (or the brand's, with the theme's name in the accent colour under the tagline when the theme has no logo); its isotype in the place of the brand's; the chevron and the badges in the accent. The list and the tagline do not move. The picture behind it is the game's own (`kThemeMenuBackdrop` in `mainmenuui_view.cpp` puts the theme's backdrop there instead: try it if the maintainer wants to see it). | A logo cut off or over the list; the list text unreadable; the menu region wider than before (only in the `kBeside` variant). |
| **Options** | The palette and the backdrop. The *Theme* row is in the *Interface* card, after *Language*. | The row missing with an active package that has a theme. Text unreadable. |
| **Additional content** | The palette. | A card in the old colours. |
| **Rooms, lobby, skirmish room** | The palette, the backdrop under the cards, the team colours of the room are **not** changed. | Player colours changed. |
| **League, ranked, tournaments** | The palette. The ranks and emblems are pictures: not changed. | |
| **Saves, profile, credits, help (F1), battles and campaigns** | The palette and the backdrop. | |
| **Conquest picker** | The palette around the map. The map itself and its tint are the conquest's. | The map tinted by the theme. |
| **In-match windows** (Esc menu, diplomacy, objectives F8, chat, performance panel) | The palette only; they have no backdrop. The chat and the panel keep some fixed colours (below). | A window in the old colours that is not in the known gaps. |
| **Fonts** (a theme with `fonts`) | The titles in the theme's display face, the text in its body face. | The default faces with a theme that names others (see the log lines). |

Also try: picking a theme, **Cancel**; picking one, **OK**, restart, and the theme is there on the first screen; a profile without the package (the default look shows, the choice is kept: choose the first profile again and it comes back); two players with different themes in one room (nothing in the room, the lobby or the result should differ); a 4K or a small window (the logo and the backdrop scale with the screen).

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

And `kThemeMenuBackdrop` (off): the theme's backdrop replaces the game's own menu picture, dimmed toward the left.
