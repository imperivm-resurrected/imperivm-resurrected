# Several `rle.mmp.tail` at once (#121)

Study and first implementation. Nothing here could be run in the game (Proton on Linux). Every claim is labelled **PROVEN BY READING** (decompiled game, DLL source), **MEASURED OFFLINE** (the real files, read only, `tools/rle-tails-report.js` and `tests/test_rletail.cpp` with `IMPERIVM_MODS_DIR`) or **GUESS**.

## 1. The format and the hook

**How the game reads a sprite** (PROVEN BY READING, `imperivm-iii-research/export/decomp`):

- `InitRleImageSystem` (`0060/00609ee0`) opens `"rle.mmp"` once, at start, with `OpenMappedFileSource` (`addr::kOpenMappedFileSource`, hooked by `HookOpenMapped`, `mods_rle.cpp`). The file is memory-mapped (`CreateFileMapping` + `MapViewOfFile` of the whole file, `0067/0067b390`); the mapping is closed at exit.
- A `.rle.mmp` is a small loose-or-pak **descriptor**: `IMGRLE`, mode, current cell, columns, rows, and per cell a rectangle and an `RLE2` block. In a descriptor the cell's pixel data is replaced by `"pamm"` + a **u32 absolute byte offset into the mapped `rle.mmp`** (`LoadRLE`, `0065/0065b330`: it reads `pamm`, then the offset, and asks the source for an address). The cell's `dataSize` is in its `RLE2` header.
- `CMappedFileSource::GetData(this, offset)` (`0067/0067b2c0`, `addr::kMappedFileSourceGetData`) is `view base + offset`, **no bounds check**. `LoadRLE` stores the returned pointer in the image (`piVar3[4]`, "not owned") and never asks again. So an offset is turned into an address **once, when the descriptor is read** (PROVEN for `LoadRLE`, the only caller of the `pamm` path; that no other code keeps or caches an offset is a GUESS, item 4 of section 5).
- Only the `RLE2` cell has this layout in the five mods. A `RLE3` (`CIndexAlphaRLE`) cell writes `pamm` + two offsets (`SaveRLE`); this study does not know the whole layout of it, so the code treats it as "cannot be moved".

**What the DLL does today** (PROVEN BY READING):

- `rletail.cpp:73` `RleTailFileOffset(baseSize, tailFileSize, offset)`: the tail file is a 56-byte header (`IMPRTAIL`, base size, sha256 of the game's `rle.mmp`) and then the bytes that go after the game's file; byte `offset >= baseSize` is at `56 + offset - baseSize`; -1 past the end.
- A package-**root** tail: `PrepareRleMmp` (`mods_rle.cpp`) builds `_cache\rle.mmp` = game's + tail (`BuildCombined`) and `HookOpenMapped` makes the game map that instead. Only the first provider counts.
- A **ruleset** tail: the game maps its own file and `HookGetData` (`mods_rle.cpp:125` before this change) answers the offsets `>= baseSize` from a read-only view of the tail file (`g_activeTail`, one at a time); `mods_hotswap.cpp:250` makes the switch restart if a package's root already has a tail.
- `mods_order.cpp:334` (324 when the issue was written): every pair of packages with a tail gets the "Only one content pack can add graphics to rle.mmp" problem.
- `shrink-mod.js` (`sdk/tools`) builds a tail as the bytes of the mod's `rle.mmp` from the first byte that differs from the game's, moves them to `gameSize + (offset - from)` and rewrites the `pamm` offset of every descriptor cell that pointed at or after `from` (`moved()`), so **every tail is made as if it were the only one: it starts at the game's size**.

**Measured on the five real tails** (MEASURED OFFLINE, `node tools/rle-tails-report.js <mods>`):

| Package | Tail bytes | Descriptors (`.mmp`) | Cells in the tail | Covered by cells | In an earlier tail too |
|---|---|---|---|---|---|
| Caesar Mod | 60,114,743 | 475 | 18,611 | 87.8 % | 0 |
| Greek Civilization 4.2 | 97,178,329 | 784 | 46,593 | 87.8 % | 37.5 MB |
| Imperivm Legacy | 53,265,813 | 242 | 17,108 | 89.2 % | 1.5 MB |
| Mediterranevm 3.6 | 30,164,667 | 189 | 15,353 | 96.0 % | 24.8 MB |
| Mediterranevm alpha | 17,874,284 | 57 | 3,309 | 45.6 % | 7.8 MB (all) |

- All five have base size 410,048,673 (the game's `rle.mmp`), so **their address windows overlap completely**: every offset in `[410048673, 410048673 + 17.8 MB)` means a different sprite in each of the five. Confirmed: two tails cannot be served by a lookup on the offset alone, whatever the hook does.
- Sizes are in decimal MB (the game's `rle.mmp` is 410.0 MB, the issue's 391 is MiB). Every cell is `RLE2` with `pamm`, 0 damaged descriptors, 0 cells that cross the game's end or the tail's end, 0 descriptors inside a `.pak` or `.bfhp` (the `.bfhp` maps carry their sprites inline: 0 `pamm` cells in 191 of them). The 5 packages have 0 rulesets.
- Laid one after the other the windows end at byte **668,646,509** (< 2^31): they fit the u32 offset and leave `0xffffffff` ("none") free. 5 packages (1747 descriptor files, 100,974 tail cells) all move correctly in `tests/test_rletail.cpp`.
- Some descriptors have names like `STONE_PILE.RLE_leg.MMP`: they must be found by content (`IMGRLE`), not by the suffix `.rle.mmp`. 2 of the 1747 are named like that (Legacy and Med 3.6, `MAPOBJECTS\ITEMHOLDERS`).
- 21 descriptor paths are in two packages (Caesar/Legacy, Legacy/Med 3.6, ...), **byte-identical** in both; the 29 tail cells they hold have identical graphics in every owner's tail.
- The sprites are **visual only**: `ProfileGameplayHash` (`profilehash.cpp`) hashes gameplay paths (`IsGameplayPath`: `.xml`, `.pass`... not `.rle.mmp`), and `rle.mmp.tail` is skipped by the scan before any hash (`mods_manifest.cpp`, PROVEN BY READING). A different tail does not change the lobby `mods` line. The sprite's size and offset in a descriptor could change selection boxes (GUESS: they do not feed the simulation, as today with one tail).

## 2. Options

| | Idea | Verdict | Why |
|---|---|---|---|
| **(a) windows + moved descriptors** | Each tail gets a window one after the other after the game's file. `HookGetData` answers by window. The `pamm` offsets of the descriptors of every tail but the first are moved by `windowStart - baseSize` when the engine opens them (the VFS gives a copy in `_cache\rle\<delta>\...`, the mod files do not change) | **PROVEN-possible** (format and hook by reading; the relocation and all 5 tails MEASURED) | The offset is read once and becomes a pointer, `GetData` is already a hook that can answer past the game's size, the descriptors are loose files that go through our VFS (as the XML patches do). Needs the engine test of section 5 |
| (a') slots built into the tail (`baseSize + slot * 2^k`, as the issue's idea (a)) | `shrink-mod.js` writes each tail for a fixed slot | Not recommended | Each tail would be made for one slot: two third-party mods built for the same slot clash again, and the 5 ports (community-mods) would have to be rebuilt. The DLL's move does the same with no change to any tail |
| (b) merged tail | The DLL concatenates the tails in `_cache` (the game maps 410 + 259 = 669 MB as one file) and moves the descriptors as in (a) | Possible, not chosen | Same descriptor move as (a) (so it needs everything (a) needs), plus ~669 MB of disk per composition and a 669 MB copy to rebuild when the set changes; it can not be hot-switched. Its one advantage is that it does not need the `GetData` hook (the combined file is the path in use today). Keep as the fallback if the hook proves unreliable |
| (c) port side: standalone `.rle` | Rebuild the 5 sprite sets with their pixels **inside** the descriptors | Format-possible, **risky** | The pixel bytes referenced by the cells are 230 MB (vs 259 MB of tails: -11 %) and the descriptors would grow by 229 MB, so disk is not the problem. The problem is memory: an inline `RLE2` cell makes `LoadRLE` allocate and copy the pixels into the game's 32-bit heap (`GetPtrPool` + read, "owned" = 1) for every sprite of every entity that is loaded, instead of lazy pages of a mapping that costs address space only; the game is already at ~1.9 GB after an editor session (reported). Not measured in the game (GUESS) |
| (d) merged + deduplicated | Build the tail so that each distinct sprite is stored once and move each cell, not each file | Later, optional | MEASURED: 71.7 MB of the 219.8 MB of distinct sprites (33 %) is a sprite another tail already has (Med alpha 100 % of its 7.8 MB; Med 3.6 87 %; Greek 4.2 44 %). It would cut disk and address space by that; it needs a build step (hash 247 MB) and a cell-level table |

**Address space** (GUESS for what the 32-bit game and Proton do with it): (a) maps one view per tail, **259 MB in all** for the 5 (247 MiB), on top of the game's 410 MB mapping: 669 MB, the same as the one combined file of (b) would be, and 161 MB more than Greek 4.2 alone today (507 MB). Views count against the address space, not against memory; the pages are touched lazily. The existing views of ruleset tails already work this way. The DLL logs the total once (`graphics: N tails share rle.mmp (X MB of address space ...)`) so the maintainer can see it next to the memory trace.

## 3. What is recommended and what was implemented

**(a)**, behind `[Mods] MultiTail=1` (`config.h`, default **off**). In `src/mods`:

- `rletail.h/.cpp`: pure and unit-tested: `RleWindowsPlan`, `RleWindowAt`, `RleDescriptorCells`, `RleRebaseDescriptor`.
- `mods_rle.cpp`: `PrepareRleMmp` collects every package with a tail, in the profile's order. **Only with the setting on and two or more tails**, `ActivateMulti` checks everything and then publishes a window table (`g_multi`) that `HookGetData` consults first; with one tail, or the setting off, or any check failing, **the old code path is used unchanged** (the first tail, as the combined file or as a ruleset's view). Checked before anything is published: the hook is installed; every tail was made for this game's `rle.mmp` (as today); the windows fit below 4 GB; every `.mmp` file of every tail package is loose (none in a `.pak`), a valid `IMGRLE` with only `RLE2` cells that lie inside the game's part or inside their own tail; a path that two packs have with the same bytes points to the same graphics in both tails.
- `vfs.cpp` `OpenRleMoved` (after `OpenPatched` in the open path) / `ModsRleMoved`: for a name that is in the table, the engine's file is read, matched **by its bytes** to the pack it came from (so the order the loose layers are mounted does not matter) and the game gets a copy in `imperivm-resurrected\_cache\rle\<delta>\<path>` with the offsets moved. The first tail's files are not touched (delta 0). Anything that is not one of the tails' files (the game's own, a pack without a tail) is passed through.
- `mods_order.cpp:334` (the same line): no "Only one content pack ..." problem between two packages that both have a tail **in the root** when the setting is on, the hook is in, and no check has failed in this session (`RleTailsMayShare`). A failed check puts a specific problem on the card (`SetProblem`, translated in `translations.json`) and brings the old line back. A tail in a **ruleset** keeps "only one at a time": its window would have to stay still when the ruleset is switched (see open questions).
- Logs (one line per fact, no spam): a line per window with its range and delta; the total address space; the first sprite served from each window; the first moved descriptor; one warning if the game asks for an offset that is in no window (a descriptor that was not moved).
- `tools/rle-tails-report.js`: the measurement script. `sdk/reference.md` and `sdk/rulesets.md` mention the setting and `sdk/CHANGELOG.md` has a line (it is a modder-visible capability once the maintainer turns it on).

Not done: the validator (`validate-mod.js`) still says "a profile can mount only one tail" in its ruleset warning, which stays true for rulesets. A check that a package's `.rle.mmp` files are loose and `RLE2` would go with the default switch.

## 4. Tests without the game

- `tests/test_rletail.cpp` (runs in CI): windows (the five lengths, the 4 GB limit, a zero-length tail), `RleDescriptorCells` (RLE2, empty cells, inline cells, RLE3, cut files, a header that claims 16 million cells), `RleRebaseDescriptor` (moves only tail cells, signed delta, nothing written when any cell is wrong, game's part never moves), **the single-tail regression** (`TheFirstWindowIsTheTailOfToday`: window 0 answers exactly as `RleTailFileOffset(baseSize, ...)` and its descriptors are byte-identical), two tails answering each their own sprite.
- Same file with `IMPERIVM_MODS_DIR=<game>\mods` (skipped without it): the five real tails, every `.mmp`: 1747 descriptors, 100,974 cells moved into the right window, the byte the game would get through the moved offset is the one the descriptor meant, 322,627 checks, 0 failures (MEASURED OFFLINE, built with g++ on Linux against a stub `windows.h`; **MSVC and the DLL build are for CI**).
- The DLL side (`ActivateMulti`, the hook, `OpenRleMoved`) has no unit test: it needs the game's VFS and the 391 MB `rle.mmp`.

## 5. In-game checklist for the maintainer

Set `[Mods] MultiTail=1` in `imperivm-mod.ini` and restart. Profile: the five packages (Caesar, Greek 4.2, Legacy, Med 3.6, Med alpha), plus the rest if you like.

1. **Content screen.** No "Only one content pack can add graphics..." on any of the five. If one card says "Its graphics cannot share rle.mmp...", read the log line `graphics: the tails cannot share rle.mmp:` (it names the file).
2. **Log at start.** `graphics: window 0..4 is the tail of ...`, `graphics: 5 tails share rle.mmp (247 MB ... 1747 descriptors checked, ... moved)`; the check of each tail's sha256 happens once per file (a few seconds the first time).
3. **A match per mod.** One civilization of each of the five in a skirmish; every unit, building, shadow and animation looks right (the first window's, Caesar's, is the one that did not change: if only the others are wrong, the move is wrong; if all are wrong, the hook is). The log must have `the first sprite from window N` for N = 0..4 and **no** `which is in no tail's window`.
4. **The experiment that only the game answers.** Cache of decoded sprites by offset: play a second match with different civilizations from the first without restarting and check that the sprites do not get mixed up (`LoadRLE` keeps the pointer, so a cache by offset would be keyed by what the descriptor says now, which is the moved offset: it should be fine; GUESS).
5. **Memory.** `[Debug] MemoryTrace=1` with the five on vs Greek 4.2 alone: the working set should be about the same (views are lazy); the address space (the log line) is +161 MB over Greek 4.2 alone.
6. **Single tail, the case that works today.** With the setting on and only Caesar, or with the setting off and the five: the log must not mention windows (`graphics: rle.mmp extended with ... from caesar-mod-civs`), and Caesar looks as before.
7. **A ruleset with a tail** (`clash-b`'s `tailed` example) beside a package with a root tail, with the setting on: the problem line is still there and a switch restarts, as before.
8. **Multiplayer.** Two PCs on the same version, same five packages: the lobby accepts the same profile (the `mods` line does not hash sprites); a match with civilizations of two of the packs. A PC without `MultiTail` can join one with it: sprites are not shared in the lobby (GUESS).

## 6. Risks

- The pointer the game keeps stays valid only while its view stays mapped: views are never unmapped in a session (as for ruleset tails), and a table that is replaced is kept.
- The DLL moves a descriptor when the engine opens it by name. A descriptor that reaches the game another way (inside a `.pak`, which is refused up front; a `.mmp` opened by a code path that does not use the VFS, not seen) would keep its old offsets and show another pack's sprite or, past the last window, a damaged sprite (the warning above).
- 32-bit address space: +259 MB of views (see section 2). Not measured in the game.
- Two packs with the same descriptor path and same bytes but different graphics (not in these five) are refused, not guessed.
- The cost of the check at start: 1747 small files read and one `memcmp` per shared cell; the combined file of today needs a 391 MB copy the first time, this needs none.
- The Content screen shows no problem before the profile is mounted (the check needs the files); after a restart a failed check shows its card problem. The setting is the maintainer's switch until then.

## 7. Open questions, with defaults

- **Tails in rulesets next to others.** Default: not supported (one at a time, restart on a switch). To support it, give every tail of every enabled package and ruleset a window of its own at start, whether it is mounted or not, so a ruleset switch never moves a window and the entities that are not reloaded keep working.
- **Order of the windows.** Default: the profile's order, the first tail's descriptors untouched. Changing a profile's order moves the windows; the moved copies in `_cache\rle` have the delta in their path, so a stale one is never served.
- **Turn it on by default.** Default: off until items 1-6 of section 5 pass; then the validator can warn about `.rle.mmp` in a `.pak` and about RLE3 cells.
- **Deduplicating (option d).** Default: no; revisit only if the 259 MB of address space turns out to matter.
- **Doing it at the port side too.** The ports need no change. `shrink-mod.js` could write `RLE2`-only and loose descriptors as it does today; nothing to do.
