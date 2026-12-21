# Loose layers, their index and the `vfs:` phase lines

How a game file is opened with many packs enabled, why that was slow, and what to read in the log when a load is slow again.

## The path of one open

`HookVfsOpen` (`src/mods/vfs.cpp`) wraps the engine's `VfsOpenCompressedAware`. After the DLL's own steps (the `imperivm-resurrected\` replacement, the file the player chose, a package's `Local\<language>\` file, a volume name, the hidden files) it calls the engine, which walks its list of file systems, newest first: one **loose layer** per mounted package folder and ruleset (`CreateLooseLayer`, `src/mods/mods_mount.cpp`), then the paks, then the game folder. A layer is a `CTransFS` whose `Open` (`RoOpen`) is ours, and it asks the disk for `mods/<pack>/<name>` through the engine's own file service.

A layer that lacks the name still goes to the disk to find out. Most names the engine opens belong to the game alone, so with 13 packs most opens made 13 failed `CreateFile` calls, and under Wine each one reads a folder to look for a spelling that differs in case.

## The index

`src/mods/layerindex.h`: `LayerFileIndex` holds the files of a layer's folder (and the folders on the way to them), from the scan the DLL makes at start (`ModsFolderFiles`, `g_scanFiles`). `RoOpen` asks it first and answers "not here" without the disk when it says `kNo`. Published by `PublishLayerIndex` whenever the layers change (start, an in-place ruleset switch, a pack loaded without a restart).

What it promises, and what keeps it from changing what is served:

- It says `kNo` only for a name it is sure of. A name Windows could read another way (`..`, `//`, a trailing dot or space, `~`, a device name, a byte that is not ASCII) is `kUnknown` and goes to the disk as before. A name that is a folder is `kYes`.
- Case and `\` against `/` do not matter, as on the disk.
- A folder with a link in it (the scan does not follow links) gets no index.
- The first 32 "not here" answers and one in 512 after that are checked against the disk anyway. If the disk has a file the index denied, the file is served, `loose layer index: ... the index is off for this session` is logged as an error and no layer is answered from the index again.
- `[Mods] LayerIndex=0` turns it off.

The known limit: a file added to a mounted package's folder while the game runs is not seen until the layers are published again (a restart or a ruleset switch).

`tests/test_layerindex.cpp` compares the layer that serves each name with and without the index over a synthetic tree, and checks the invariants above. `tools/bench-loose-layers.cpp` counts the disk calls per open for 1, 5, 13 and 19 packs (see the header of the file for how to run it, also on the real `mods\` folder).

## The `vfs:` phase lines

`VfsLogPhase` (`src/mods/vfs.cpp`) writes one line per phase: when the main menu is up ("boot to the main menu") and when the loading curtain lifts ("match load"). Counters in `src/mods/vfsstats.h`. Read it as:

```text
vfs: match load took 39000 ms: 9800 opens in 12200 ms; loose layers of the packs: 127000 asked, 120000 answered by the index, 7000 went to the disk in 400 ms (900 had the file); check for replaced files: 9800 in 300 ms; patches: 74 files in 5100 ms
```

- `opens ... ms`: time inside our open hook (the engine's walk, the patches and the other steps included). Compare it with the wall time of the phase: the rest is the game's own work.
- `asked / answered by the index / went to the disk`: the loose layers. With the index on, `went to the disk` should be about the files the layers really have; if it is as large as `asked`, the index is off or the layers have no index.
- `check for replaced files`: the `imperivm-resurrected\<path>` probe made for every open.
- `patches`: files whose patches were applied (read the game's file, apply, write the copy in `_cache\patched\`). They are made again for every match (`VfsResetPatchedAll`).

The older line `vfs: game files opened so far: ...` is unchanged.
