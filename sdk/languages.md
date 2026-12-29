# Languages and texts

Start from the [translation template](templates/translation), an empty mod with the folders this guide uses.

A mod can change or add game texts without replacing the whole text file, and can add a new language (French, German, Polish…) that shows up in **Options → Language**. It can also ship files used by one language only: help, tips, menu images, voices.

Examples to copy: [`examples/custom-texts`](examples/custom-texts) and [`examples/french-language`](examples/french-language).

## How the game language works

The language is chosen in Options → Language and applies after a restart. It's stored in `Settings.ini`, `[Language] Default=`.

The game's texts are in `currentlang/game.loc.xml`, inside `local\<language>.pak`. Each text is a line like this:

```xml
<translationtableentry text="Single player@/Menu/mainmenu.ini:SinglePlayer:Text" justtext="Single player" result="Estrategia"/>
```

`text` is the key: the original English text, sometimes followed by `@` and a context (where it's used). `result` is what you see in that language. If a text has no translation, the game shows the key, which is the English. That's why English hardly needs a file.

Imperivm Resurrected's own interface (content manager, lobby, Controls, saved games, performance panel) comes in Spanish, English and Italian. With the game in Italian it shows in Italian; with any other language, in English. Your mod's texts (name, description, commands) are translated with the `loc\` files below.

Cutscenes and music are the same in every language. What changes is texts, unit voices, help, tips and some menu images.

To see the text file, add this to `imperivm-mod.ini` and open the game:

```ini
[Debug]
Dump=currentlang/game.loc.xml
```

It's copied to `mod-dump\currentlang\game.loc.xml` with your mods' texts already merged in. To see the original, use the Original profile.

## Change or add texts

Put the texts in `loc\<language>.loc.xml` inside your mod. If there are many, split them across several `*.loc.xml` files inside `loc\<language>\`:

```
mods\my-mod\
  mod.json
  loc\spanish.loc.xml
  loc\italian.loc.xml
  loc\english\unidades.loc.xml
```

`<language>` is the language's English name in lowercase, as in `Settings.ini`: `spanish`, `english`, `italian`, `french`, `german`…

```xml
<translationtable>
  <!-- Changes the text everywhere it appears -->
  <translationtableentry text="Single player" result="Un jugador"/>

  <!-- One place only: the full key, copied from the game's game.loc.xml -->
  <translationtableentry text="Options@/Menu/endgamemenu.ini:Options:Text" result="Ajustes"/>

  <!-- The same, written with context -->
  <translationtableentry text="Options" context="/Menu/endgamemenu.ini:Options:Text" result="Ajustes"/>

  <!-- New text, e.g. the name of a unit in your mod (display_name in its .sc.xml) -->
  <translationtableentry text="Gladiator" result="Gladiador"/>
</translationtable>
```

- Without a context (`text="Single player"`), the change applies everywhere the game uses that text. With a context (`text="…@…"` or the `context` attribute), only in that place.
- Line break: `\n` inside the text, as in the game's files.
- In a text, write `&` as `&amp;`, `<` as `&lt;` and double quotes as `&quot;` (or use single quotes around the value).
- Save as UTF-8. If it's ANSI, the mod converts it, but UTF-8 is the safe choice.
- A malformed line is skipped and logged in `Logs\imperivm\imperivm-mod.log` with its line number. The rest of the file loads.
- `<game>\mod\loc\<language>.loc.xml` works for testing without creating a mod, and beats all mods.
- If two mods change the same text, the one first in the [load order](reference.md#1-mod-structure) should win, as with files.
- Texts are read at startup: restart after changing them.

The names of your mod's units, buildings and commands are written in English in their files (`display_name`, `rollover`…). That's the key. To translate them, add the translation to `loc\spanish.loc.xml`, `loc\italian.loc.xml`, etc.

## Add a new language

1. Declare the language in `mod.json`:

   ```json
   "language": {"code": "french", "name": "Français", "base": "spanish"}
   ```

   - `code`: the language's English name in lowercase. It's what gets stored in `Settings.ini`.
   - `name`: what shows in the selector.
   - `base` (optional, `english` by default): the language to take whatever your mod doesn't provide from. Read the warning below before leaving it as English.

2. Translate the texts in `loc\french.loc.xml` (or in several files inside `loc\french\`). Anything you don't translate shows in English.

3. Optional: language files in `Local\french\`, with the paths they have inside `currentlang\`. The ones the game asks for are:

   ```
   Local\french\help.xml              help (F1)
   Local\french\tips.xml              tips (the Tips page of the help)
   Local\french\credits.txt           credits
   Local\french\splash.ini            startup screens
   Local\french\menu_16_9.bmp         menu background (also menu_4_3.bmp, menubackground.bmp, logo.bmp)
   Local\french\voices\<unit>\1.wav unit voices (1.wav up to 5.wav depending on the unit)
   ```

   You can also pack it all into `Local\french.pak`.

4. Enable the mod in your profile, pick **Français** in Options → Language and restart.

**What the base language provides.** Anything your language doesn't provide is taken from the `base` language. English has no help (`help.xml`), tips (`tips.xml`), `splash.ini` or menu images. A new language with English as its base ends up without those files. Spanish and Italian do have them: with `"base": "spanish"` or `"italian"` you get them, or you ship your own in `Local\<language>\`.

Maps ship their own texts per language. If a map doesn't have yours, the base language's are used.

**Characters.** The game's fonts should cover Latin (with European accents), Greek and Cyrillic. Chinese, Japanese and Korean can't be displayed without new fonts.

In multiplayer the language doesn't matter: players with different languages can play together.

## Files for a single language

Any file in `currentlang\` can be changed for one language only with your mod's `Local\<language>\` folder. `Local\spanish\help.xml` changes the help in Spanish only. If you put the file in `currentlang\help.xml` (outside `Local\`), it applies to all languages.

## Credits

The credits screen shows `currentlang\credits.txt`. A mod can replace it for every language (`currentlang\credits.txt`) or for one (`Local\<language>\credits.txt`), and `<game>\imperivm-resurrected\currentlang\credits.txt` works for testing without a mod. The screen reads the file each time it opens, so there's no need to restart.

Imperivm Resurrected draws its own credits and its patrons first. Your file comes after them.

### Your package's credits (they add to the game's)

A package that wants its authors on the Credits screen, without replacing the game's credits, ships `credits\<language>.txt` in its root: `credits\english.txt`, `credits\spanish.txt`, `credits\italian.txt`... The format is the one below (UTF-8). What the screen does:

- **One section for each active package**, after the game's credits, in the order of the profile. Each starts with a heading with the package's `name` and its version (`mod.json`), then the text of the file. Several packages add up: none replaces the game's credits or another package's.
- **Which file:** the one of the game's language; if the package has none, `english.txt`; if it has no English either, the first by name. Another language is never shown as an error.
- **Civilizations without a file:** a package that adds civilizations and has no credits file still gets its heading and the `authors` of its `mod.json`. Other packages without the file (maps, music...) get nothing.
- **In the index:** one line for the package (its name). The sections of your file are drawn, but they are not in the index, so many packages do not bury the game's.
- **Limits:** a file over 256 KB is skipped, a file that is not UTF-8 (UTF-16 included) is refused, and all packages together add at most 2 MB. The log says it (`credits: ...`). Control characters are dropped.
- **Not gameplay:** these files are not game files. They are not part of what players must share online, they never count as a clash when two packages have the same path (the same `credits\english.txt` in thirteen packages is normal), and the manifest allows them. `validate-mod.js` checks the size and the encoding.
- The screen reads them each time it opens: no restart needed.

The file is plain text, saved as UTF-8. The screen lays it out from a few rules:

```
Imperivm HD / Release 0.1
2 July 2021

===========================================


Haemimont Games
Gabriel Dobrev, Bisser Dyankov & Assen Ivanov

==================================================

Music
Tsvetomir Hristov


Voice actors
Antonio Galvez
Carlos Ysbert
Conchi Lopez

==================================================

Thanks to everyone who backed the game
(in alphabetical order)

Aarompi
Aaron Bernabeu
…
```

- **Sections.** A line of five or more `=` (or `-`, `_`, `*`, `~`) starts a new section, drawn with a gold rule. Each section gets a line in the index on the left, which jumps to it.
- **Title.** The first line of a section is its title. A short line right below it with a number in it, such as a date, is drawn as a subtitle.
- **Roles.** Blank lines split a section into groups. A group's first line is a role (Music, Voice actors) and the lines under it are names. A group with only a title takes the next group as its names.
- **Notes.** A line in brackets, `(like this)`, is drawn smaller as a note.
- **Long lists.** More than 12 names are drawn in three columns. A role with more than 12 names, or with a note, also gets its own line in the index.
- **Plain text.** A line longer than 90 characters, such as a copyright notice, is drawn as normal centred text.

A file that doesn't follow these rules still shows: its lines are drawn centred, one after another. The scrolling speed is `PixPerSec` in the `[CreditsDescription]` section of `menuini\CreditsMenu.ini`. The images the original screen could show when a word was typed in it aren't drawn.
## Help

The help screen (F1, and the main menu's **Help** row) reads the game's own `currentlang\help.xml` in the player's language (with the `patches\currentlang\help.xml` of the active packages applied) and adds the help of each active package after it, then lays it all out from its structure. The format is the game's: nested `<topic id>` elements, each with its `<entry>` elements (`font="large"`, `hcenter`, `vcenter`, `image`, `link`, `vspacing`). What the screen does with it:

- **Side bar.** The first topic is the contents. Each `font="large"` entry in it starts a group, and the links under it are the group's rows.
- **Listings.** A topic with two or more `font="large"` headings, each followed by links that have an `image` and a one-line text, is a listing (the units and the structures, one heading per civilization). Its row in the side bar opens into one row per heading, and each heading is a page that shows its links as a grid of cards.
- **Links.** A `link` is resolved as the game does: an id among the children of the topic, or a path from the top with a leading `/` (`/contents/units/RHastatus`). A link the game wouldn't find still leads to the topic with that id, if there is one. Links that lead nowhere are shown as plain text, and `http://` links open in the browser.
- **Titles.** A topic's title is its first entry when that one is `font="large"`. A listing takes the text of the link to it.
- **Unit pages.** When a topic is the page of a class (the class has `help="contents/units/<topic>"` of its own, or the topic's id is the class id), the page starts with a card of that class's numbers as the game loaded them: health, attack and its type, armour, speed, sight, range for missile units, and the cost, time and building of its train command. A page shared by several classes (the heroes of each level, the peasants) gets no card. The units it is strong and weak against come from `data\CounterUnits.xml`, the table the computer players recruit from.
- **Keys.** The topic whose plain one-line entries are mostly `Key - what it does` is the page of keys. It shows the player's own keys from the Controls screen instead of its entries, which are only used if those can't be read (then each key is drawn as a key cap).
- **Search** looks in the titles and in every entry that isn't a link.

Anything else is shown in the order of the file: headings, paragraphs (an empty line between them), pictures with their text, and empty entries as space.

### Your package's help adds to the game's

A package's `help.xml` **never replaces** the game's help: its pages are one more group in the side bar, titled with the package's `name` (`mod.json`), after the game's groups and after the groups of the packages mounted before it. The game's topics, links and search results stay as they are.

- **Where the file goes:** `Local\<language>\help.xml`. Only the file of the language the player is using is read, with no fallback: help in another language is ignored (like `tips.xml`). A `currentlang\help.xml` in the package root (outside `Local\`) is not added: it is the old way, a replacement of the game's file, and it is not tested with this change. Use `Local\`.
- **How to write it:** the same format as the game's. The first `<topic>` is your contents page. Its links (`link`) become the rows of your group, in order, and the page itself is titled with your package's name (its first large heading is the page's text). A contents page with no links, or one with text of its own, gets a first row with the package's name that opens it. Other topics are reached by links, and the search finds every one.
- **Links:** a link in your file is looked up in your file first (`/contents/rules/duel`, or just `duel`), so another package that also has a `contents` topic cannot take it over. A link your file cannot resolve then looks in the game's help, so you can point to a page of the game (`/contents/units/RHastatus`).
- **Same ids as the game's or another package's:** nothing is merged or lost. Each file keeps its own topics, so two `contents/fog` pages are two pages, each one in its own group. What they share is only the link by path that comes from outside a file (a tip's `link`, a unit's `help=` in the classes): it goes to the first one, the game's, then the packages in mount order. The log says it once for each package (`help: topic /contents/fog of <package> hidden by <package> for links by path`). A package can't replace one topic of the game's help; to change a game page, use a patch to `currentlang\help.xml` (see [Patches](patches.md)).
- **Pictures** (`image="..."`) are looked up in the game's files as always: BMP, first pixel transparent, 52x60 box or 20x20 for names ending `ico.bmp`. Put your own under your package's folder. Two packages with a picture of the same path share the file that is mounted first, so give yours a path of its own (`gameres\icons\<package>\...`).
- **If it is broken:** a file that is empty, not XML, with no topic, over 4 MB, or with more than 20000 topics is skipped with one line in the log (`help: help.xml of <package> ...`) and the game's help is not touched. All packages together are read up to 16 MB.
- **English:** the game has no English help, so in English the engine uses its own (`imperivm-resurrected\help\english.xml`, a translation of the game's Spanish help that nobody has reviewed yet: the home page says so). It is the base, with the same groups as the game's file, and your package's help goes after it as in any other language. A language the game has no help for and the engine has none either (French...) has only the packages' groups; the **Tips** row (if there are tips) is a group of its own, first.
- **A copy of a file already there is shown once.** If your `help.xml` has exactly the same bytes as the game's, the engine's English one or an earlier package's, it is not added again (a package that ships the English help only to fill the gap should not ship it now). The log says `help: <package>'s help.xml is the same as <source>'s; shown once`. One changed byte makes it a different file, with its own group.

### What a package gets without writing any help

Every active package has a group in the Help screen, titled with its `name` (and in every language), with a first page **About** built from its `mod.json`. It needs nothing from you beyond a good manifest:

| Page line | From `mod.json` |
|---|---|
| (text) | `description`, in the player's language: the same rule as the Content screen (the player's language, else `english`, else the first text there is) |
| Version | `version` |
| Author / Authors | `authors` |
| License | `license` |
| Website | `sources.url` (or `sources.page`); a link only when it starts with `http://` or `https://` |
| Category | `category` |
| Civilizations (n) | the civilizations the package declares (`civs\*.json`), with their names in the player's language |
| Themes, Rulesets | `themes` and `rulesets`, by `name` |
| Needs | `requires` |
| Does not go with | `incompatibleWith` |

A line the manifest does not give is not shown; a package with only a name says it has no more details. Its labels come in Spanish, English and Italian (the languages of the engine's own interface; other languages read them in English). If the package also has a `help.xml` of the language, its pages are in the same group after **About**, not in a second one. The texts of `mod.json` are shown as plain text, never as markup: control characters are dropped, a description is cut at 2000 characters, a list at 30 names, other lines at 300, with `...`.

## Tips

`tips.xml` is a list of short hints. They are one more page of the help screen, **Tips**, the last row of its side bar, with *Previous* and *Next* and the arrow keys; the search finds them too. That screen is the one F1 opens in a match and the main menu's **Help** row opens outside one. The game's own file is read first, then the `Local\<language>\tips.xml` of each active package in the order the packages are mounted, and the result is one list. A tip that two files have with the same words shows once, from the first. When the list mixes sources, each tip says where it comes from: *Base game* or the name of the package (`name` in `mod.json`). The **Tips** row is not there when the language has no tips.

```xml
<tips>
	<tip link="/contents/shortcuts">
		<text>
			You can use the key combination 'CTRL'+'1' to associate
			a selection with a number.
		</text>
	</tip>
</tips>
```

- Every `<tip>` needs a `<text>`. Line breaks and indentation inside it are folded into single spaces and the window wraps the text itself. `&amp;`, `&lt;`, `&gt;`, `&quot;`, `&apos;` and `&#...;` work.
- UTF-8, with or without a byte order mark. A file saved in the Windows code page is read as that. A missing `</tips>` is fine, the game's own files lack it.
- `link` names a help topic: the tip shows a link to that page.
- Limits: a file over 512 KB is skipped, at most 1000 tips are read from it, and a tip over 2000 bytes is skipped. A file with no tip it can read is skipped and the log says so (`ui` lines starting with `tips:`).
- English has no `tips.xml` in the game: with the English language and no package that ships one, there is no Tips row. A new language gets the game's file of its `base` language like the other files above; a package's `Local\<language>\tips.xml` is only read for the language it is in.

## If something goes wrong

Look in `Logs\imperivm\imperivm-mod.log` for the lines tagged `language`. The warnings (`W`) point at the lines with errors. To also see which text files were read and which `Local\<language>\` files are in use, put `LogChannels=language:debug` under `[Debug]` in `imperivm-mod.ini`.
