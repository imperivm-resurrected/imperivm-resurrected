# Help and tips (#101): what to try in the game

The screen and the main menu row are painted with GDI and nothing here could run them. What was **built and unit-tested** is in the pull request (`tests/test_helpdoc.cpp`: the XML to tree parsing, links, the Tips row, the search of tips; `tests/test_tipsdoc.cpp`: the tips parser, the merge, the step); this page is what a person has to **look at in the game**.

## How to open it

- **Main menu:** the **Help** row (*Ayuda*, *Guida*) just above **Options**. It is always there. It opens the same screen as F1: a side bar (search box, the groups of the game's help, **Tips** as the last row of the last group) and the pages at the right. Esc or **Close** to leave.
- **In a match:** F1 (and the help of a unit from its icon) opens the same screen over the game's own help dialog, as before, and now has the **Tips** row too.

In the Tips page: **Previous** / **Next**, Left / Right, the wheel is the page's scroll. The tip a page opens on is any one of them each time the screen opens. A tip's `link` shows as a link to its help page. Tips are in the search: the result says *Tips* and opens that tip.

The log is `Logs\imperivm\imperivm-mod.log`, lines tagged `ui` starting with `help:` or `tips:`.

## 0. The main menu's Help is the F1 help

Spanish, no mod.

- Click **Help**. The screen has the CONTENTS page, the groups (*Conceptos básicos*, *Listas*, *Otros*) and the rows of F1 (Fog of war, Minimap, ... Nations, Units, Buildings, Items, Keys and controls).
- Pictures show (grids of units and buildings, icons in the cards). Links between pages work; back / forward and the breadcrumb work; the search box finds pages.
- **Units and Buildings pages: no numbers** (health, damage, cost) in the unit cards when opened from the menu, because the game has not loaded its classes there. In a match they are there. That is expected; say if it looks wrong.
- **Keys and controls** shows your keys (from the Controls screen), with **Change in Controls**. The Controls screen opens over the help; closing it comes back to the help with the keys updated.
- **Tips** is the last row of the last group. Open it: *Tip n of N*, the text, **Previous** and **Next**, and a link to the help page the tip names.
- Close with **Close** and with Esc: the menu under does not react to the button or key coming up. Open again: it comes back to the page you left.
- Log: `help: the screen opens from the main menu`, `help: N topics, ... N tips`, `the help screen opens at its contents`, `the help screen closes`. `help: the game has no classes` is **not** logged from the menu (the classes are not read there).

## 0b. F1 in a match

- F1 opens the screen as it did (the game's dialog under it). The side bar now ends with **Tips**.
- Unit pages have their numbers. Close and Esc close the game's dialog too.
- F1 again comes back to the page you were reading.

## 1. No mod, Spanish or Italian

Language Spanish (or Italian) in Options, restart, no package active.

- The **Help** row is above **Options**. The rows of the menu still fit above the corner icons (the menu now has nine rows).
- In the side bar, *Consejos* (*Consigli*) is the last row; its page says *Consejo 7 de 46* (the game's `tips.xml` has 46).
- **No source line** under the counter: with one source it would only be noise.
- Next goes through the 46 and comes back to 1. Previous from 1 goes to 46.
- The text is the game's own, with its accents (*Mayús*, *combinación*), wrapped by the window, not by the file.
- Log: `tips: 46 from the game's currentlang\tips.xml`, then `help: the screen opens from the main menu` and `help: ... 46 tips`.

## 2. No mod, English (HD)

- The **Help** row is there. HD's English has no `help.xml`, so the engine's own English help is the base: the same groups as the Spanish one (Basics, Lists...) and 225 topics, no **Tips** row (English has no tips either). No crash. Close works.
- The home page starts with the line *This English help is an unreviewed translation of the game's Spanish help.* It is in English only: switch to Spanish or Italian and the line is not there.
- Log: `help: the game has no help.xml for this language`, then `tips: the game has no tips.xml for this language`.
- Take `imperivm-resurrected\help\english.xml` away and open it again: the empty state of before (*The game's help could not be read.*) and the log says `help: imperivm-resurrected\help\english.xml is missing; English has no base help`. No crash.
- French (or another language the game has no help for): no base, no note: only the packages' groups, or the empty state with no packages.

## 3. With Caesar Mod (or Greek Civilization, which ships the same English file)

Caesar's file is `Local\english\TIPS.XML`, English only, 80 tips.

- Language English: the side bar has the **Tips** row. Its page shows *Tip n of 80*, and under it the line **Caesar Mod** (the `name` of its `mod.json`), because the list now has a source. Nothing says *Base game* because the game has no English tips.
- Language Spanish: the 46 of the game, and **no** Caesar tips (its file is for English). No source line.
- Log: `tips: 80 from the package caesar-mod-civs`.

## 4. With two mods

Spanish: **AsvrMod VII** (`Local\spanish\TIPS.XML`, 59 tips) and any other package with a Spanish `TIPS.XML`; or English with Caesar and Greek Civilization.

- One list: the game's tips first, then each package's in the order they are mounted (the order of the profile in *Additional content*).
- A tip two files share with the same words is shown **once**. English with Caesar and Greek: 80, not 160, and the tag says Caesar (the first). Check that no tip appears twice in a row when paging through.
- Each tip says where it comes from: *Base game* (*Juego base*, *Gioco base*) or the package's name.
- Disable one package in *Additional content* without restarting: the Tips row and the list follow (the game's own tips only if it is the last one and the language has them).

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

With English and **only** the broken file: no Tips row, and no crash at the menu.

### A broken `help.xml`

The game's own `help.xml` (or a package's, see 5b) that is empty, `not xml <<<`, or over 4 MB:

- Main menu > Help opens the empty state, with the **Tips** row if there are tips. No crash.
- Log: `help: help.xml has no topic that could be read; the screen shows its empty state`, or `help: help.xml of the game is N bytes, over the limit of 4194304; not read`.

## 5b. Help from packages (help merge)

Spanish or Italian with the game's own help, then English (no game help). Use two packages with a `Local\<language>\help.xml` (Caesar, Greek, or two copies of a small file with other names).

### Two mods with help at once

- Main menu > Help: the side bar has the game's groups (and **Tips** at the end of them), then one group per package, titled with the package's name, in the order of the profile. The game's pages are unchanged and still found by the search.
- Each package's rows open its own pages; the path bar shows *Help > package name > page*. A link inside a package page goes to that package's page, not the other's.
- Search a word that only one package has: its page is found, and opens. A word the game and a package both have: both hits.
- F1 in a match shows the same groups, and the unit pages of the game keep their numbers. The page of keys is still the player's keys.
- Disable one package in *Additional content* without restarting: the screen drops its group the next time it opens.
- English: the engine's own help is the base (see 2), then the packages' groups. A package that ships the same English file as the engine's (Greek Civilization 4.2, AsvrMod VII) has only its **About**; Caesar's and the Community Mod's own copies differ, so they keep their pages.
- Pictures of the packages show (BMP, 52x60 or 20x20 for `*ico.bmp`).

### A mod's help in a language that is not the active one

- A package with only `Local\spanish\help.xml` with the game in Italian: no group for it, no log line, nothing invented in its place. Switch to Spanish and restart: the group is there.

### A mod with a colliding topic id

- A package whose topics have the same ids as the game's (`contents/fog`): both pages are there, the package's under its own group; the game's page is the one a tip or a unit page by path leads to.
- Log: `help: topic /contents/fog of <package> hidden by the game for links by path` (once for each package, with `(and N more)`).
- Two packages with the same ids: the second says `hidden by <the first>`.

### A broken `help.xml` in a package

- Empty, `not xml <<<`, no topic, over 4 MB: no group for it, the game's help and the other packages' are as before, and one `W` line: `help: help.xml of <package> has no topic that could be read; skipped` or `... is N bytes, over the limit of 4194304; skipped`. No crash.
- With English and only a broken one: the empty state, as before.

## 5c. About page of every package, and a file shown once

Use the profile of the 13 big mods (or any five: one with a `help.xml`, one without, one with no `description`).

### An About page for each package, in each language

- Main menu > Help: one group per active package, in the order of the profile, titled with its `name`. A package with no `help.xml` (CGWAR, Greek 1.8, Imperivm Legacy, MCI, Mediterranevm...) is there too, with one row: **About**.
- Open **About** in English, Spanish and Italian (change the language in Options and restart): the labels follow (*Version*, *Authors* / *Autores* / *Autori*, *License* / *Licencia* / *Licenza*, *Civilizations* / *Civilizaciones* / *Civiltà*) and the description is the one the Content screen shows for that language. A description that exists only in Spanish shows in Spanish in the other languages (the Content screen does the same).
- The civilizations line has the right number and the names of the package's civilizations (a package without civilizations has no such line). A package with themes or `requires` shows them.
- The Website line opens the browser when clicked. A `mod.json` whose `sources.url` is not `http(s)://...` shows the text and does not click.
- A package with **no description** (and maybe no version): the page still opens and shows what it has; with only a name it says *This package gives no more details about itself.*
- Search for a word of a package's description or for its author: the About page is found, and opens, under the package's group.
- A package with a `help.xml` of the language: **About** is the first row of its group and the file's pages follow in the same group (not a second group).
- A `mod.json` with strange text (a very long description, control characters, `<b>` or `&amp;`, an author list of hundreds): the page opens, the text is plain and cut, nothing crashes.

### Two packages with the same help file

- Take two packages that ship the same `help.xml` (Greek Civilization Mod 4.2 and AsvrMod VII ship the same English one; or copy one file to a second package under another name). Only the first has its pages; the second keeps its **About**.
- English with no mods but one of them: that package's file is the engine's own, so it is shown once too (as the base). Log: `help: <package>'s help.xml is the same as the engine's; shown once`, and for two packages `... is the same as <the first>'s; shown once`.
- Change one letter of the second copy: it is a different file and its pages are back in a group of its own.

## 6. With a theme (#97)

With the theme example (`sdk/examples/theme-example`), or Caesar's:

- The screen uses the theme's colours and typefaces: red capitals, the selected row of the side bar, the buttons. **No colour that stays the default** while the others change (if there is one, it is a literal where `pal::` should be).
- Over a light backdrop the text is still readable. The screen is a solid card, so the backdrop does not go under the text.

## 7. The menu

- Keyboard on the menu: Up and Down pass through **Help** like any row; Enter opens the screen.
- With the screen open, the menu under it takes no click and no hover, the corner icons (version, Discord, heart) are hidden, and the mouse cursor moves.
- Close with a click on **Close**: the menu under does not react to the button coming up. Same with Esc.
- Language change in Options and back to the menu: the row appears or goes with the new language after the restart the game asks for.

## What would be wrong

- The menu's Help showing only Tips, or less than F1 shows.
- Pictures or links that work in a match and not from the menu.
- A tip cut in the middle of a word, or the text outside the window (very long tips are shrunk by the painter, up to its limit).
- The same tip twice in the list.
- The source line on every tip when there is only the game's file.
- `W` lines in the log other than the ones above.

## Open design questions

They are in the pull request body, with the default each one has now.
