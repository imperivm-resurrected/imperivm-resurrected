# Example: interface theme

A package with nothing but a theme. Guide: [Themes](../../themes.md).

What is in it:

- `themes/night-gold/theme.json`: a gold `accent`, dark `onRed` text for the gold buttons (white on gold is a 2.2:1 contrast, which the validator warns about) and eight surface and line colours on a night blue. No typefaces: they stay the game's.
- `logo.png` and `isotype.png` (the main menu) and `backdrop.png` (the full screens): plain shapes drawn for the example, not art.

To see it, copy this folder to `<game>\mods\`, enable it in your content profile, then open **Options > Game > Interface** and pick **Gold on night** in the **Theme** row. It shows at once, and **Cancel** puts back the one you had. It changes nothing in a match and no other player sees it.

`Logs\imperivm\imperivm-mod.log` says which theme was chosen (`ui`) and, if the theme has a mistake, which file and why.
