# Step 4 (#59): multiplayer re-check of the hot switch

What this is: an audit of what two computers compare when a ruleset switch changes content in place (steps 1-3h), what a lockstep desync could come from, the gaps found and fixed, and the list the maintainer runs with a second PC. **Nothing here was run in the game**: every "proven" below is proven by reading the code (file:line at the merge of this PR into `feat/hot-switch-tails-v2`); every "predicted" is a reading of the code or of the decompiled engine that only a second player can confirm.

## 1. What the peers compare

| Check | What it covers | Where |
|---|---|---|
| **Room key** (`key` of the lobby, `OwnKey`) | The gameplay hash of the *mounted* profile (`ModsMountedProfile`), plus the civilization index table when there is one. Republished when the host switches. | `src/net/steamnet_data.cpp:96`, `src/net/steamnet_room.cpp:163`, `src/net/steamnet_callbacks.cpp:32` |
| **Hash key** (`hkey`) | The first 16 characters of the same hash, without the civilization table: what a joiner can check *before* it restarts into the host's profile (`StartSyncCheck`). | `src/net/roomcontent.cpp:21`, `src/net/steamnet_data.cpp:133`, `src/ui/mpui_sync.cpp:73` |
| **The gameplay hash** | `RulesFingerprint` of one part per gameplay package root (id, hash, `.` when its root files that replace the game's are in use) and one per active ruleset layer (id, layer id, hash), sorted by id, with game id, `kSimLevel`, `kRulesSchema` and `kScriptApiVersion`. A part that is not hashed yet makes the whole hash empty (never "equal"). | `src/mods/profilehash.cpp:11-25`, `src/mods/modrules.cpp:135-150` |
| What a file hash is made of | Every file of a package that `IsGameplayPath` says changes gameplay, by SHA-256 of its content (`rel<TAB>sha`), root and each layer apart. `mod.json`, `.fingerprint` and dot files are ignored. | `src/mods/modrules.cpp:97-132`, `src/mods/fingerprint.cpp:13-38`, `src/mods/mods_manifest.cpp:586,595` |
| **Lobby `mods` line** (`modsv` 2) | Per package: id, version, kind, `copyKey` (16 chars of the root hash), layer id, `layerKey` (16 chars of the layer hash, empty when the layer has no gameplay), layer name; `@package` for a room whose ruleset is a package with no layer. A guest finds the copy it has by id + version + keys. | `src/net/modlist.cpp:70-107`, `src/mods/mods_hotswap.cpp:530` |
| **Rules level** (`irlvl`) and **version** (`irver`) | Game id, `kSimLevel`, movement patch, `kRulesSchema` (3 on this stack, 2 on main), `kScriptApiVersion`, and the simulation signature (NewPF, AI, crash fix, turn tuning). | `src/mods/mods_problems.cpp:267`, `src/net/steamnet_api.cpp:876-910` |
| **Build** (`irbuild`, a member datum) | SHA-256 of the mod's own `winmm.dll`. The host gives a virtual IP only to members of the same build; others are turned away after 15 s. | `src/core/buildid.cpp:91`, `src/net/steamnet_room.cpp:42,70` |
| `GetCommandsChecksum` `004f5f40` | The checksum of the command **names**. **Predicted: nothing compares it**: the decompile lists no caller (only the vtable slot), and the DLL only logs it (`src/game/hotreload.cpp` `SafeChecksum`). Commands come from `data/commands/`, which is under the gameplay hash anyway. | research `P12.md`, `export/decomp/004f/004f5f40.c` |
| The engine's own sync check | Per tick, eight counters XORed (positions, orders, AI...) in `CSyncChecksums`; a split is a desync, and the DLL records which counter split (`match: desync: ...` lines). It catches a divergence only **after** it happened. | research `P12.md` (CCmdQueueSet), `src/net/rejoin_desync.cpp:143` |

`StartSyncCheck` (`src/ui/mpui_sync.cpp:37`) is the joiner's check, before it restarts: it finds or downloads the room's packages, builds a profile from them (with the room's ruleset), hashes it and compares with `hkey`. It does not run for a guest that follows a switch in place (that one compares the full key, `AdoptRoomRules`).

## 2. Audit: each kind of content a switch changes

"In the key" = changes the room key, so a peer that differs is refused or made to follow. "Proven" = by reading.

| Content | In the key? | How (cite) | Divergence that could desync |
|---|---|---|---|
| `CONST.INI`, files in `data/`, `patches/data/*` | **Yes** | `data/` and, through `patches/<target>`, the target are gameplay paths: `modrules.cpp:99`, `mods_manifest.cpp:360-363` | None if keys equal (proven). Peer A reloads at its own `LoadGameData`, B at its own: both read what is mounted at that moment (`hotreload.cpp:625`), and the key was equal while in the lobby (see 3.2). |
| Classes, commands, skills, specials, items, scripts (`units/`, `buildings/`, `mapobjects/`, `visuals/` `.xml`, `.pass`, `data/`, `events/`, `specials/`, `civs/`, `rules/`, `options/`) | **Yes** | `modrules.cpp:99-125` | Same as above. |
| `modes/*.json` | **Yes** | `modrules.cpp:100` | Same. |
| `hidden.txt` | **Yes**, when it hides a gameplay path (it takes the flag of the paths it names). Hiding only art/sound is not in the key. | `mods_manifest.cpp:313-322` | A hidden game file that is gameplay is covered. |
| Random-map data, `packs/*.bfhp`, `randommap/`, `randommapsettlements/` | **Yes** | `modrules.cpp:104-117` | Same. Pictures of random map types (`.bmp`) are not gameplay (cosmetic). |
| Loose layer folders, order of mounting | Order is **not** in the key and need not be: the mount order is canonical (kind, id, folder), independent of the profile's order. A gameplay file two packages both carry is a "problem" (use only one), not a choice. | `mods_order.cpp:158`, `modorder.cpp:46`, `modclash.cpp` (`problem` for gameplay clashes) | Proven for gameplay files. A cosmetic file two packs share can be won by a different pack on two computers (user choices `ModChoice`/`ModFileChoice` are per computer): art only. |
| `.pak` files in a layer or root | **Yes if a member is a gameplay path** (the pak file's hash counts, flag from its members). A pak of only art/sound is not. | `mods_manifest.cpp:383-402` | Same pak name with other content: the pak's own SHA-256 is hashed (proven). Pak order: a layer's paks are put below the loose layers at a switch (`mods_mount.cpp:171`) and mounted in the pack's place at start (`mods_mount.cpp:497`): only differs for a member present in two paks. **Predicted**, art only. |
| `local/<lang>/` and `local/*.pak` of another language than the player's | **No, and language-dependent**: the scan skips the paks of other languages before it flags them (`mods_manifest.cpp:384`). | Only matters if a language pak carries a gameplay member (unlikely; voices and texts). **Predicted**, not fixed. |
| `loc/*.xml`, texts of the language folders | No (cosmetic) | `mods_manifest.cpp:357` | None expected: no peer-visible text reaches the simulation. **Predicted.** |
| `gameres/` images, sounds, voices, `music/` | No (cosmetic) | `IsGameplayPath` has no such prefix | None expected. **Predicted.** |
| Sound entities (`data/sound entities/*.xml`) | **Yes** (they are under `data/`) | `modrules.cpp:99` | Covered; no simulation effect expected either way. |
| Entity art: `.ent.xml` | **Yes** (`units/ ... .xml`) | `modrules.cpp:119-123` | Covered. |
| Entity art: `.rle`, `.bmp`, `.rle.mmp` of an entity | **No** | `modrules.cpp` (only `.xml` and `.pass` count) | **Predicted risk, not provable by reading**: if the engine takes a frame count or an animation length from the picture file and ties an attack or build time to it, two computers with the same `.ent.xml` and other pictures would split. The `.ent.xml` lists the animations; nothing found in the decompile says timing comes from the picture. Kept out of the key on purpose (making it gameplay would force every art pack to be "rules content"). Test 9 checks it. |
| Maps (`scenarios/`, `adventures/`, `conquests/`, `conquestmaps/`) | No: a **content** path. The room carries the map's package (`scen` line) and a guest without that package is refused or asked to download it. | `modrules.cpp:128`, `src/net/roomcontent.cpp:9-12`, `steamnet_api.cpp` `SteamRoomContent` | A map of a ruleset's layer is not in the layer's key; the check is the package (id, version), not the layer. **Predicted** to need the same ruleset in practice, because the package's layer is what the room names. |
| `rle.mmp.tail` of a ruleset | No (graphics) | `mods_manifest.cpp:323` | None expected (graphics only). |
| Patches of a root (step 2b: adds always, the rest only under the package's own ruleset) | **Yes**, through the `.` mark of the part | `profilehash.cpp:20`, `rootrules.h` | A guest that does not have the package's ruleset mounted drops the root's replace patches and the mark: its key differs (proven). |

## 3. Divergences, by scenario

### 3.1 Peer A switched at its `LoadGameData`, peer B did not (proven by reading, protection exists)
A computer plays what is **mounted** when its `LoadGameData` runs (`src/game/hotreload.cpp:625`): `ModsReloadPlan` compares mounted with what the engine holds. The room key is computed from the same mounted profile, so key equality in the lobby = same mounted files at the start. A multiplayer game is not a kind that can switch while running (`src/mods/hotswap.cpp:378`, `mods_hotswap.cpp:284`), so a switch chosen during a match waits and never changes the match's key.

### 3.2 The window between the host's switch and the guest's follow (proven; residual race predicted)
The host republishes `mods` then `key` (`steamnet_callbacks.cpp:32-37`): two updates. The guest looks about twice a second (`mpui_room.cpp:838`, called from `mpui_tick.cpp:175`), adopts in place if it has the files (`AdoptRoomRules`, `mpui_room.cpp:815`), and gives the host's key a 4 s grace before leaving (`roomcontent.h`, `kRoomRulesGraceMs`). A guest that was Ready takes it back when the lobby data shows another layer or layer key (`RoomConfigKey`, `mpui_room.cpp:399`, `mpui_tick.cpp:185`). **What no code does**: the host never checks the guests' keys before it starts (guests publish none). The window is one Steam round trip (the guest un-readies when the update arrives); a host that clicks Start within that time starts a guest with the old rules. Predicted, small; **the start now logs both keys** (below) so a test shows it. Not fixed: a guest-published key and a host-side start gate is a protocol change that cannot be tested with one PC.

### 3.3 Same ruleset, different pak order, different file under the same name (see the table)
Gameplay files: covered by content hash, canonical order and the clash rule. Cosmetic: may differ, harmless to the simulation (predicted).

### 3.4 New DLL against old DLL (proven)
- A host or guest of the **same version text but another build** is refused both ways: the guest by `SteamVersionMismatch` (`steamnet_api.cpp:876`, "another build ... Both must install the same build", log `the room runs the build ... and this game ...`), the host by `AdmitBuild` (`steamnet_room.cpp:70`): no virtual IP, `nobuild` list, log `... turned away`. An old DLL that does not announce `irbuild` is turned away after 15 s (`buildid.cpp:91`).
- A different version text: the room's `irver` decides ("Update from the main menu" or "the host has to update").
- `kRulesSchema` is 3 on this stack (main: 2): `irlvl` differs, so the rules level also refuses an old guest of the same version text, and a room's key built by the new hash would never equal an old one. The stack is unreleased, so no further bump is needed for this PR.
- What an old DLL does with the new `hkey`/`key`/`mods` line is moot: the build check keeps it out of the room before it plays.

### 3.5 Guest without the files (proven, clear refusal)
- Joining: the room's packages are looked up (`MissingMods`); missing ones go to the download dialog (GameBanana, or the host if the author allows it), then `StartSyncCheck`, then a restart into a profile built for the room. A guest never joins half-switched: `RoomContentBlocksEntry` keeps it out until both keys are known and equal (`steamnet_callbacks.cpp:265-290`, `mpui_online.cpp:216`).
- Already inside when the host switches to a ruleset the guest lacks: `ModsFindRoomRuleset` fails (`mods_hotswap.cpp:530`), so `AdoptRoomRules` returns false, and after the grace `SteamLeaveForContent` leaves the room and `RefuseForContent` (`steamnet_callbacks.cpp:449`) opens the join-from-the-list path that downloads the content. A switch the DLL cannot do in place (read-once files, held images) takes the same road, with the restart as the fallback.

### 3.6 Joiner after a switch, rejoin, spectator, saved games
- **Joiner**: with the files and the package enabled, `AdoptRoomRules` switches in place before entering (`mpui_online.cpp:207`, log `joining a room with other rules after switching mine in place`); otherwise the restart road above. A watcher never adopts in place (`!watch`).
- **Rejoin** (a player coming back into a running match): needs `room.info.gameplayKey == SteamOwnGameplayKey()` or refuses with "Rejoining requires the same civilizations and gameplay content as the room." (`rejoin_protocol.cpp:443`, `rejoin_reload.cpp:169`). Since the profile remembers the last adopted ruleset (`RememberRuleset`), a computer that restarts mounts the rules it had.
- **Spectator**: the host refuses a viewer whose key is not its own (`spectator.cpp:449`, log `has different content`) and a viewer that finds the room's key different leaves (`spectator.cpp:1050`). A viewer does not adopt in place.
- **Saved game of another ruleset**: a room for a save is created after the host's profile was switched to the save's rules (`mpui_actions.cpp:852`, only the ruleset may differ), so the mods line and key are the save's; guests follow the key like for any switch. The room's ruleset row is fixed while a save is hosted (`ChooseRulesetInRoom`, "The room is for a saved game").

## 4. Gaps found and what was done

| # | Gap | Proven by | Fix (this PR) |
|---|---|---|---|
| 1 | **A room of the local network** let its host switch in place with the room open. A LAN guest compares the host's key only when it picks the room in the list (`LanJoin`, `mpui_online.cpp:261`) and the room has no lobby data afterwards (`g_s.room.id` is 0, `mpui_draw.cpp:152`, so `RoomFollowRules` sees no room key): the host would play one ruleset and the guests another. | `OpenRoomHost` is true for any online host, LAN included (`mpui_room.cpp:279`); `RoomFollowRules` needs a Steam room. | A LAN room keeps its ruleset: the row says "(needs a restart)" and a pick gets the "close the room and create it again" toast, log `a room of the local network keeps its ruleset` (`RoomMayChangeRulesInPlace`, `mpui_room.cpp:284,863`). |
| 2 | **A joiner that restarts for a room whose ruleset is a package without layers** (`@package`) hashed its profile without the `.` mark the host's hash has, so `StartSyncCheck` always said "the received content does not match the host's". | `StartSyncCheck` set `p.ruleset` only from a layer (`mpui_sync.cpp:55-61`); the host's part carries `.` (`profilehash.cpp:20`). | The profile gets that package as its ruleset (`RoomRulesetIsPackage`, `mpui_sync.cpp:63`), also saved in the profile the restart mounts. |
| 3 | After `AdoptRoomRules` switched and the key still differed it switched back without checking that the switch back worked. | `mpui_room.cpp:825` (before). | The result is checked; if it fails the log says so with both keys and the guest leaves the room. Both keys are in the log line in any case. |
| 4 | Nothing said, in the log, whether the two computers started a match with the same key. | | `room: match started: rules key X, the room's Y (same / DIFFERENT)` on every computer of a Steam room (`mpui_tick.cpp:372`; level `E` when different). |

Kept as they are, on purpose: `.rle`/`.bmp` of an entity out of the key (see 2); a guest that cannot adopt waits 4 s and leaves.

## 5. What stays a risk only a second player can prove

1. The start race of 3.2 (host switches and starts within a Steam round trip).
2. An entity's picture files changing timing (2, "Entity art: `.rle`").
3. A reload that fails at `LoadGameData` on one computer after the lobby said "same": it restarts (`hotreload.cpp:498`), i.e. leaves the match as a drop, not a desync. Cause could be a held image (cache state differs between the check and the load).
4. The language-dependent pak scan (2), a pak order difference for a member in two paks (2).
5. Everything about the engine's reaction on the second computer: the first multiplayer run of a hot reload on a guest has never happened.

## 6. The second-player test

See the PR body for the same list with the logs to read. Setup: two PCs, the same build of the top of the stack, the same Steam account type, the packages of step 3 on both (`clash-a..d`, `ruleset-assets-example`; `docs/plans/hot-switch-step3-test-plan.md` section 1), except where a step says otherwise. Host = H, guest = G. The log is `Logs\imperivm\imperivm-mod.log` on each PC; open it after each step (every line has the form `[time] <level> <channel>: text`; grep the text).
