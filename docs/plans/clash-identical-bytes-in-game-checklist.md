# Identical bytes, dead menu paths and ignored root files (#113): what to try in the game

Nothing here could be run in the game. What was **built and unit-tested** is in the pull request (`tests/test_modclash.cpp`, `tests/test_rootrules.cpp`, `tests/test_fingerprint.cpp`). The numbers below are **predictions** from the measurement in community-mods PR #81 (`docs/plans/cross-compat-analysis.md`, sections 3.2-3.4), replayed on a reduced fixture; the in-game run is what turns them into results.

## What is a clash now

- The same path with the **same bytes** in every package that ships it: not a clash. No *use only one*, not counted in *wins* / *loses*, no choice offered. The game compares the SHA-256 that the fingerprint already keeps per file (`.fingerprint` of each package, cached by size and last write time), so the first start after this version reads nothing it did not read before.
- Different bytes at the same path: as before (the first package in the load order serves it; a gameplay file is a problem unless one package names the other).
- Menu skin paths (`RootIsMenuSkin`) and the main menu's own files (`IsMenuShellFile`): never shared, never in the value notices ("Changes the same values as X in file ...").
- `gameres\x.bmp` in one package and `ui\x.bmp` in another are the same path.
- Three packages that share a gameplay file: every pair that differs is a problem, not only the winner against each loser.
- Until the hashes are ready (a moment after the scan, the progress bar of Options > Content) the screen shows the old, byte-blind numbers; it redraws by itself when they arrive.

## Predictions for the profile `Themes` (13 packages)

| What the Content screen showed | Prediction |
|---|---|
| Hard "use only one" files | **118 in 8 pairs -> 28 in 6 pairs** (the 90 identical copies are gone). Left: asvr-g4.2 (10), g4.2-malp (12), asvr-cgwr (2), g1.8-malp (2), asvr-mci (1), caes-lega (1) |
| Pairs gone from "use only one" | caes-g1.8 (11 identical `.pass`), lega-m3.6 (7 identical `.pass`) |
| Shared paths that count in wins / loses | 1379 -> about 164 (the 186 with other bytes, minus the 22 menu skin ones). The "wins 30 loses 599" of Greek 2.3, "wins 2 loses 672" of 2.5.3 and "loses 684" of 2.6.1 should go to a handful (they share 600-670 paths, all identical among the three) |
| Value notices ("Changes the same values as X") | the interface INI ones (`menuini\`, `data\interface\menu\`) are gone; the `[GamePlay]` keys of `data\const.ini` (8 pairs) and the editor INIs stay |
| "It has problems" | still about 9 of 13: the 5 with the **`rle.mmp.tail`** problem (Caesar, Greek 4.2, Legacy, Med 3.6, Med alpha) are untouched on purpose (G2, not in this change); the 28 files with other bytes in 6 pairs are real clashes and stay a problem until the ports rename them (Asvr, MCI, CGWAR, Greek 1.8, Caesar, Legacy are the other ends); Med alpha, Legacy and Greek 4.2 get the ignored-root line as well |

## What to try

With the profile `Themes` (or any two packages that ship copies of one file):

1. **Two packages with the same file.** Put the same `data\x.xml` in two packages: no *use only one*, no choice in *Shared files*. Change one byte in one of them and reopen Content (or wait for the hashes): *use only one* comes back on both, and the first in the load order still serves it (the log's `file ... comes from` line, or the file in game).
2. **The tail problem still shows.** On Caesar, Greek 4.2, Legacy, Med 3.6 and Med alpha: *Only one content pack can add graphics to rle.mmp, and X also does*. It must not go away.
3. **Menu skin.** Two packages that both ship `ui\menu\button.bmp` or `menuini\mainmenu.ini` with other bytes: nothing about them on the cards, and no value notice for their `menuini` patches. A package that ships `data\interface\editor\...` with another value than a second one: the notice stays.
4. **Ignored root files.** Mediterranevm alpha (478 root files at game paths, a rules package with no ruleset) in a profile whose ruleset is the game's own: its card shows a **problem** *N rule files of this package are ignored ...* with N the files that differ from the game's. Imperivm Legacy: *2 rule files ... ignored* as a problem and *12 files of its root are the game's own, byte for byte* as a note (the 12 `units\ghero1\*.rle.mmp`). Change the game language in Options and reopen Content: **N does not change** (Greek 4.2 had 4 or 197 depending on the language).
5. **Choose the package's own ruleset.** For Mediterranevm alpha choose its own ruleset (or the package itself in the room's *Ruleset* row): the problem gives way to *files of its root replace the game's: they apply because a ruleset of this pack is in use*.
6. **The player's choice of whose file.** Two packages with a cosmetic file of different bytes: *Shared files* still offers the choice, and the one chosen is served. With `gameres\x.bmp` in one and `ui\x.bmp` in the other the pair is now listed as sharing; picking the other package for it may not take effect (known limit, below), and the load order decides.
7. **Log.** `fingerprints computed (...)` as before; no new line. If the Content screen is slow to settle with 13 packages on a cold start, say so: the hash cache is `.fingerprint`, the same file the room fingerprint uses.

## Known limits (open)

- A cosmetic file that two packages spell with different volume names (`gameres\` / `ui\`) is listed once under the first owner's spelling; "use this one" for the other spelling is not looked up by the mount (`PublishChosenFiles` tries `mods\<pack>\<path>` with that spelling only).
- A file inside a `.pak` has no per-file hash here, so two packs that ship the same file inside paks are still a clash. The hash of a pak member would need the pak's index at scan time.
- The ignored-root comparison reads the game's own file from its pak (or the loose `Units\` / `Currentlang\` folder) once per ignored root file, in the background after the fingerprints: a few hundred files at most (478 for Mediterranevm alpha). It was built, not run against a real install: check the log for `fingerprints computed` and that the card settles.
- Only one `rle.mmp.tail` at a time (G2) is not touched.
