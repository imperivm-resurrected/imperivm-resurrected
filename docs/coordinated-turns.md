# Coordinated turns V1.2 playtest

The Steam owner keeps the room, settings and start controls. A player elected once at match startup schedules the turns. Election never calls the Steam ownership transfer, leaves or recreates the lobby, resets connections or asks players to rejoin. Keep the existing installation and a copy of the previous DLL. An interrupted match can still end for the whole group.

## Build and run

In a Visual Studio x86 developer prompt with the usual dependencies and the Steamworks SDK, use this CMake option. Standard builds leave it off.

```bat
cmake -S . -B build/turns -G Ninja -DCMAKE_BUILD_TYPE=Release -DIMPERIVM_BUILD_TESTS=OFF -DIMPERIVM_COORDINATED_TURNS=ON -DSTEAMWORKS_SDK="%STEAMWORKS_SDK%"
cmake --build build/turns --target winmm
```

1. Distribute one identical build of `winmm.dll` to the testers. Compare its SHA-256 on all PCs. Close the game, back up each existing DLL outside the game directory and copy the test DLL next to `gbr.exe`. Leave the Steam runtime, profiles and installed content in place.
2. Launch through Steam with identical gameplay mods and simulation settings. Create a fresh **Password protected**, **Public** or **Friends only** game. Explicitly turn **spectators off** in the Game tab. Use at least three human players on separate PCs to test election, ideally four. For the password test, join from the room list. A direct Steam invitation can skip the password prompt. Check that the wrong password is refused, then join with the right one.
3. Leave the group in the same room for about ten seconds after the last join to collect samples. Start normally. Do not transfer the host. Check that the original creator retains control, nobody disappears and rejoins, and all PCs show the same owner and coordinator in the activation notice after loading. There is no separate lobby vote or mandatory delay.
4. Repeat with high latency on the owner's connection while still in the lobby, then in a fresh match with only one guest delayed. With four players and otherwise equal links, expect a different coordinator for a consistently slow owner and the owner for a single slow guest. Changing latency after activation never triggers a new election.
5. Issue commands together, compare the units on each PC and keep playing for at least 30 minutes. Test all three room types. Preserve the logs before restarting. Close the game and restore the original DLL on each PC after testing.

## Diagnostics

Under `Logs/imperivm/imperivm-mod.log`, find the access mode, measured link count, lobby history status and `coordinated turns active: tick 20, 120 ms`. The startup message `preview: ready` only confirms that hooks were installed. Compare `owner seat`, `coordinator seat` (both zero-based) and `election reason` across the group. Compare the local `membership` values before and after election **on each PC separately**. They are local generation numbers, not shared IDs. A stable generation alone cannot prove transport continuity. Watch the room and record any disconnect or new join.

Compare checked states and scheduled orders at matching ticks. Check for `coordinated turns stopped`, `BAD COMMAND` and `DESYNC`. Remove personal information before sharing logs.

## Election

The game thread samples existing Steam peer statistics about once a second in the lobby. Each peer keeps up to ten samples per remote identity. A different owner, roster, local player, room, membership generation or long polling gap invalidates the history. At handoff a connected peer can use current statistics when matching history is absent or older than 30 seconds. No additional lobby probes or external service are required.

Each observation uses ping in milliseconds and adds 5 ms per percentage point of estimated quality deficit when available. The cost is the rounded mean of these values plus the mean absolute change in consecutive valid pings. Zero denotes an unknown cost. For each pair, use the larger of the reported costs, or the only available one. A candidate's score is the sum of its links plus its worst link again. The lowest score wins, with ties between alternatives broken by lowest active native seat. Retain the Steam owner if there are fewer than three players, any pair lacks data in both directions, the owner ties for best, or the improvement is less than five times the player count in score units.

## Protocol

The V1.2 simulation signature carries `ct=12` and the wire version is 2. Use the same build throughout the group. V1.1 and the original friends-only preview are incompatible. The game starts with its normal networking. At tick 20 on the map every machine binds Steam peers to native human seats, checks the room owner, match timestamp, DLL build and rules, then broadcasts its seat map, owner and costs in `Ready`. Each peer calculates the result independently and broadcasts `Confirm`. Messages from different senders can arrive in different orders. Each receiver requires matching confirmations from the full roster before applying the first coordinated turn. Only the elected seat can publish frames. The first frame is empty. Local commands collected during agreement wait until that frame has been checked locally.

Each participant sends each command batch directly to every other participant using the existing reliable share channel and the previously unused report message ID. The coordinator timestamps arrivals on its own clock and closes a frame at 120 ms intervals. It takes at most one available batch per seat per turn, in seat order. Late batches retain their sequence and wait for the next available frame. Each receiver matches the scheduled bytes against the original sender before submitting the frame to the native command pump. Reliable delivery may still stall a receiver missing a referenced batch.

After agreement the native wait mask is cleared for this game. The preview checks the game clock, speed, turn duration and all eight native sync counters by tick across the whole roster. This replaces the original peer barrier for that session. The game thread polls for frames without sleeping. A mismatched state, invalid packet, unexpected owner or roster change, growing backlog or timeout stops the coordinated match. A unilateral return to native lockstep would risk divergent histories.

## Scope

The pilot covers ordinary Steam matches with at least two human players. Steam represents password-protected rooms as public rooms with a separate access check. The existing join and invitation rules remain in force. A public room is visible to other users. Only start with the testers you expected. A single human playing against AI cannot form a coordinated session and may return to the menu after the seat check times out.

Ranked matches, tournaments, unlisted rooms, loaded saves, spectator sessions, ongoing content sync and LAN games are outside the pilot. Do not rely on reconnect, long pauses, migration, drop handling, competitive fairness or recovery after a player quits. The coordinator has a scheduling advantage. A slow owner can still delay the native startup. Session checks and native packet length checks do not validate every gameplay action.

Run `tools\run-tests.bat`. The sampling, election, turn queue, binary protocol and multi-peer tests use simulated time and need no live Steam account. Before wider rollout, test a real Steam match on separate PCs with the same DLL, including uneven latency, stalls, simultaneous commands, pauses, surrender and disconnects. Repeat with the option off to check existing networking.
