# Coordinated turns playtest

This is a test build for a group of trusted players using the same DLL. Keep the existing installation and a copy of the previous DLL. An interrupted match can end for the whole group.

## Build and run

In a Visual Studio x86 developer prompt with the usual dependencies and the Steamworks SDK, use this CMake option. Standard builds leave it off.

```bat
cmake -S . -B build/turns -G Ninja -DCMAKE_BUILD_TYPE=Release -DIMPERIVM_BUILD_TESTS=OFF -DIMPERIVM_COORDINATED_TURNS=ON -DSTEAMWORKS_SDK="%STEAMWORKS_SDK%"
cmake --build build/turns --target winmm
```

1. Distribute one identical build of `winmm.dll` to the testers. Compare its SHA-256 on all PCs. Close the game, back up each existing DLL outside the game directory and copy the test DLL next to `gbr.exe`. Leave the Steam runtime, profiles and installed content in place.
2. Launch through Steam with identical gameplay mods and simulation settings. Create a fresh **Friends only** game. Explicitly turn **spectators off** before starting. Invite the other testers. No external server or Python process is required.
3. Wait for the chat notice **Coordinated turns active for all players.** on every PC. The log under `Logs/imperivm/imperivm-mod.log` should show `coordinated turns active: tick 20, 120 ms`. The startup message `preview: ready` only confirms that hooks were installed.
4. Select and move units, use groups, issue commands together and check the same units on each PC. Keep playing for at least 30 minutes. Try switching hosts in a second game. Preserve the logs before restarting. Compare the last tick, checked state counts and order totals at matching tick numbers. Check for `coordinated turns stopped`, `BAD COMMAND` and `DESYNC`. Remove personal information before sharing logs.
5. Close the game and restore the original DLL on each PC after testing.

## Protocol

In preview builds the simulation signature carries `ct=1`. The usual build and rule checks still apply. The game starts with its normal networking. At tick 20 every participating machine binds Steam peers to native human seats, checks the room owner, match timestamp, DLL build and rules, and exchanges the complete seat map. An unconfirmed session cannot apply a coordinated turn. The first frame is empty. Local commands collected during agreement wait until that frame has been checked locally.

Each participant sends each command batch directly to every other participant using the existing reliable share channel and the previously unused report message ID. The host timestamps arrivals on its own clock and closes a frame at 120 ms intervals. It takes at most one available batch per seat per turn, in seat order. Late batches retain their sequence and wait for the next available frame. Each receiver matches the scheduled bytes against the original sender before submitting the frame to the native command pump. Reliable delivery may still stall a receiver missing a referenced batch.

After agreement the native wait mask is cleared for this game. The preview checks the game clock, speed, turn duration and all eight native sync counters by tick across the whole roster. This replaces the original peer barrier for that session. The game thread polls for frames without sleeping. A mismatched state, invalid packet, unexpected roster change, growing backlog or timeout stops the coordinated match. A unilateral return to native lockstep would risk divergent histories.

## Scope

Public rooms, competitive games, loaded saves, spectator sessions and LAN games are outside the pilot. Do not rely on reconnect, long pauses, migration, drop handling, competitive fairness or recovery after a player quits. The host has a scheduling advantage. The protocol is intended only for trusted testers. Session checks and native packet length checks do not validate every gameplay action.

Run `tools\run-tests.bat`. The turn queue, binary protocol and multi-peer tests use simulated time and need no live Steam account. Before wider rollout, test a real Steam match on separate PCs with the same DLL, including uneven latency, stalls, simultaneous commands, pauses, surrender and disconnects. Repeat with the option off to check existing networking.
