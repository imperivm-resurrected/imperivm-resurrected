# Thin dark lines over the fog with 13 mods (research)

Nothing here could be run in the game (Proton). Every claim is **PROVEN BY READING** (decompiled game, DLL source), **MEASURED OFFLINE** (the real files, read only, `tools/scan-sprites.js`, `src/mods/civindices.cpp` compiled on its own) or **GUESS**.

## 1. The sprite scan (MEASURED OFFLINE)

`node tools/scan-sprites.js <game folder> --paks <flattened game paks> [--json out.json]`: 13 packages and the game's paks, 4,300 descriptors, 0.5 million cells, 69 s (most of it reading the 391 MB `rle.mmp` and the tails). A descriptor is found by its first six bytes (`IMGRLE`), so `X.RLE_leg.MMP` and the inline `.rle` files are in. Checks: a side over 400 px, aspect over 12:1, rectangle not the size of the RLE2 header, data block that is not a coherent RLE, data past the end of `rle.mmp` or of the package's tail, descriptor that ends early.

| Source | Descriptors | Cells | Over 400 px | Aspect > 12 | Bad data | Rect / outside / cut |
|---|---|---|---|---|---|---|
| game (paks) | 3972 | 201080 | 560 | 91 | 0 | 0 |
| asvrmod-vii-civs | 110 | 8661 | 60 | 0 | 0 | 0 |
| caesar-mod-civs | 475 | 21878 | 564 | 0 | 0 | 0 |
| cgwar | 426 | 27760 | 212 | 4 | 0 | 0 |
| greek-civilization-mod | 784 | 48617 | 553 | 5 | **376** | 0 |
| greek-mod-1-8 | 338 | 13674 | 445 | 0 | 0 | 0 |
| greek-mod-2-3 / 2-5-3 / 2-6-1 | 459 each | ~31000 | 517 | 0 | **587** (same file in all three) | 0 |
| imperivm-legacy | 242 | 18835 | 351 | 0 | 0 | 0 |
| mci, clash-b | 48, 12 | 4181, 576 | 0 | 0 | 0 | 0 |
| mediterranevm-3-6 / alpha | 189 / 57 | 18954 / 5301 | 75 / 69 | 0 | 0 | 0 |

- **No sprite in any package has a geometry the game does not have already.** The largest of the mods is 780x699 (Caesar and Greek 1.8, `MAPOBJECTS/EUROPE/COLOSSEUM/SHADOW`); the game's own are up to 1939x1427 (`MUTABLESTRONGHOLD`). The thinnest in a mod is `cgwar BUILDINGS/KBLACKSMITH/SHADOW.RLE` 512x28 (shadow mode, 4 cells): 18:1, but it is 28 px high, not 10-15 px thick and 1000 px long.
- Nothing is 1000 px long and 10-15 px thick: **the lines are not one sprite of that size** (MEASURED for every cell of the files that exist; a sprite whose bytes were read from the wrong place is a different case, below).
- **Bad data** (the first entry of the row table is not `height * 2`, which holds for all of the 40,075 `pamm` cells of the game checked and for the 201,080 cells of the game's paks): 
  - `greek-civilization-mod` `BUILDINGS/KWALLS_g42/**` (376 cells, 94 files: every wall, gate and tower of that folder). The `pamm` offsets point into Greek 4.2's tail at bytes that are not a row table of the height the descriptor says. **The pristine 4.2 download has the same bytes** (`originals/greek-4-2-pristine`, same check): it is a defect of the original mod, not of the port. Nothing refers to `KWALLS_g42` (the 4.2's classes use `Buildings/MWalls/*`), so it is never loaded.
  - `UNITS/ISCOUT/WALK.RLE` (inline pixels, 626 KB) in Greek 2.3, 2.5.3 and 2.6.1, the same file in the three: 179 of 180 cells have row offsets of up to 56283 in a 2-3 KB block. The game's own `WALK.RLE.MMP` of that unit is fine (first entry 700 = 350 rows... as the others). **This one is loaded** (the unit is Iberia's `IScout`, in the 811 preloaded classes) and is in every profile that has any of the three, including the working 8-mod profile: it does not need 13 mods.
- The two are real defects, probably not this bug (see 4).

## 2. What the lines can be

- The report: straight lines, long, 10-15 px thick, translucent, dark/green, following the terrain height, over the fog. Sprites of the engine that are straight and follow the terrain are **walls, gates and towers** (`CVXBuilding` of the `Wall` class: `BWalls`...`TWalls` in the game, `MWalls*` in the mods, 530x446 at most) and shadows (mode 4, translucent dark). The first screenshot ("a wall") is consistent with that. **GUESS.**
- Where a pack puts walls on a random map: the 7 packs that have civilizations of Greece each add `patches/randommapsettlements/maps/1/map.obj.xml` (7 settlements each, **49 in all, with 11 distinct `id`s**, e.g. `id="36"` in 7 packs, `id="27"` in 6; 1029 pairs of their bounding boxes overlap across packs because every pack writes its templates in the same "free area, y 24192-27904"). 120 objects per pack, of them about 70 wall, gate and tower objects (`KgrWallsN`, `HTower`, `W6grGate1`...). The patches apply one after the other (the log: 7 `applied` lines at 16:11:30), and `PlaceTownTemplate` (`0058e3c0`) makes a settlement's objects from the template entry and its blend mask from the template's position in the template map. **Whether the 7 stacked sets break `PlaceTownTemplate` is not known.** The failing profiles are exactly the ones that have all 7 of these packs (see 4).
- Why the lines would be seen **in the fog**: not known (the game draws the "remembered" objects of an explored area; the black part should hide them).

## 3. The count hypothesis: civilization index (open, not killed, not proven)

- `CivIndicesAssign` (`src/mods/civindices.cpp`, compiled on its own with a stub `Json`, fed with `civs/*.json` of the packages) gives **the same 112 indices as the failing session's log** (`script constant X = n`): it is the engine's own function and the allocation is deterministic.

| Profile | Packages | Civs | Highest index | At >= 100 | At >= 112 |
|---|---|---|---|---|---|
| 5 with a tail (Caesar, Greek 4.2, Legacy, Med 3.6, Med alpha) | 5 | 45 | 54 | 0 | 0 |
| 8 without a tail (works) | 8 | 67 | 76 | 0 | 0 |
| Legacy + Greek 1.8, 2.3, 2.5.3, 2.6.1 | 5 | 48 | 60 | 0 | 0 |
| Themes (fails) | 11 | 96 | 105 | 6 | 0 |
| T-NoLegacy | 12 | 104 | 113 | 14 | 1 |
| T-All13 (fails) | 13 | 112 | 121 | 22 | 10 |

- Civs at 100 or more are all of Greek 2.x: `W5imperial`..`W6rome` (100-112) and `Wbritain`..`Wrome` (113-121). At 112 or more: `w6rome` and the ten of Greek 2.3 (`Wbritain`..`Wrome`).
- In our code: nothing treats a civilization index above 99 or 111 as special (`kCivIndexLast = 127`; the signed byte of `g_genRaces`, `HookGenerateRandomMap` and the conquest check stop at 127). `unitpreload.cpp` only lists letters and loads classes; it does not index by civilization. **PROVEN BY READING for `src/`.** What the **game** does with a race above 99 is not read: its 8-civilization tables (`GetRaceLetter`, `CVXMap` neighbours, `GetNearestRaceIndex`, `GenerateRaceZoneMap`...) are not all hooked, and I did not follow them one by one. **Open.**
- 811 classes preloaded (577 in the working 8, 245 in the 5): the preload calls `GetEntity` for the class of every unit of the letters `b c g i r`, and the classes of the mods that start with those letters are in too. Its cost is time (5.4 s) and entities (memory), not a table. The match uses 2.3 GB of 4 GB of address space (log of the failing session at the start; the hot reload lines are not in it). **GUESS** that it matters.

## 4. Which profiles fail: two counts that fit all the reports

The reports: nothing fails with 0, 1, 2 (Caesar + Greek 4.2 + 3), 5 (the 8 without a tail) or 4 (Legacy + 4 Greek) of the 7 packs with a `randommapsettlements` patch; it fails with Themes (7 of 7) and T-All13 (7 of 7). It also fits "the highest civilization index is 100 or more" (76 works, 105 fails). **The two cannot be told apart from the reports.** One run does: see the next section.

## 5. What to try in the game (the maintainer)

All with the T-All13 profile and the same random map type and seed if the map is the same each time.
1. **Run it as it is** (the DLL of this PR): read the lines of section 6.
2. **Patch count, indices unchanged:** rename `patches\randommapsettlements` to `patches\_off_randommapsettlements` in `greek-mod-2-3` and `greek-mod-2-5-3` (5 of 7 left, the civs untouched: highest index 121). Lines gone -> the stacked patches. Lines still there -> not the patches.
3. **Index, patch count the same as the working 8:** a profile with the 13 minus `caesar-mod-civs` and `greek-civilization-mod` (11 packages, 91 civs, highest index 100, 5 patch packs, the same 5 as the working profile). Lines -> the count of civs/classes (or the 4.2/Caesar are not the cause). No lines with index 100 proves little (only one civ is at 100): the next is the 13 minus `cgwar` and `greek-mod-2-6-1` (11 packages, 99 civs, highest 108, 5 patches).

## 6. The diagnostics of this PR (on by default, 60 lines a session at most, no per-frame cost)

Search `Logs\imperivm\` for `graphics: oversized sprite`, `match:` and `diagnostics:`.

```
content: graphics: oversized sprite buildings/kblacksmith/shadow.rle 512x28 (thin, pack cgwar)
content: graphics: oversized sprite buildings/mwalls/walln/layer01.rle 530x446 (big, pack greek-civilization-mod,greek-mod-1-8)
game: match: 4012 classes registered (4012 walked), 903 entities cached by name and 903 by pointer, 199 decor types set, 811 unit classes preloaded; 112 mod civilizations, index 10..121; players 1:5 2:23 ...
game: match: 1432 objects of 211 classes in the handle table; the most numerous: Gtree=412 ... (10 of them)
game: match: 6 objects of the class W6grWallsN use the entity Buildings/W6grWalls/WallN/WallN.ent.xml, which has an oversized sprite
content: diagnostics: the limit of 25 lines for the thin sprite lines of a session is reached, the rest is not written
```
- One line per sprite **file** (not per cell), the first time its cells are read in the session; "thin" is aspect over 12:1 (25 lines at most), "big" is a side over 400 px (20 lines at most: the game's own big sprites use them up, which is why "thin" has its own room); `pack` lists the packages that ship the file (`game` if none): the first is the one the VFS serves when the packs overlap... (GUESS: not checked in the log of the VFS).
- Match line 1 (the registry, the entity cache, the decor types set, civilizations and their highest and lowest index, the player slots as `player:race`), line 2 (the handle table by class, 10 most numerous), then up to 5 lines for classes whose entity folder has an oversized sprite. **Trees and the other decorations of a random map are not handle objects** (the game keeps a decor as its type number and a cell, `CVXVisibleDecorObj`), so line 2 does not count them: only the number of decor types is given (GUESS that it matters). The count of decor objects by class was **not** added: I did not find where the generator keeps them.
- What to send: the session log (`Logs\imperivm\<latest>.log`, ~1200 lines), grep `-e graphics: -e 'match:' -e 'diagnostics:'` is enough, with the map type, the profile and a screenshot of the frame where the lines are, with the date and time of the session.
- Limits: `LoadRLE` is hooked, so the size is the one in the header of each cell. The row table of a sprite whose pixels stay in `rle.mmp` is **not** read (it would map the page of every sprite at load): `tools/scan-sprites.js` does that offline. Sprites of the RLE3 kind (`CIndexAlphaRLE`) have another layout: the width and height read at +4 and +8 are then not the sprite's (none is in the files of the 13 packages or of the game: every cell of the scan is RLE2).

## 7. Not done

- The decor object count by class (3c), see above.
- A fix: nothing is proven, so nothing is changed in the game's behaviour.
- The hook is compiled by CI only (it needs MSVC): its syntax was checked with MinGW here (everything but `__try`).
