# Coordinated turns in Steam matches

Public, password-protected and friends-only Steam matches with at least two human players use coordinated turns automatically. Everyone needs the same build. The Steam owner keeps the room, settings and start controls. The group elects a player to schedule turns without transferring ownership or reconnecting. Once the coordinated session is running, the group can survive a departure when at least two humans remain. A disagreement or a timeout can still end the match.

## Build and run

The release script (`build.bat`) and fresh CMake configurations enable coordinated turns by default. For a comparison build, developers can pass `-DIMPERIVM_COORDINATED_TURNS=OFF` to CMake in a separate build directory. To build the default DLL, use a Visual Studio x86 developer prompt with the usual dependencies and the Steamworks SDK.

```bat
cmake -S . -B build/turns -G Ninja -DCMAKE_BUILD_TYPE=Release -DIMPERIVM_BUILD_TESTS=OFF -DSTEAMWORKS_SDK="%STEAMWORKS_SDK%"
cmake --build build/turns --target winmm
```

## Testing on separate PCs

1. Distribute one identical build of `winmm.dll` to the testers. Compare its SHA-256 on all PCs. Close the game, back up each existing DLL outside the game directory and copy the test DLL next to `gbr.exe`. Leave the Steam runtime, profiles and installed content in place.
2. Launch through Steam with identical gameplay mods and simulation settings. Create a fresh **Password protected**, **Public** or **Friends only** game. Enable spectators in the Game tab. Use eight human players in two teams of four. Give an additional observer the same DLL and content. For the password test, join from the room list. A direct Steam invitation can skip the password prompt. Check that the wrong password is refused, then join with the right one.
3. Leave the group in the same room for about ten seconds after the last join to collect samples. Start normally. Do not transfer the host. Check that the original creator retains control, nobody disappears and rejoins, and all PCs show the same owner and coordinator in the activation notice after loading. There is no separate lobby vote or mandatory delay.
4. Issue commands around the activation notice and compare results across the eight players. Have the observer join, watch the same actions after the configured delay and leave. Check that the player roster and coordinator remain stable. Repeat with viewers allowed but nobody watching, then with spectators disabled. Try 500 ms round-trip time on the owner and then just one guest. Changing latency after activation never triggers a new election.
5. After activation issue commands together, then have the coordinator leave. Verify a short synchronization pause, the notice naming the new coordinator, uninterrupted lobby membership and continued command execution on the remaining PCs. Repeat in fresh matches with a guest leaving, an owner who does not coordinate leaving, and an owner who also coordinates leaving. Compare using the menu to quit with closing the game window. Surrender alone may leave the player in the lobby.
6. Try a second departure after the first migration completes, leaving two opponents. Keep playing for at least 30 minutes. Test all three room types. Preserve logs before restarting. Close the game and restore the original DLL on each PC after testing.

## Diagnostics

The player log records `spectator lobby enabled` or `disabled`, the reported viewer count and delay at activation. A separate observer lobby can exist with zero viewers. If the game keeps the original transport, check the reason next to `keeping native transport`. Match `final native tick 20` with the activation line. The remote mask and the mask of nonempty batches are local seat bitsets. A mismatch at tick 21 includes the compared seats and, when different, their `netcmds` values. Neither seat can be identified as the cause from a comparison alone.

Under `Logs/imperivm/imperivm-mod.log`, find the access mode, measured link count, lobby history status and `coordinated turns active: tick 20, 120 ms`. The startup message `preview: ready` only confirms that hooks were installed. Compare `owner seat`, `coordinator seat` (both zero-based) and `election reason` across the group. Compare the local `membership` values before and after election **on each PC separately**. They are local generation numbers, not shared IDs. A stable generation alone cannot prove transport continuity. Watch the room and record any disconnect or new join.

Expect `migration started` on each survivor, then `migration complete` with the same tick, seat mask, Steam owner and coordinator. The duration in the log starts at the local freeze, after Steam notification and the grace interval. Compare checked states and scheduled orders at matching ticks. Check for `coordinated turns stopped`, `BAD COMMAND` and `DESYNC`. Remove personal information before sharing logs.

## Election

The game thread samples existing Steam peer statistics about once a second in the lobby. Each peer keeps up to ten samples per remote identity. A different owner, roster, local player, room, membership generation or long polling gap invalidates the history. At handoff a connected peer can use current statistics when matching history is absent or older than 30 seconds. No additional lobby probes or external service are required.

Each observation uses ping in milliseconds and adds 5 ms per percentage point of estimated quality deficit when available. The cost is the rounded mean of these values plus the mean absolute change in consecutive valid pings. Zero denotes an unknown cost. For each pair, use the larger of the reported costs, or the only available one. A candidate's score is the sum of its links plus its worst link again. The lowest score wins, with ties between alternatives broken by lowest active native seat. Retain the Steam owner if there are fewer than three players, any pair lacks data in both directions, the owner ties for best, or the improvement is less than five times the player count in score units.

## Protocol

The V1.4R simulation signature carries `ct=14128` and the wire version is 14. Earlier previews are incompatible. Use the same build throughout the group. The game starts with its normal networking. At tick 20 on the map every machine binds Steam peers to native human seats, checks the room owner, match timestamp, DLL build and rules, then broadcasts its seat map, owner, per-match public key and costs in `Ready`. Each peer calculates the result independently and broadcasts `Confirm`. Messages from different senders can arrive in different orders. Each receiver requires matching confirmations from the full roster before applying the first coordinated turn. Only the elected seat can publish frames. The first frame is empty. Local commands collected during agreement wait until that frame has been checked locally.

The original transport queues commands one turn ahead. Step 19 already staged its own commands and sent the batches for 20. At step 20, keep the native receive mask through the last remote packet decode. Clear it in the existing sync hash callback before the native sender builds step 21. This preserves commands issued around activation exactly once. The hash for 21 reflects commands that ran during 20.

Each participant sends each command batch directly to every other participant using the existing reliable share channel and the previously unused report message ID. The coordinator timestamps arrivals on its own clock and closes a frame at 120 ms intervals. It takes at most one available batch per seat per turn, in seat order. Late batches retain their sequence and wait for the next available frame. Each receiver checks the scheduled bytes against the direct copy. If the frame arrives first, a valid signature from the original seat allows immediate processing. The late direct copy is checked against the proof and consumed exactly once. Steam retries saturated sends independently per peer.

After agreement the native wait mask is cleared for this game. Each participant checks the game clock, speed, turn duration and all eight native sync counters by tick across the active roster. This replaces the original peer barrier for that session. The game thread polls for frames without sleeping. A mismatched state, invalid packet, exhausted message buffer or failed migration can still stop the coordinated match. A unilateral return to native lockstep would risk divergent histories.

## Local recovery and exclusion

All participants still simulate the game. A slow coordinator can therefore affect the whole group.

- When another published frame is already queued, only that guest can advance its next local deadline by 60 ms and skip extra zoom overlay work. It executes every native simulation step in order. The coordinator keeps its 120 ms interval throughout recovery.
- Just before closing a frame, the coordinator compares the next tick to each guest's oldest unconfirmed state. If 128 are pending, the new frame would create the 129th. A confirmation received before this decision can still save the seat. The limit covers 15.36 seconds of simulated turn intervals. A small persistent processing deficit can take much longer to accumulate.
- The coordinator sends a reliable `Exclude` marker to the previous participants, including the retiring peer, ahead of the next frame. It identifies the remaining seats, next tick and oldest missing tick. Receivers require the elected sender and the boundary of the ordered frame stream. Independent routes can give different local views of how far behind a player is. The coordinator's view decides.
- Drop uncommitted inputs from excluded seats and keep every published frame. Pending checks still require every remaining participant. The excluded player returns to the menu without sending a match-wide abort. The others keep their queues, history, sequence numbers and next deadline. They ignore later traffic from the retired seat and filter it from Steam membership even while its exit is pending.
- The wire roster for normal messages remains stable until a regular migration. This lets a third participant's state cross an exclusion notice without requiring a barrier. A simultaneous unrelated departure, an unavailable coordinator or a real simulation mismatch remains outside the lag recovery guarantee.

To test, compare six identical installs with a 30 ms baseline. Temporarily slow one guest, restore its speed and check for `local recovery`. Repeat with sustained load that cannot be recovered. The guest should log `local exit`. Survivors should agree on `exclusion` and the new mask, continue receiving turns without a migration pause, and agree on every common tick after the cutoff. Compare individual clocks and orders in addition to the message trace. Repeat over real Steam links before deployment.

## Spectators

The player lobby can advertise a separate Steam lobby for the broadcast. Only members of the player lobby with native seats participate in elections, orders, state checks and handoffs. Opening, replacing or closing the broadcast leaves that roster intact. The original host feeds viewers from the game's replay. Viewing, seeking and delayed playback retain the existing spectator implementation. The broadcaster and players still share network capacity. If the broadcaster leaves, viewers may lose the stream even if play continues. A coordinator change alone does not move the broadcast.

## In-game handoff after an ordinary departure

1. Every 250 ms each client independently checks the original lobby and match, the remaining Steam identities and the published owner. The existing Steam owner update can take time to settle. A stable smaller roster for one second starts the handoff. Filter out seats previously excluded at the turn limit before considering a normal departure. Each seat keeps its original number.
2. Each survivor stops at a tick boundary, holds newly issued commands and publishes a `Freeze` after its previous inputs and state checks on the reliable channel. All survivors must agree on the smaller roster, its owner and the coordinator. Keep the incumbent if present. Otherwise run the original election on the surviving seats using their agreed pre-match costs and the current Steam owner.
3. Use the highest next tick executed by a survivor, breaking ties by lowest seat. This seat sends the missing suffix of its last 128 executed frames in `Replay`. Each peer compares overlapping frames and executes only missing ones through the usual command pump. An unpublished or unexecuted proposal cannot advance the group.
4. The sender signs each input once with an ephemeral Windows CNG ECDSA P-256 key and SHA-256. The signed data binds the lobby, match, Steam identity, seat, sequence, command count and original bytes. If a departing sender vanished midway through a broadcast, a receiver missing its direct copy can verify the replay against that sender's initial public key. Private keys stay in memory.
5. Every survivor sends `Resume` after reaching the agreed tick. Require identical histories, all surviving state checks and uninterrupted sequence numbers. The strictly smaller mask identifies the new group. A new message may overtake another peer's final confirmation and is held until agreement. Ignore delayed traffic from retired identities. Rebuild the coordinator's queue from the remaining direct batches, retaining their original sequences. Discard unapplied orders from departed seats. Reset the next deadline to 120 ms ahead.

## Scope

Steam represents password-protected rooms as public rooms with a separate access check. The existing join and invitation rules remain in force. If the local player is the only human and the game expects no remote players, the session keeps the original transport, including when playing against AI. A momentarily incomplete Steam roster alone cannot trigger that decision.

Ranked matches, tournaments, unlisted rooms, loaded saves, viewing clients, ongoing content sync and LAN games stay on their original paths. The handoff requires a running session and at least two remaining human players. It cannot restore an ended match, add or re-admit players, force Steam to detect a silent network outage, or override the game's victory conditions. A second exit during agreement, a prolonged stall, contradictory membership, an invalid signature or a gap beyond the replay window can stop the game. The coordinator has a scheduling advantage. A slow owner can still delay native startup. Session checks and native packet length checks do not validate every gameplay action.

Run `tools\run-tests.bat` from a clean test build. Run `build\tests\test_turnmigration.exe --matrix` for 608 additional combinations of leaving seat, slow seat, timing and in-flight delivery. The sampling, election, turn queue, binary protocol and multi-peer tests use simulated time and need no live Steam account. Before wider rollout, test a real Steam match on separate PCs with the same DLL, including uneven latency, stalls, simultaneous commands, pauses, surrender and disconnects. Repeat with the option off to check existing networking.
