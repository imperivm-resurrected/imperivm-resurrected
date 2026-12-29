# Rulesets

A ruleset is the global rules of a mod in a folder that is only mounted when the host of a room chooses it. One package can carry its civilizations **and** the rules of its original mod, and the rules of different mods never overlap, because a room mounts only one ruleset.

Use it when a mod changes more than its own civilizations: `CONST.INI` values, the stats and orders of the game's own units, game modes, options, scripts that the game reads by name, items, neutral classes and graphics, `hidden.txt`. If that content sits in the package root, it is mounted whenever the package is enabled, it changes the base game for every room and it collides with the same files of other mods.

Example: [`ruleset-example`](examples/ruleset-example). Template: [`ruleset`](templates/ruleset).

## What goes where

| Where | What | When it is mounted |
|---|---|---|
| The package root | Civilizations (`civs\`, their classes, `specials\`) and whatever the package needs in every room | Whenever the package is enabled, as always |
| `rulesets\<id>\` | The global rules, laid out like a mod root: `patches\`, `data\`, `packs\`, `local\`, `modes\`, `options\`, `events\`, `rules\game.json`, `hidden.txt`, `rle.mmp.tail`... | Only when a room chooses that ruleset |

A package counts as a **rules** package (required content in a room, not "optional"; a change to it needs a restart) if its root or any of its rulesets holds gameplay files, `patches\data\const.ini` included. A package with only `mod.json` in its root and all its gameplay in `rulesets\` is a rules package. `"kind"` in `mod.json` can only raise this, never lower it.

The civilizations of every enabled package stay selectable in a room whatever the rules are (the host adds them with **Edit civilizations**, see below), but a room starts with only one pack of them. Nothing forces you to move the files of a mod that already works: the root keeps working as before, and `rulesets` is optional.

## Declaring them

In `mod.json`:

```json
"rulesets": [
  {
    "id": "community",
    "name": {"english": "Community rules", "spanish": "Reglas de la comunidad"},
    "description": {"english": "The balance of the community mod."},
    "path": "rulesets/community"
  }
]
```

| Field | What it does |
|---|---|
| `id` | Lowercase letters, numbers, `-` and `_`; up to 24; unique in the package. The game stores it in the profile, the room and the saves, so do not change it once published |
| `name` | Text, or object per language. What the host sees in the **Ruleset** combo and the room shows. If it is missing, the `id` |
| `description` | Text, or object per language |
| `path` | The folder, `rulesets/<id>` if omitted. It has to be inside `rulesets\`, and no ruleset can be inside another one or share the folder of another |

A ruleset that breaks one of these rules is ignored, and its package's card in the content manager says why.

## How the host chooses it

- In **Create room**, the **Ruleset** combo, next to **Content**, lists the game's own rules (*Original (HD)*), the rulesets of the packages that are in the chosen content profile, and one entry *<package> (original ruleset)* for each package of the profile that has civilizations (`civs\*.json`) and **no** ruleset. If the choice is not the one that is loaded and cannot be [switched without a restart](#switching-without-a-restart), the button reads *Restart with this ruleset*: the game restarts with it and the host creates the room again, as when changing the content.
- In the skirmish room, the **Ruleset** row, the first of **Game options**, does the same: picking another ruleset switches it at once when it can be [switched without a restart](#switching-without-a-restart), and otherwise restarts the game (nothing is lost, because the match has not started).
- The ruleset is saved in the profile (`"ruleset": {"pack": "<folder>", "id": "<id>"}`). A profile mounts at most one. `"id": ""` (or no `id`) is the entry *<package> (original ruleset)*: that package without a layer. It mounts no extra files, so choosing it never needs a restart as long as no ruleset is mounted (going from a ruleset to it, or the other way, restarts unless both rulesets qualify for the [switch without a restart](#switching-without-a-restart)).

### Which civilizations a room starts with

One Ruleset entry is one pack of civilizations, strictly, not a mix:

| Entry | Civilizations a new room allows |
|---|---|
| *Original (HD)* | only the game's |
| A ruleset of package P, or *P (original ruleset)*, where P has civilizations | only P's |
| A ruleset of package P, where P has no civilizations (rules only) | only the game's |

The civilizations of the other enabled packages are not in that default. The host adds them, or takes the default away, in the room lobby: **Game options > RULES > Edit civilizations** lists every set of the content profile as a toggle (at least one stays on), applies at once and sends a player whose civilization is left out back to *Random*. A package with civilizations **and** rulesets keeps one entry per ruleset and has no *(original ruleset)* entry. If you want players to be able to pick your civilizations in the base game's rules, a package without `rulesets` already does that: it appears as *(original ruleset)*.

A player who joins a room with another ruleset switches to it by itself when the pair can be [switched without a restart](#switching-without-a-restart) and the player has the exact package; otherwise gets the usual *This room uses other content* dialog: the game downloads what is missing, restarts with the room's ruleset and returns to the room.

## What it does to the rest

- **Order.** The mounted ruleset goes right above its package: where both have the same file, the ruleset's is used. Against other packages it follows the package's place in the [load order](reference.md#1-mod-structure).
- **Patches, civilizations, modes, events, options, `rules\game.json`, `hidden.txt`, `local\` and `packs\`** inside a ruleset are read exactly as in a root.
- **Multiplayer.** The gameplay hash of the package covers its root only; each ruleset has its own, and the room checks the root of every package plus the ruleset it mounts. Two players can have another copy of a ruleset the room does not use.
- **Saved games.** A save records its ruleset. Loading it under another one (or under none) switches to the saved one without a restart when the pair qualifies for the [switch without a restart](#switching-without-a-restart); otherwise it behaves like a rules pack that is not enabled: the game offers to restart with the saved one. Whether the game survives a save loaded under other rules, for example when a unit class is removed, has not been tested.
- **Content manager.** The card of a package lists its rulesets. The ones that change the same gameplay files as the ruleset of another package are shown as an alternative to it, not as a problem: they can never be mounted together.

## Switching without a restart

Choosing another ruleset normally restarts the game, because the game reads almost everything a ruleset carries once, when it starts. When the ruleset only holds the kinds of files below, the DLL makes the game read its data again between two matches and **no restart is needed**. There is nothing to turn on.

The game reads classes, commands, items, skills, specials, scripts and `CONST.INI` once, when it starts. When the next match (or the loaded game) starts, the DLL frees those tables, reads them again with the rules that are mounted now, and sets back the values the game had looked up once. This is done at the start of the match, before anything of it exists.

| Kind of file in the ruleset folder | What the DLL does when the ruleset is switched |
|---|---|
| `patches\data\...` (`.xml`, `.ini`, `.vs`): class and command XML, `items.xml`, `bonus.xml`, `AI.INI`, `CONST.INI`... | builds the patched copies again |
| `data\...` (`.xml`, `.ini`, `.vs`): new or replacing files, such as game modes in `data\GameScripts` or item scripts | mounts the ruleset's folder of loose files in place (and takes the other one out) |
| `modes\*.json` | builds the lobby's list of modes again |
| `hidden.txt` | sets the hidden files from the new ruleset |
| Maps: `.bfhp`, `.bmp` and documents in `scenarios\`, `adventures\`, `conquests\`, `conquestmaps\`; `packs\*.bfhp`; `randommap\<Name>\*.bmp`; `randommapsettlements\` | mounts them in place: the game lists these folders from disk when a window asks and opens a map when a game is made |
| Entity art: `.ent.xml`, `.rle` and `.bmp` in `units\`, `buildings\`, `mapobjects\` and `visuals\` (the sprites and the definition of what is drawn) | takes out of the game's entity cache, with its own `UnloadEntity`, only the entities whose folder has a changed file |
| Sounds: `.wav` and `.ogg` in `sounds\`, `music\` and `local\<language>\voices\` | mounts them in place: the game opens an audio file each time one plays |
| Sound entities: `data\sound entities\*.xml` and patches to them (what a name like `VoiceRHastatus` or `BarracksSelect` plays) | frees the game's table of sound entities and makes the game read the folder again |
| Texts: `loc\<language>.loc.xml` (or `loc\<language>\*.loc.xml`), `local\<language>\` and `patches\currentlang\` files that are `.xml`, `.txt` or `.ini` (`tips.xml`, `help.xml`, `copyrights.txt`, `game.loc.xml`...) | the game's own `SetLanguage` clears the table of texts and reads `CurrentLang\game.loc.xml` again, served with the mounted `loc\` files merged in; then the commands, items and classes are read again with it |
| Images of a match (`.bmp`, `.rle`) in `gameres\icons`, `gameres\cmdbar`, `gameres\infobar`, `gameres\noteicons`, `gameres\help`, `gameres\conversations` (also written `ui\...`) and `minimap\zoom<n>\entities\*.bmp` | mounts them in place and **empties the game's picture caches** (below) so the new match is not handed the old picture of the same name |
| Pictures of the menu windows (`.bmp` in `ui\menu\`, `gameres\menu`) and the pictures of `currentlang\` (`AdventureDefault.bmp`, `ConquestDefault.bmp`, `MenuBackground...`) | the same, and a picture that a window of the game still holds keeps the restart (below, *Images*) |
| Layouts the game reads each time: `data\interface\cmdbar\*.ini` and `infobar\*.ini` (also `gameini\...`, and as patches), `data\interface\help\*.ini`, `ranks.xml` | nothing: the game opens them when a match starts, when the help opens or when online play is entered (`frames.ini` also makes it load its button frame again) |
| Layouts of the editor: `data\interface\editor\*.ini` (also `editorini\...`, and as patches) | nothing: the editor, a game of its own made after the switch, reads them when each of its dialogs is shown |
| Files opened when used: `minimap\zoom<n>\terrain\...\*.bmp`, `outlines\zoom<n>\*.bmp`, the grounds of `terrain\` (`.vq`, `.bmp`), `movies\*.avi`, `data\copyrights.txt` | nothing: the game opens them when a match, a minimap picture or a video asks, and keeps nothing |
| `mapobjects\decors\decors.ini` | empties the entity cache as a new season does, so the next match reads it |
| `.pass` files (and a file called `pass`) next to an `.ent.xml` | with the entity art: the entity loader reads the footprint when it loads the entity |
| Files that nothing reads: `splash.ini`, `endsplash1.ini`, `endsplash2.ini`, `.txt` and `.xsl` under `data\` (but `copyrights.txt`), `decors.ini.orig`, `decors.ini.generated`, `.cur` files in `cursors\` (`ui\cursors`, `gameres\cursors`: the game's cursors are resources of `gbr.exe` named by `id=` in `data\cursors.xml`, and the `file=` is dropped) | nothing: a ruleset cannot change the mouse cursors with a `.cur` |

A ruleset may also hold nothing at all (the game's own rules and *<package> (original ruleset)* do).

**Where it works.** In every kind of game: a skirmish (also a replay), a campaign (adventure), a conquest, the editor and a multiplayer room. The ruleset is chosen in the skirmish room or in *Create room* (the host can also change the **Ruleset** row of an **open online room**: the entries that cannot be switched in place say *(needs a restart)*), and the next game of any kind, started from the menu or loaded from a save, plays with it: the DLL reads the game's data again at the start of that game, on the empty game object, the same way for all of them. The Load screen of a game that is running (skirmish, campaign or conquest) switches too: the ruleset is mounted when the new game starts, after the running one has been torn down, never while it is alive. In the editor and in a multiplayer game the restart is asked first, as before. A guest whose room changes its ruleset, or who joins a room with another one, switches its own by itself if it has the exact package and the pair qualifies; otherwise it does what it did before (download what is missing and restart). A saved game of any kind (skirmish, campaign, conquest) made with another ruleset loads without the restart too. Every computer reloads at its own `LoadGameData`, from the ruleset it has mounted, so all of them build the match with the same tables; the log prints the checksum of the command names, which is the same line on every computer.

**Texts.** The game's texts are one table, read once from `CurrentLang\game.loc.xml` when it starts. Everything that shows a text asks that table when it needs it, or when its definition is read (commands, items, classes, skills: the reload reads them again, after the table). The DLL makes the game read the table again before that, between two matches, and the windows that are built for a match show the new texts. A window that stays open keeps the texts it was built with until it is built again (the menus: their skin is the player's, not a ruleset's). The splash screens (`splash.ini`, `endsplash1.ini`, `endsplash2.ini`) are only read when the presentation is on, and the DLL turns it off: they are ignored. Voices are in `local\<language>\voices\` and are not texts.

**The graphics tail of a ruleset (`rulesets\<id>\rle.mmp.tail`).** The game's sprites are small `.rle.mmp` descriptors in its paks that point into `rle.mmp`, a 391 MB file that the game maps into memory **once, when it starts** (`InitRleImageSystem`; the mapping is closed at exit). A sprite made from a descriptor does not copy its pixels: `LoadRLE` reads the `"pamm"` reference, asks `CMappedFileSource::GetData(offset)` for an address and keeps it (it owns nothing, and nothing checks it against the size of the file). A package's tail is appended to a copy of that file by the DLL (`_cache\rle.mmp`, base + tail) which the game maps instead: a tail in the **root** of a package is mounted that way with the profile and stays, whatever the ruleset is (the five of the ported packs: 18 to 97 MB of civilization art). A ruleset's tail is different: **the game maps its own `rle.mmp`, and the DLL answers `GetData` itself for the offsets past the end of it, from a read-only view of the tail file** (a hook on `GetData`; a pointer into the game's own part is passed through). A switch changes which view answers; the views stay mapped for the rest of the session (a sprite made from a tail may be alive in a cache the reload keeps), so the cost is the address space of each tail visited, not memory and not another 391 MB. The sprites made from a tail are in the entities whose `.rle.mmp` descriptors (and `.ent.xml`) are in the ruleset's folder, which are among the files that come and go: the reload takes those entities out of the entity cache ([entity art](#switching-without-a-restart)) and the classes load them again with the pointers of the new tail. That the tail was made for this game's `rle.mmp` (its size and sha256, read from the tail's header) is checked at the switch (hashing the 391 MB takes a few seconds the first time; the answer is kept in `_cache`). **Only one tail at a time**: if a package of the profile has a tail in its **root**, the file the game maps already has it, a ruleset's tail cannot be served beside it, and switching to or from a ruleset with a tail restarts the game (the dialog says so); that is the same rule as ever (a profile can use only one tail). The `shrink-mod.js` of an old mod makes a package's tail; a ruleset's is made the same way into the ruleset's folder, with its descriptors in `units\<name>\` (or `buildings`, `mapobjects`, `visuals`).

**Maps.** Nothing of a map is kept between games: the lobby's map list, the campaigns and the conquests are listed from disk each time their window opens, a `.bfhp` is mounted as a volume when its game is made, and the random map generator reads `data\randommap\*.rm.xml` (the types in the *Map type* dropdown: a ruleset's `Random: Anillo` appears under that ruleset and disappears under another), the pictures of `randommap\<Name>\`, its tables and `Packs\RandomMapSettlements.bfhp` (or the loose `randommapsettlements\`, the city templates) each time it generates. So a ruleset's maps are there as soon as its folder is mounted. The `.pak` files of a ruleset are covered below.

**Entity art.** The game loads each entity (the `.ent.xml` of a unit, a building, a map object or a visual, with every picture and animation it names) once and keeps it in a cache by the name the class gives (`entity="Units/RHastatus/RHastatus.ent.xml"`) until it exits or the season changes. Since the reload keeps that cache (emptying it lost about 25 MB each time) a ruleset's sprites would be handed the old entity. Every file of an entity is in the folder of its `.ent.xml`, so between two matches the DLL takes out of the cache, with the game's own `UnloadEntity` (which frees what the entity holds), the entities of the folders where a file changed, and nothing else; the classes read again by the reload load them from the mounted files. A decoration (map object) is also pointed to by the passability grid, so a change in one of those empties the cache as the game does for a new season. An entity the game never loaded is not in the cache and costs nothing. The `.pass` file an entity names (`pass_file=`) is read by the entity loader and goes with the entity. The pixels packed in `rle.mmp.tail` are covered by the tail rules below.

**Sounds.** The files are opened through the game's file system each time a sound plays, and DirectMusic is given a stream, not a name: nothing of them is cached, so a ruleset's voices, effects and music are heard as soon as they are mounted. What a name means is a table: the sound manager reads `data\sound entities\*.xml` once, when the game starts (the voice of every unit is an entity, `VoiceRHastatus.xml` lists `CurrentLang/voices/RHastatus/1.wav`...), and `PlaySound` looks the name up in it. A ruleset with an entity file (or a patch to one) makes the DLL free that table between two matches, as the manager's destructor does, with the sound code locked, and call the game's `LoadSoundEntities` again. Until now such a file in a ruleset was accepted as data and **never read again**: it now takes this path. If the game has no sound (`Sound=0` in `Config.ini`) there is no table and nothing to do.

**Images.** The game keeps the pictures of its interface in caches that last until it exits: one by file *name* (command icons, item, skill and class icons, queue icons and portraits, the cost icons of the texts), one for the windows' layouts (images, INIs and fonts, trimmed only past 512 KB) and the frame of the command-bar buttons (loaded once per race). None is a surface: the game draws from bitmaps in memory. A new match that asks for `gameres\icons\RHastatus.bmp` is handed the bitmap the last one loaded, whatever file is mounted now. So, between ShutdownGameDataSystems (the tables and the old game's windows have let go of their pictures) and InitGameDataSystems, the DLL makes the game's own code free everything nothing uses (the purge of the file cache, `Trim(0)` of the interface cache) and sets the command-bar frame to load again; the new match loads the mounted files. Nothing that something still uses is freed, which would leave a window drawing from freed memory. If the name of an image that changes is still cached after that (something that stays loaded uses it), the DLL does not show the old picture: the game restarts instead, and the log names the files. The restart dialog is the one every switch that cannot be done in place gets, and says why. How to try it and the log lines: the [clash example](examples/ruleset-clash-example/README.md#images-in-place-clash-a-and-clash-b-with-gameres).

**What still restarts.** A switch restarts the game when the ruleset it leaves or the one it reaches holds **any** file of the kinds below (the Ruleset row says *(needs a restart)*, the restart dialog names the first three files, and the validator warns about the ones it can tell from the path). Every other file is one of the kinds in the table above. So per ruleset: if yours has none of these, it switches in place.

| Restarts: the file | Why |
|---|---|
| `civs\`, `specials\`, `options\`, `events\`, `rules\` | the game reads them once, when it starts |
| `fonts\`, the other files of `cursors\` and `gameres\cursors`, `gameres\selections`, `data\cursors.xml` | the game loads them once, at start (`CCursorManager::LoadFile`, `LoadCursorA`) |
| `gameres\interface`, `gameres\common`, `gameres\editor` (also written `ui\...`) and anything else under `ui\` outside the folders of a match, and the menu pictures above | a window reads them when it is built and keeps them while it lives |
| `menuini\`, `commonini\`, `data\interface\menu`, `data\interface\common` and the rest of `gameini\` and `data\interface\` (and patches to them) that the table above does not list | the layouts of the windows that stay, read once |
| A `.pak` in `patches\` | only the paks of `packs\` and `local\` are mounted and taken out in place |
| A file under `data\` that is not `.xml`, `.ini` or `.vs`; a patch outside `patches\data\` (to `units\`, `buildings\`...); any other folder | not one of the kinds the reload covers |
| A graphics tail in a package **root** when the ruleset has one too | the game already maps the root's; see above |

Voices, sounds and music do **not** restart: they are in the table above. A `.pak` in `packs\` or `local\` is judged member by member (what is inside it, as if loose): it restarts only if one of its members is in the table above, or if it cannot be read.

**If the reload fails or finds something it cannot set back, the game restarts by itself with the ruleset you chose**: it never goes on half switched. The log (`game: hot reload`) says which step. The line `hot reload (after Init): ... trainRHastatus costgold = N` shows the cost the game holds for the Roman hastatus, which tells whether the new rules are live.

What the player sees: the **Ruleset** row of the skirmish room changes at once, the button of *Create room* keeps reading *Create room* when the pair qualifies, and the next match plays with the new rules. For any other pair the button reads *Restart with this ruleset* and the game restarts.

Things to know when you use it:

- The game copies some constants into private variables the first time it needs them and never looks at the file again (`DamageAmplify`, the production of settlements, the combat costs of hero skills...). The DLL sets those copies back when it loads the new file, so every constant follows the ruleset. A constant that no ruleset changes is not affected.
- A saved game keeps what it stored (timers already running when it was saved); load it under the ruleset it was saved with, or let the game switch to it.
- In a room, the host's key and the `mods` line follow the ruleset that is loaded.
- A loose `data\const.ini` (not a patch) replaces the game's file instead of patching it; it is a file in `data\` like the others.
- `[Resolutions]` and the other sections the game reads only at start-up keep the values the game started with.
- Loose files of the ruleset that another package also ships take priority over the other package's, while the ruleset was switched in place (it is mounted in front of the list).
- The global files of the root of a rules package come and go with the ruleset ([above](#the-root-of-a-rules-package-adds-it-does-not-replace)): switching to a ruleset of another package ignores the ones of the package you leave and mounts the ones of the package you reach. They count as files of the ruleset for the table above, so a package whose global root files are all `data\` files of those kinds still switches in place, and one with a game icon among them restarts. Choosing the package itself (a package with civilizations, or with such root files, and no ruleset) is a switch of the same kind.
- The list of modes of a dialog that is already open is not refreshed until the dialog is shown again.
- The game keeps one list of random-map templates for the whole session; a switch does not change it.
- An old `imperivm-mod.ini` that still has `ConstHotReload` or `FullHotReload` under `[Mods]` is fine: both keys are ignored.

Examples: [`ruleset-const-example`](examples/ruleset-const-example) (only `CONST.INI`), [`ruleset-rooms-example`](examples/ruleset-rooms-example) (a command, a mode, `hidden.txt`).

## Where art, sounds and texts go

The files of a big mod that you can see and hear fall in three classes. Put each one where the host's choice of ruleset can pick it:

| Class | Examples | Where |
|---|---|---|
| **1. The art of a civilization**, under names of its own | `units\MyUnit\...`, `buildings\...`, `gameres\icons\MyUnit.bmp`, `gameres\cmdbar\Actions\train MyUnit.bmp`, its sounds and voices | the **package root**, as always |
| **2. Global in-game files that replace the game's** | a new `gameres\icons\RHastatus.bmp`, `sounds\Notifications\barrack idle.wav`, `local\<language>\voices\RHastatus\1.wav`, `loc\<language>.loc.xml` that rewrites the game's texts, a replaced `.ent.xml`, `.rle` or `.pass` of a game unit | a **ruleset** (`rulesets\<id>\`), because it is the host who chooses it and only one is mounted. In the root of a rules package they are ignored unless one of its rulesets is chosen ([below](#the-root-of-a-rules-package-adds-it-does-not-replace)). The room's key does not cover images, sounds and texts, so players may have different ones |
| **3. The menu skin**: menu INIs, backgrounds, buttons, lobby pages, tips and help (`menuini\`, `data\interface\menu\`, `gameres\menu\`, `menubackground.bmp`, `logo*.bmp`, `tips.xml`, `help.xml`) | the look of the menus | **not a ruleset**: it is a skin, a feature of its own that is not there yet. Leave it in the package root until then |

A ruleset is mounted like a package root, so everything the root can hold works in it with the same paths: loose files at the game's paths, `loc\<language>.loc.xml`, `local\<language>\` (loose or `local\<language>.pak`, only for players of that language) and `rle.mmp.tail`. If two rulesets of a package replace the same file, only the one the host chose is used. Example: [`ruleset-assets-example`](examples/ruleset-assets-example) (a text, a voice, a sound, a button and a portrait). The log (`layer file served: ...`) says which files of the ruleset the game opened.

### The root of a rules package adds, it does not replace

The root of a **rules package** (one with `civs\`, or any package whose root holds gameplay files, or that says `"kind": "rules"`) may **add** files to the game but may not **replace** the game's. A loose file of that root at the path of a file the game already has is **global**: it would change the game for every room. So it is mounted **only when the ruleset in use is one of that package's own** (one of its `rulesets\<id>\`, or the package itself when it declares none: the entry that is called by the package's name, which a package without civilizations gets too when its root has such files; for a package without civilizations the root is its ruleset). Under another package's ruleset, or the game's own rules, it is ignored and the game's file is the one used. A file with a name the game does not have (`units\MyUnit\...`, `gameres\icons\MyUnit.bmp`) is always mounted, and so is everything in a package that is not a rules package (cosmetic art, maps): the rule does not touch them.

How "the game already has it" is decided: the DLL reads, once, the names in the index of every `Packs\*.pak` and `local\*.pak` (the ones under `currentlang/`) of the game, and the loose files of the game's `Units\` and `Currentlang\` folders, and compares the root's paths with them, in their real form (`gameres\icons\x.bmp` is `ui/icons/x.bmp`). It does not depend on the profile, the language or the load order, and the validator (`--game`) uses the same list. The menu skin (`menuini\`, `gameres\menu\`, menu backgrounds, logos, tips and help) is **not** global: it stays in the root and applies as before. **Limitation:** the files inside a `.pak` of the root (`Packs\`, `local\<language>.pak`) are **not** filtered: the engine mounts a `.pak` whole, so the ones in it that replace the game's apply under every ruleset. Put game-replacing files in a ruleset (the validator warns about a `.pak` in the root of a rules package).

What the player sees: the card of the package in **Options > Content** says that they apply because the package's ruleset is in use, or, when it is not, shows as a **problem** how many rule files of the package are ignored (and the first names). That count covers every language the package has files for (`Local\<language>\`), not only the game's current one, so it does not move when the player changes the language; the ones that are byte for byte the game's own file are left out of it and shown as a note (they change nothing: delete them from the package). The log says it at the start of the game. The files that are ignored are not shared with anyone, so they are never a clash and never offered in *Shared files*. Two packages that carry the same file with the same bytes are not a clash either, and nor is a menu skin file (they are not listed, whatever the bytes); a file with other bytes at the same path is, as before. Between two packages that both have a file at the same path *and are both mounted*, the one first in the load order is used as before (packs are sorted by kind: cosmetic above content above rules, then by `id`, with `requires`, `loadAfter` and `loadBefore` first), but a civilization package's root can no longer beat the ruleset the host chose. [`ruleset-clash-example`](examples/ruleset-clash-example) shows it, with the table of what is shown under each ruleset.

**Saved games remember it.** The file `<save>.mods.json` next to a save names the ruleset of each package by its layer (`"ruleset": "plain"`); a save made with the package itself as the ruleset (its root files that replace the game's mounted) records `"rulesetPackage": true` on that package instead, and a save made under the game's own rules records nothing. Loading a save from another ruleset switches to the one it was made with, in place when the switch qualifies (data files only) and with the restart dialog when art is involved, and the details of the save in the Saves screen name the ruleset it needs (*<package> (original ruleset)* for the package itself). An older version ignores the field and sees what it always saw. A room says the same thing with the `@package` line of its mods list.

The multiplayer key of a room is the one of the packages and the ruleset: it does not change. A package's gameplay hash still covers all of its root, ignored files and skipped patch operations included, so two players have to have the same ones; what is mounted follows from the ruleset, which is in the key.

### Patches in the root: add anywhere, change only under your own ruleset

The same rule applies to the **patches** (`patches\`) in the root of a rules package. A patch operation that **adds** something the game does not have always applies: an XML `<add>`, a `<set>` of an attribute the node does not have, a new INI section, key or `+Line`, script code with `@top`, `@bottom`, `@before` or `@after`. An operation that **changes or deletes what the game already has** is *global* and applies only when the ruleset in use is the package's own (one of its `rulesets\<id>\`, or the package itself when it declares none), exactly as for the loose files above. Under any other ruleset, or the game's own rules, it is skipped and the game's value stays. The global operations are:

| Format | Skipped unless the package's own ruleset is in use |
|---|---|
| XML | `<replace>` and `<remove>` of a node the game has; `<set>` of an attribute the game's node has with **another value**; `unset` of one of its attributes |
| INI | `Key = value` of a key the game's file has with another value; `-Key` of one of its keys or lines (a `-Key` followed by `Key = value` is one change) |
| `.vs` script | `@replace` of a script line |

Setting a game's value to the value it already has changes nothing and is not counted. What the patch itself added counts as added, so a later operation of the same patch on it (changing or removing the node, key or attribute it just added) applies. A patch file that mixes both is applied **in part**: the adding operations apply and the changing ones are skipped; one `<set>` that adds an attribute and changes another applies the added one. The log says it per file: `patch: (clash-c) data/commands/rbarracks.xml applied; 1 operations skipped: they change what the game has and apply only when a ruleset of this pack is chosen (set /commands/cmd[@name='trainRArcher'])`.

The patches of the interface (`menuini\`, `gameini\`, `data\interface\...`) are **exempt**: they always apply, like the menu skin (a skin of its own is planned). The patches of a ruleset (`rulesets\<id>\patches\`) are not affected: they apply when the ruleset is chosen, whatever they do.

How an operation is classified: against the game's own file, which the DLL reads from the game's `Packs\data.pak` when it scans the package (the same way for every player of that version of the game, whatever the load order), and, at the moment the game opens the file, against the file as it is given. The scan counts the changing operations of each package; the card of the package in **Options > Content** shows how many are skipped (and the first few) or that they apply, the log says it at the start of the game, a ruleset switch rebuilds the patched files (no restart: they are data), and the multiplayer key marks a package whose changing operations are active, as for the loose files. The validator (`--game`) warns about each patch file with changing operations: *N operation(s) of this patch change what the game has... move the file to a `rulesets\<id>\` layer*. Adding is fine anywhere, so a civilization that only registers itself (commands, items, AI scripts, new constants) is not affected.

**The other special files of a root are not changed by this rule**: `loc\<language>.loc.xml`, `hidden.txt`, `modes\`, `rules\game.json`, `options\`, `events\`, `specials\` and `rle.mmp.tail` of the root apply whenever the package is enabled, as before.

None of these files can be switched in place: a ruleset that has any of them is not one of the cases of [Switching without a restart](#switching-without-a-restart), so changing to it restarts the game.

The validator helps (warnings, never errors): in a rules package (with `civs\`, or with gameplay files in its root), a file of the root that the game already has (`--game <game folder>` is needed to compare) is reported as *global in-game file in the root of a rules package* (the game ignores it unless a ruleset of the package is chosen), and a `.pak` in that root as a warning (it is not filtered); a menu skin file inside a ruleset is reported as *menu skin file in a ruleset layer*.

## Limits

- A `.pak` in the root of a rules package (`packs\*.pak`, `local\*.pak`) is mounted whole: the rule that ignores the root's files that replace the game's does not look inside it, so they apply under every ruleset. The validator warns about it; put those files loose in a ruleset layer.
- A profile can use only one `rle.mmp.tail` (unless `[Mods] MultiTail=1`, which is off by default and still untested in a game: then the tails of package **roots** can be on together, each in a window of its own, see `[Mods] MultiTail` in the [reference](reference.md); a tail in a ruleset still counts as one at a time). The one in the ruleset that is mounted counts as its package's, so a package cannot have a tail in its root and in a ruleset; two rulesets can each have theirs, because only one is mounted.
- Do not put `[Resolutions]` in the `const.ini` of a ruleset: the screen resolutions are not part of the rules a room chooses. Keep that section in the package root.
- The host chooses the ruleset before the room exists. The host can change it in an open room when the switch needs no restart; two rulesets cannot be mixed. Switching restarts the game, except in the cases of [Switching without a restart](#switching-without-a-restart).
- The **Ruleset** combo only lists rulesets of packages that are in the profile.
- Some files, such as `AI.INI` and `SKILLS.INI`, are read by the game in ways this guide cannot describe. Try your ruleset in a room before publishing it.

## Validating

```
node tools\validate-mod.js <your mod folder>
```

The validator checks each ruleset as a root of its own, with the folder's path cut off, and reports the problems with the path of the file. In `mod.json` it reports an `id` that is not valid or is used twice, a `path` outside `rulesets\`, a folder that does not exist, rulesets inside one another, and an `rle.mmp.tail` both in the root and in a ruleset. In a ruleset it reports `[Resolutions]`. Files under `rulesets\` that no ruleset holds are reported as a warning. See [Validating a mod](validating.md).
