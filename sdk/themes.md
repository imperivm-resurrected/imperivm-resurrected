# Themes

A theme gives the mod's own screens an identity: a palette, a logo, a backdrop and, if you want, typefaces. A package can carry several. **Each player chooses** one for themselves in **Options > Game > Interface > Theme**; it shows at once and nobody else sees it.

**A theme is the only way a mod shows itself on the main menu.** The main menu is drawn by the Imperivm Resurrected DLL over the game's own screen, and that screen is always the game's: whatever a package ships for it is ignored, files and patches alike, whole files too, under any name the game asks for them (`menuini\`, `menures\`, `data\interface\menu\`: `mainmenu*.ini`, `menuback*.ini`, `MenuBackground*.bmp`, `Logo*.bmp`, `Menu_16_9.bmp` and `Menu_4_3.bmp` in `currentlang\`, `local\<language>\` and `ui\menu\`). A mod with no theme shows the default look on the main menu, and so does a mod with a theme until the player picks it; no mod chooses its theme for the player. The log says `main menu: ... skipped` once for each package that ships such a patch. The other menus (Options, saves, rooms...) keep receiving the package's patches as before.

A theme is only visual. It feeds the screens the mod draws itself (the main menu, Options, the lobby and rooms, the league, saves, the conquest picker, the windows of a match), never the game's own pictures, and it changes no gameplay and no file the game reads. It is **not** part of what two players must share: it is left out of the lobby's content line, of the room's key, of the gameplay hash and of saved games, so players with different themes (or none) play together.

Example: [`theme-example`](examples/theme-example).

## Declaring it

In `mod.json`:

```json
"themes": [
  {
    "id": "night-gold",
    "name": { "english": "Gold on night", "spanish": "Oro sobre noche" },
    "description": { "english": "A gold accent, a night-blue backdrop, its own logo." },
    "path": "themes/night-gold"
  }
]
```

| Field | What it's for |
|---|---|
| `id` | Lowercase letters, digits, `-` and `_`, up to 24. Unique in the package. The player's choice is stored as `<package id>/<theme id>`: keep both when you publish a new version. |
| `name`, `description` | A text or one text per language, like the rest of `mod.json`. The name is the row's entry in Options (and the line the main menu shows when the theme has no logo). |
| `path` | The folder, inside `themes\`. Optional: `themes/<id>`. Folders cannot be inside one another. |

## The folder

Everything in it is optional. A theme with only a `theme.json`, or only a `backdrop.jpg`, is fine.

| File | What it is |
|---|---|
| `theme.json` | The colours and typefaces, below. |
| `logo.png` | A wide picture (the brand's logotype is 960x212). On the main menu it takes the place of the brand's logotype, fitted in the same box. Transparent PNG. |
| `isotype.png` | A square-ish mark (the brand's is 480x443). On the main menu it takes the place of the brand's isotype, and it is the mark of a picture that is missing on the full screens. Transparent PNG. |
| `backdrop.jpg` or `backdrop.png` | A picture for the whole screen. It is scaled to cover the screen and shows under the full screens (their cards are the panel colour, a little see-through). Dark and quiet works best. Text that is not on a card (the full screens' header: title, tabs, caption line; the main menu's list) stands on a dark scrim over the picture that is only as strong as the picture needs there: a dark picture gets none. See [The scrim](#the-scrim). The main menu keeps the game's own picture. |
| `scroll.jpg` or `scroll.png` | A wide strip that **scrolls sideways behind the main menu**, below. Only used when `theme.json` has a `scroll` key. |
| `*.ttf`, `*.otf` | Typeface files `theme.json` names. |

Pictures are read by the game's own picture loader: PNG or JPEG (not BMP: convert it), **up to 4096 pixels on a side** and 16 MB; the scrolling strip has its own, larger limits (below). A picture that cannot be read is skipped, and the brand's is used in its place (the log says so). Files are only read from the theme's folder, never from the game's files, and a theme cannot hold files the game itself would read (`data\`, `units\`, `.pak`...): the validator makes that an error.

## theme.json

```json
{
  "accent": "#d6aa54",
  "colors": { "bg": "#0c101a", "panel": "#121826", "onRed": "#0c101a" },
  "fonts": { "display": { "family": "Cinzel", "file": "Cinzel-Regular.ttf" } }
}
```

- `accent`: one colour. It sets `red` as given, `redPressed` 20 % darker, `redLocked` 45 % darker and `redText` 30 % toward white (the red that reads on the dark panels). It never touches the state colours `ok`, `bad` and `warn`.
- The brand's logo follows the accent. The brand's isotype and logotype are red; with an `accent` (or a `red` in `colors`) that is not the brand red `#c4161c`, the game moves the red of both pictures to the accent's hue at load time, keeping their lightness and texture, and leaves the marble bust and the white lettering as they are. A theme with only an accent needs no logo of its own. To opt out, ship your own `logo.png` and `isotype.png`: a picture the theme ships is shown as it is and never tinted. A grey accent turns the red grey. Cold accents (blue, purple) come out dark, so look at them before you publish.
- `colors`: colours by name, each `"#rrggbb"`. They win over the accent. A name the game does not have is ignored, and the validator warns.
- `fonts`: `body`, `ui`, `uiStrong` and `display`, each `{ "family": "...", "file": "..." }`. `family` is the name Windows knows the typeface by (up to 31 characters); `file` (optional, a `.ttf` or `.otf` inside the theme's folder) is loaded for the game only, nothing is installed. If one file does not load, the theme keeps the game's typefaces. With only a `ui` family, the bold small text uses it semibold.

Any other key is ignored, and the validator warns.

### A scrolling main menu: `scroll`

The game's own `BmpScroll` control (the moving panorama of the AsvrMod VII and Greek Mod main menus) as a theme feature. In `theme.json`:

```json
{ "scroll": { "speed": 30 } }
```

and a `scroll.jpg` (or `scroll.png`) in the theme's folder. On the **main menu only**, the strip takes the place of the `backdrop` picture: it moves left, endlessly, behind the menu, under the same dark scrim over the list (for a strip it is as strong as the lightest part of the whole strip needs, so it never changes as the picture moves). The full screens (Options, rooms...) keep `backdrop.jpg`/`.png`, still. A theme with a `scroll` and no `backdrop` is fine: the full screens then use the brand's.

- **`speed`**: pixels a second **on the game's 1024x768 menu**, the unit of the game's `Speed = 30`. Default 30. Positive moves the picture to the left, negative to the right, 0 holds it still. The game scales the strip to the window's height and the speed with it, so it covers the same share of the screen at 720p, 1080p and 4K; a strip of any height scrolls the same way (30 on a strip 8192 wide is a lap in about 4.5 minutes at 768 pixels of window height, 3 at 1080). Cut to ±1000, and a value that is not a number is 30; the validator warns for both.
- **`rect`** (optional): `[x, y, width, height]`, fractions from 0 to 1 **of the `backdrop` picture**, to move the strip **inside a frame** instead of over the whole window. The `backdrop` shows still and whole (parchment, columns, the dark panel for the menu...), and only the rectangle moves:

  ```json
  { "scroll": { "speed": 30, "rect": [0.31, 0.22, 0.57, 0.60] } }
  ```

  The rect follows the backdrop however the window is shaped: the backdrop is scaled to cover the window and centred, and the rect goes with it, so a frame drawn in the picture stays around the moving part at 16:9, ultrawide, 4:3 and in fullscreen (on a window of another shape than the picture, the part of the picture that is cropped is cropped from the rect too). The strip is scaled so its **height is the rect's height** and `speed` is then measured on that: pixels a second of the strip as if the rect were 768 high, so a strip as tall as the frame's picture moves at the speed you set, whatever the window. Draw the strip for the rect's height, not the window's. The rect should sit a few pixels **inside** the frame, so its edge is never covered. Without `rect` the strip takes the whole window as before. Values outside the picture are cut to it (the validator warns); a rect that is not usable (not four numbers, a width or height of zero or less, under 0.01 of the picture, wholly outside it) **turns the scroll off**: the backdrop shows still, frame included, which is safer than a strip over the whole window hiding it. A `rect` with no `backdrop` in the theme has nothing to follow: the strip takes the whole window. A rect wholly in the cropped part of the picture (a very wide window over a picture with the frame at its top) shows the still backdrop.
- **The strip's size**: it is scaled to the window's height, so make it **as tall as the screen you design for** (768 or 1080 pixels; taller is only memory) and **as wide as you like**: 16384 pixels on the long side, 4096 on the short one and **16 Mpixels** at most (a 16384x1024 strip decoded is 64 MB). The limit is higher than the 4096 of the other pictures because a panorama needs it, and it is a memory limit: the game is a 32-bit program, and the strip stays decoded while the theme is chosen. An 8192x768 strip is 25 MB. Over the limit the strip is skipped (the log says so) and the `backdrop` shows still.
- **Seamless wrap**: the strip repeats, its last column next to its first, so the two edges must match. Copy the first screen-width of the picture to its end, or paint the join. If the strip is narrower than the window it repeats more than once. Make it a **JPEG** (quality 85 to 90 is a few MB for 8192x768; a PNG of a photograph is 10 times that, and files over 16 MB are not read).
- **It moves only when it can be seen**: while the main menu is the screen on top and the game's window is not minimised. Under another screen (Options, a room, Help...) or minimised it stands still and costs nothing, and it picks up where it was. It is drawn 30 times a second, from a clock and not from a frame count, so a slow frame does not slow it. There is no setting to turn it off: the game has no reduced-motion option (set `speed` to a small number if you want it calm).
- **Older game builds**: a build without this feature ignores the `scroll` key (the log says `scroll: unknown key, ignored`) and the strip file, and shows `backdrop` still. Ship a `backdrop.jpg` as well. A build with the scroll but without `rect` ignores that key alone (`scroll.rect: unknown key, ignored`) and moves the strip over the whole window: the frame is hidden there, so the theme looks right only with a build that has `rect`.
- The picture on the main menu is only the picture: a title or logo over it is the theme's `logo.png`, which stays where it is, not part of the strip.

### The colours

Surfaces, from the window to the controls: `bg` (the page), `panel` (cards), `raised`, `selected`, `field`, `button`, `buttonHover`, `shadow`, and the secondary buttons `well`, `wellHover`, `wellOn`. Lines: `hairline`, `edge`, `lineStrong`, `edgeHot`. Text, from the brightest to the faintest: `text`, `body`, `textDim`, `caption`, `disabled`; `onRed` is the text on a `red` fill and `onLight` on a light one. The accent: `red` (fills: primary buttons, the open switch), `redPressed`, `redText` (red text and icons on dark), `redLocked` (a switch that is on but cannot be changed). State: `ok`, `bad`, `warn`.

The defaults are the game's own look: the list is in `src/core/palette.h` of the mod, and the validator knows it. A theme is a few overrides on top, not a full palette: change the accent and the surfaces, and leave the rest.

Small text needs a **4.5:1 contrast** over the surface it is on. The validator warns when `text`, `body`, `textDim`, `caption` or `redText` fall under it on `bg`, `panel` or `raised`, and when `onRed` falls under it on `red`.

## The scrim

Text that is painted straight on the picture, not on a card, would be unreadable over a light one: the main menu's list and logo, and the header of every full screen (title, tabs, caption line). The game puts a **scrim** behind them: a layer of the `bg` colour over the picture. You do not write it and cannot turn it off; you can make a picture that needs less of it.

- **It follows the picture.** The scrim is as strong as the picture needs for the text of the default look to keep a **4.5:1 contrast** (the dimmest text, `caption`, is the one that decides), no stronger. A picture that is dark already gets **none**: no layer, no edge. A white one gets the most, 86 % of `bg`. Between them it depends on how light the lightest part under the text is, looked at in squares of about 8 pixels (1080p), so a bright spot as big as a letter is protected and a speck of noise or a star is not.
- **It changes slowly.** Where the picture is light on one side and dark on the other, the scrim thins out toward the dark side along the picture, over about 128 pixels (1080p); beyond the menu's column it fades out over about 320 pixels, and below the header over about 96, on a smooth curve with no visible start or end.
- **The main menu's column is measured once** per picture and window size (a resize or a theme switch measures it again from the picture already in memory); a scrolling strip is measured whole, once, so the scrim does not change as it moves. With a `rect`, the part of the column over the `backdrop` and the part over the strip are joined.
- **To make a theme read well:** put the quiet part of the picture where the text is (the left, behind the menu's column, and the top, behind the header) and keep it dark or low in contrast: a theme whose picture is dark there gets no scrim, and the rest of the picture shows as it is. A light picture is allowed, and legible, but it shows darkened under the text.
- It uses the colour `bg` of the theme as the shade, so a theme's own `bg` is what the picture is darkened toward.

## What it looks like in the game

- **Main menu**: the theme's logo and isotype in the place of the brand's (the brand's own, in the accent's hue, where the theme ships none), its name on a line under the tagline when it has no logo. Its backdrop, when it has one, is the menu's picture, dimmed toward the list so the letters read; without a backdrop the picture is the game's own. With a `scroll` strip, the picture moves (below). With no theme chosen the menu is the default look, with any mod enabled.
- **Full screens** (Options, rooms, league, saves, content, profile...): the palette, and the backdrop under the cards. The header of each (title, tabs, caption line) is on a dark scrim over the backdrop, as strong at each point as the picture there needs for the text to read (up to 86 % of the page colour), fading out smoothly below the caption line; a dark picture and the brand's own dark backdrop get none. See [The scrim](#the-scrim).
- **Windows in a match**: the palette only.
- Not themed: the game's own pictures (the match, the command bar, the help pictures), the league's ranks and emblems, the colours of players, and the few colours painted in a fixed value (some chat colours, the green and red of results). A few screens use fixed RGB values for details; those stay as they are.

## Where it is chosen

**Options > Game > Interface > Theme** lists *Default* and the themes of the packages in your **active content profile**. The row is hidden when no active package has one. A choice is saved in `imperivm-mod.ini` (`[Game] Theme=<package id>/<theme id>`), per player, not per profile. If its package is not in the active profile (you switched profile, or removed it), the default look shows and the choice is kept for when it is back; the log says `theme ... is not loaded`.

## Validating

`node tools/validate-mod.js <mod folder>` ([guide](validating.md)) checks the declaration (ids, paths, folders), `theme.json` (JSON, colours, typefaces, unknown keys), the pictures (PNG or JPEG, 4096 pixels, 16 MB; the scrolling strip 16384 x 4096 and 16 Mpixels), the `scroll` key and its speed and font files (a real font, with the family you name), game files inside a theme folder, and the contrast of text colours.

## Limits

- Only what is listed above: no new screens, no changes to layout, no sounds, nothing in a match's own pictures.
- One theme at a time, chosen by the player. A package cannot force one.
- A typeface for a language the font does not cover shows Windows' fallback for the missing letters.
