# Tips (#101): what to try in the game

The window and the main menu row are painted with GDI and nothing here could run them. What was **built and unit-tested** is in the pull request (`tests/test_tipsdoc.cpp`: the parser, the merge, the step); this page is what a person has to **look at in the game**.

## How to open it

The main menu has a **Help** row (*Ayuda*, *Guida*) just above **Options**, when the language has tips. Click it, or move to it with the arrows and press Enter. It opens a window over the menu with a side bar (**Tips** and how many there are) and one tip at a time. There is no F1 involved: the F1 help only exists inside a match.

Keys in the window: Left, Up, Page Up or Backspace for the previous tip; Right, Down, Page Down, Space or Enter for the next; the wheel too (up is previous). **Previous** and **Next** with the mouse. Esc or **Close** to leave. Tips go round: after the last one comes the first.

The first tip is any one of them each time it opens (`kRandomFirst` in `src/ui/tipsui.cpp`).

The log is `Logs\imperivm\imperivm-mod.log`, lines tagged `ui` that start with `tips:`.

## 1. No mod, Spanish or Italian

Language Spanish (or Italian) in Options, restart, no package active.

- The **Help** row is above **Options**. The rows of the menu still fit above the corner icons (the menu now has nine rows).
- The window has the title **Ayuda** (**Guida**), *Consejos* (*Consigli*) in the side bar with 46 (the number the game's `tips.xml` has), and *Consejo 7 de 46* in red capitals over the text.
- **No source line** under the counter: with one source it would only be noise.
- Next goes through the 46 and comes back to 1. Previous from 1 goes to 46.
- The text is the game's own, with its accents (*Mayús*, *combinación*), wrapped by the window, not by the file.
- Log: `tips: 46 from the game's currentlang\tips.xml`, then `tips: the screen opens` and `tips: 46 to show`.

## 2. No mod, English (HD)

- **No Help row.** The menu is exactly as before this change, eight rows.
- Log (the first time the menu draws): `tips: the game has no tips.xml for this language`.

## 3. With Caesar Mod (or Greek Civilization, which ships the same English file)

Caesar's file is `Local\english\TIPS.XML`, English only, 80 tips.

- Language English: the **Help** row is there now. The window shows *Tip n of 80*, and under it the line **Caesar Mod** (the `name` of its `mod.json`), because the list now has a source. Nothing says *Base game* because the game has no English tips.
- Language Spanish: the 46 of the game, and **no** Caesar tips (its file is for English). No source line.
- Log: `tips: 80 from the package caesar-mod-civs`.

## 4. With two mods

Spanish: **AsvrMod VII** (`Local\spanish\TIPS.XML`, 59 tips) and any other package with a Spanish `TIPS.XML`; or English with Caesar and Greek Civilization.

- One list: the game's tips first, then each package's in the order they are mounted (the order of the profile in *Additional content*).
- A tip two files share with the same words is shown **once**. English with Caesar and Greek: 80, not 160, and the tag says Caesar (the first). Check that no tip appears twice in a row when paging through.
- Each tip says where it comes from: *Base game* (*Juego base*, *Gioco base*) or the package's name.
- Disable one package in *Additional content* without restarting: the Help row and the list follow (the game's own tips only if it is the last one and the language has them).

## 5. With a broken file

Put a `Local\<language>\tips.xml` of your own in a package (the SDK's example folders are fine) with each of these, one at a time, and open **Help**:

| File | What to see | Log |
|---|---|---|
| Empty (0 bytes) | The rest of the list as before. No crash. | `tips: the package <x> has no tip it could read; skipped` |
| `not xml <<<` | Same. | the same |
| Valid, but one `<tip>` without `<text>` | The other tips show; that one does not. | none (it is one tip) |
| 600 KB of text | Skipped whole. | `tips: the package <x> is ... bytes, over the limit of 524288; skipped` |
| Saved in Windows-1252 (a `ú` as one byte) | Accents right. | none |
| Last `</tips>` missing | All the tips show (the game's own files do this). | none |

With English and **only** the broken file: no Help row (nothing to show), and no crash at the menu.

## 6. With a theme (#97)

With the theme example (`sdk/examples/theme-example`), or Caesar's:

- The window uses the theme's colours and typefaces: red capitals, the selected row of the side bar, the buttons. **No colour that stays the default** while the others change (if there is one, it is a literal where `pal::` should be).
- Over a light backdrop the text is still readable. The window is a solid card, so the backdrop does not go under the text.

## 7. The menu

- Keyboard on the menu: Up and Down pass through **Help** like any row; Enter opens the window.
- With the window open, the menu under it takes no click and no hover, the corner icons (version, Discord, heart) are hidden, and the mouse cursor moves.
- Close with a click on **Close**: the menu under does not react to the button coming up. Same with Esc.
- Language change in Options and back to the menu: the row appears or goes with the new language after the restart the game asks for.

## What would be wrong

- The Help row with no tips behind it, or a Help row in HD English with no package.
- A tip cut in the middle of a word, or the text outside the window (very long tips are shrunk by the painter, up to its limit).
- The same tip twice in the list.
- The source line on every tip when there is only the game's file.
- `W` lines in the log other than the ones above.

## Open design questions

They are in the pull request body, with the default each one has now.
