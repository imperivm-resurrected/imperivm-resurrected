# Coordinated turns

Every online match with at least two human players takes its turns this way, and there is no other: normal rooms, ranked matches, tournaments and games of the local network. Everyone needs the same build. The Steam owner keeps the room, settings and start controls. The group elects a player to schedule turns without transferring ownership or reconnecting. Players can leave, crash or lose their connection at any moment and the rest play on; the last one left goes on alone, with the game's own turns. Only a simulation that is no longer the same on every computer ends the match.

The game's own network turns (lockstep) only bring everybody through the loading, up to turn 19 of the match. There is no option, vote or failure that brings them back while two people play: whoever cannot follow the turns is out of the match, and the rest go on.

## Build and run

To build the DLL, use `build.bat`, or a Visual Studio x86 developer prompt with the usual dependencies and the Steamworks SDK.

```bat
cmake -S . -B build/turns -G Ninja -DCMAKE_BUILD_TYPE=Release -DIMPERIVM_BUILD_TESTS=OFF -DSTEAMWORKS_SDK="%STEAMWORKS_SDK%"
cmake --build build/turns --target winmm
```

## Testing on separate PCs

1. Distribute one identical build of `winmm.dll` to the testers. Compare its SHA-256 on all PCs. Close the game, back up each existing DLL outside the game directory and copy the test DLL next to `gbr.exe`. Leave the Steam runtime, profiles and installed content in place.
2. Launch through Steam with identical gameplay mods and simulation settings. Create a fresh **Password protected**, **Public** or **Friends only** game. Enable spectators in the Game tab. Use eight human players in two teams of four. Give an additional observer the same DLL and content. For the password test, join from the room list. A direct Steam invitation can skip the password prompt. Check that the wrong password is refused, then join with the right one.
3. Leave the group in the same room for about ten seconds after the last join to collect samples. Start normally. Do not transfer the host. Check that the original creator retains control, nobody disappears and rejoins, and the logs of all PCs name the same owner and coordinator (nothing is shown on screen). There is no separate lobby vote or mandatory delay.
4. Issue commands during the first five seconds, around the activation, and compare results across the eight players. Have the observer join, watch the same actions after the configured delay and leave. Check that the player roster and coordinator remain stable. Repeat with viewers allowed but nobody watching, then with spectators disabled. Try 500 ms round-trip time on the owner and then just one guest. Changing latency after activation never triggers a new election.
5. After activation issue commands together, then have the coordinator leave. Verify a short stop, the game's own notice of who left, uninterrupted lobby membership and continued command execution on the remaining PCs. Repeat in fresh matches with a guest leaving, an owner who does not coordinate leaving, and an owner who also coordinates leaving. Compare using the menu to quit with closing the game window. Surrender alone may leave the player in the lobby.
6. Try a second departure after the first migration completes, leaving two opponents. Keep playing for at least 30 minutes. Pause and resume from each PC, with orders given at the same time. Play a match of two and have one leave: the other has to go on. Have a player crash and come back from Multiplayer. Test all three room types. Preserve logs before restarting. Close the game and restore the original DLL on each PC after testing.

## Diagnostics

The player log records `spectator lobby enabled` or `disabled`, the reported viewer count and delay at activation. A separate observer lobby can exist with zero viewers. `taken over after tick 19` says that the game's own turns ended there, and `waiting for the others` that this computer has said that it is ready. `not needed` gives the reason in a replay, a broadcast or a game without network. A mismatch at tick 21 includes the compared seats and, when different, their `netcmds` values. Neither seat can be identified as the cause from a comparison alone.

Under `Logs/imperivm/imperivm-mod.log`, find the access mode, measured link count, lobby history status and `coordinated turns active: tick 20, 120 ms`. The startup message `preview: ready` only confirms that hooks were installed. Compare `owner seat`, `coordinator seat` (both zero-based) and `election reason` across the group. Compare the local `membership` values before and after election **on each PC separately**. They are local generation numbers, not shared IDs. A stable generation alone cannot prove transport continuity. Watch the room and record any disconnect or new join.

When the coordinator leaves, expect `migration started` on each survivor, then `migration complete` with the same tick, seat mask, Steam owner and coordinator. The duration in the log starts at the local freeze, after Steam notification and the grace interval. Compare checked states and scheduled orders at matching ticks. Check for `coordinated turns stopped`, `BAD COMMAND` and `DESYNC`. Remove personal information before sharing logs.

## Election

The game thread samples existing Steam peer statistics about once a second in the lobby. Each peer keeps up to ten samples per remote identity. A different owner, roster, local player, room, membership generation or long polling gap invalidates the history. At handoff a connected peer can use current statistics when matching history is absent or older than 30 seconds. No additional lobby probes or external service are required.

Each observation uses ping in milliseconds and adds 5 ms per percentage point of estimated quality deficit when available. The cost is the rounded mean of these values plus the mean absolute change in consecutive valid pings. Zero denotes an unknown cost. For each pair, use the larger of the reported costs, or the only available one. A candidate's score is the sum of its links plus its worst link again. The lowest score wins, with ties between alternatives broken by lowest active native seat. Retain the Steam owner if there are fewer than three players, any pair lacks data in both directions, the owner ties for best, or the improvement is less than five times the player count in score units.

## Protocol

The simulation signature carries `ct=18128` and the wire version is 18. Earlier previews are incompatible. Use the same build throughout the group. A computer whose hooks are not available carries `ct=0`, so it cannot share a room with the rest.

The match starts like this:

1. The game loads and runs turns 0 to 19 with its own networking. The original transport queues commands one turn ahead: turn 19 leaves those of turn 20 staged. The native receive mask is cleared in the sync hash callback of turn 19, after its last packet is decoded and before the native sender builds turn 20, so no command is lost or repeated and nobody waits for a native packet of turn 20. While the match waits on turn 20, the game still answers whoever lacks a packet of turn 19.
2. Every computer binds Steam peers to seats as well as it can and broadcasts `Ready`: its seat, its per-match public key and its link costs. What each player says of their own seat counts more than what the others guessed, so a player whose seat was not known yet, or was guessed wrong, is put right there (`Session::Introduce`). A viewer cannot take a player's seat.
3. One computer decides who plays: the room's owner, as soon as everybody still in the room is ready. After 15.36 seconds it goes on without whoever has said nothing. If the owner does not decide, the next seat does 3 seconds later, and so on. It broadcasts `Open`: the seats, the owner, the elected coordinator, and everybody's keys and costs, from which each computer checks the election.
4. Whoever gets an `Open` passes it on before anything else of the match, so one computer that only reached some is enough. If two were decided at once, everybody keeps the same one: more players, then the lower mask, then the lower decider.
5. Turn 20 is always empty and runs at once on every computer, without waiting for anybody. Commands given meanwhile wait until it has run, and messages that arrive before that are kept for later (`Session::Begin`). Whoever is not in the match is told as a drop on turn 21 (`Frame::dropped`), with the AI in their place as always.

If nobody else is left, the last player goes on alone. In a match of three or more, a computer that hears nobody takes itself for the one that is cut off and goes to the menu. Only the elected seat can publish frames.

Each participant sends each command batch directly to every other participant using the existing reliable share channel and the previously unused report message ID. The coordinator timestamps arrivals on its own clock and closes a frame at 120 ms intervals. It takes at most one available batch per seat per turn, in seat order. Late batches retain their sequence and wait for the next available frame. Each receiver checks the scheduled bytes against the direct copy. If the frame arrives first, a valid signature from the original seat allows immediate processing. The late direct copy is checked against the proof and consumed exactly once. Steam retries saturated sends independently per peer.

Each participant checks the game clock, speed, turn duration and all eight native sync counters by tick across the active roster. This replaces the game's own wait for every player. The game thread polls for frames without sleeping. A mismatched state stops the match for everybody, and in the league it counts as a game that went out of sync, not as a win. The players a sender counts are left out of the comparison: two computers may hear at different moments that somebody left. Any other failure (an invalid packet, an exhausted buffer) takes only that computer out, and the others go on. Nobody returns to native lockstep while others play: the histories would diverge.

A request to pause travels inside a command batch (the flag of the native packet header), so every computer pauses on the same turn. While the native mask is empty, `ConnectedSeats` (net/turnplay.h) says who is still playing: the quit dialog, the drop notices, the league and the return of a player ask it.

## Leaving, returning and waiting

- **Leaving from the menu** sends the game's own order, which runs on the same turn everywhere and hands the army over as always. Whoever closes the match also says goodbye with `Abort`, which takes out that seat only.
- **What the game does for a drop** (the notice, and the AI that plays meanwhile, in any match) changes the match, so it has to happen on the same turn everywhere. The first turn published after somebody is out carries their seats (`Frame::dropped`), also through a `Replay`, and every computer runs the game's own command for it, `CVXNetworkSplit`, before that turn's orders. As a command it reaches the broadcast too. Whoever gave the order to leave is not told as dropped.
- **A guest who drops** is left out by the coordinator with `Exclude`, without stopping the turns. Only losing the coordinator stops them, for the handoff below.
- **The last player** gets the orders still pending and goes on alone with the game's own turns.
- **Coming back** (Multiplayer, as before) freezes everybody on one turn, takes the AI away from that army, and the match loads again for all from the same save. There is no way in for one player alone. The match loaded again starts like any other, with messages of its own (`Room::run`), so that nothing sent before the reload counts. Whoever is still out keeps the AI and may come back later. If the return comes to nothing, the lowest seat still in gives an order (`#RA:`) that puts the AI back on the same turn everywhere.
- **While a player does not answer** the game's own "Waiting for player X (n)" is written after 3, 6 and 11 seconds (`Session::Silent`).
- **A coordinator that stops answering** while still in the room is taken for lost after 15.36 seconds. In a handoff the wait is 8 seconds. Waits only count while the computer runs.
- **Who is cut off** when nobody answers any more: this computer, if several fell silent together or Steam says that it has no connection. It goes to the menu and can come back. Between two players without such news both go on, each with the AI in the other's place, as the original game does. A computer that only stopped for a while is told when it wakes up and leaves.

- **Two guests who cannot reach each other** (eight players are 28 connections) still play while both reach the coordinator: orders come signed inside the turns, and the coordinator compares everybody's states.
- **More than 256 orders at once**, or more than fit in a packet, go in several turns instead of taking the player out.
- **Players on the same local network or on a VPN such as Radmin** reach each other without Steam's addresses. Their seats are told by name, or because only one player is left, and each player says their own before the first turn.
- **Orders given all along a wait** do not leave the player that much behind for the rest of the match: at most eight batches travel at once, and what is ordered meanwhile joins the next one.
- **A turn that arrives after its window** moves the window of the game's clock to that moment. Otherwise the clock, always behind, would hurry through every turn and stop before the next, and the units would move in small jerks.

## The league

Ranked and tournament rooms (`Room::even`) hold the coordinator's own orders back for as long as the other players' take to go and come back as a turn, up to 400 ms: the shortest recent delay between publishing a turn and hearing each player's state, averaged. Otherwise whoever publishes the turns would play with no delay against somebody who has it. Normal rooms do not wait.

A player who drops has the five minutes of the league to come back, counted from the turn that told it. In a normal room there is no limit.

## The local network

A game of the local network has no Steam room, identities or reliable messages. Each two computers open a TCP connection (port 40451, net/lanlink.cpp) as soon as the match starts, at the address the game already uses. The lower seat calls first and the higher one 1.5 seconds later, so one firewall that lets the game through is enough for each pair. Of two calls that cross, the lower seat's stays. Both say their seat and a key made of the build, the rules and the seats. The turns start as in any other match: whoever nobody reaches in 15.36 seconds is out of it, and a computer that reached nobody goes to the menu and says that the firewall has to let the game through. A connection that closes is a player who left. There is no return to a match of the local network.

## Local recovery and exclusion

All participants still simulate the game. A slow coordinator can therefore affect the whole group.

- When another published frame is already queued, only that guest can advance its next local deadline by 60 ms and skip extra zoom overlay work. It executes every native simulation step in order. While a guest that keeps answering is 16 or more turns behind, the coordinator closes a turn every 180 ms instead of 120, so a slow PC slows the match a little before it is left out.
- Just before closing a frame, the coordinator compares the next tick to each guest's oldest unconfirmed state. If 128 are pending, the new frame would create the 129th. A confirmation received before this decision can still save the seat. The limit covers 15.36 seconds of simulated turn intervals. A small persistent processing deficit can take much longer to accumulate.
- The coordinator sends a reliable `Exclude` marker to the previous participants, including the retiring peer, ahead of the next frame. It identifies the remaining seats, next tick and oldest missing tick. Receivers require the elected sender and the boundary of the ordered frame stream. Independent routes can give different local views of how far behind a player is. The coordinator's view decides.
- Drop uncommitted inputs from excluded seats and keep every published frame. Pending checks still require every remaining participant. The excluded player returns to the menu without sending a match-wide abort. The others keep their queues, history, sequence numbers and next deadline. They ignore later traffic from the retired seat and filter it from Steam membership even while its exit is pending.
- The wire roster for normal messages remains stable until a regular migration. This lets a third participant's state cross an exclusion notice without requiring a barrier. A real simulation mismatch remains outside the lag recovery guarantee.

To test, compare six identical installs with a 30 ms baseline. Temporarily slow one guest, restore its speed and check for `local recovery`. Repeat with sustained load that cannot be recovered. The guest should log `local exit`. Survivors should agree on `exclusion` and the new mask, continue receiving turns without a migration pause, and agree on every common tick after the cutoff. Compare individual clocks and orders in addition to the message trace. Repeat over real Steam links before deployment.

## Spectators

The player lobby can advertise a separate Steam lobby for the broadcast. Only members of the player lobby with native seats participate in elections, orders, state checks and handoffs. Opening, replacing or closing the broadcast leaves that roster intact. The original host feeds viewers from the game's replay. Viewing, seeking and delayed playback retain the existing spectator implementation. The broadcaster and players still share network capacity. If the broadcaster leaves, viewers may lose the stream even if play continues. A coordinator change alone does not move the broadcast.

## In-game handoff when the coordinator is lost

1. Every 250 ms each client independently checks the original lobby and match, the remaining Steam identities and the published owner. The existing Steam owner update can take time to settle. A stable smaller roster for one second starts the handoff. Filter out seats previously excluded at the turn limit before considering a normal departure. Each seat keeps its original number.
2. Each survivor stops at a tick boundary, holds newly issued commands and publishes a `Freeze` after its previous inputs and state checks on the reliable channel. All survivors must agree on the smaller roster and the coordinator. Run the original election on the surviving seats with their agreed pre-match costs, taking for owner the one at the start if still there and the lowest surviving seat otherwise, never what Steam says at that moment, which can differ between computers. If somebody else leaves meanwhile, a `Freeze` with fewer seats starts the agreement again. That player may have said the last `Resume` to some and not to others, so one computer can have finished an agreement that another did not: the second one's `Freeze` makes everybody agree again, and orders and states sent under either roster count.
3. Use the highest next tick executed by a survivor, breaking ties by lowest seat. This seat sends the missing suffix of its last 128 executed frames in `Replay`. Each peer compares overlapping frames and executes only missing ones through the usual command pump. An unpublished or unexecuted proposal cannot advance the group.
4. The sender signs each input once with an ephemeral Windows CNG ECDSA P-256 key and SHA-256. The signed data binds the lobby, match, Steam identity, seat, sequence, command count and original bytes. If a departing sender vanished midway through a broadcast, a receiver missing its direct copy can verify the replay against that sender's initial public key. Private keys stay in memory.
5. Every survivor sends `Resume` after reaching the agreed tick. Require identical histories, all surviving state checks and uninterrupted sequence numbers. The strictly smaller mask identifies the new group. A new message may overtake another peer's final confirmation and is held until agreement. Ignore delayed traffic from retired identities. Rebuild the coordinator's queue from the remaining direct batches, retaining their original sequences. Discard unapplied orders from departed seats. Reset the next deadline to 120 ms ahead.

## Scope

Steam represents password-protected rooms as public rooms with a separate access check. The existing join and invitation rules remain in force. If the local player is the only human and the game expects no remote players, nobody is there to agree with, and the game's own turns go on, including when playing against AI. A momentarily incomplete Steam roster alone cannot trigger that decision.

Viewing clients and ongoing content sync stay on their original paths. The handoff requires a running session and at least two remaining human players. It cannot restore an ended match, add players, force Steam to detect a silent network outage, or override the game's victory conditions. An invalid signature or a gap beyond the replay window can still take a computer out. In a normal room the coordinator has a scheduling advantage. A slow owner can still delay native startup. Session checks and native packet length checks do not validate every gameplay action.

Run `tools\run-tests.bat` from a clean test build. Run `build\tests\test_turnmigration.exe --matrix` for 608 additional combinations of leaving seat, slow seat, timing and in-flight delivery, `--any <seed>` for 150 random matches where players crash at any moment, also several at once, `--start <seed>` for 150 starts where players are late, silent or crash, and `--weather <seed>` for rooms with bad connections. The sampling, election, turn queue, binary protocol and multi-peer tests use simulated time and need no live Steam account. Before wider rollout, test a real Steam match on separate PCs with the same DLL, including uneven latency, stalls, simultaneous commands, pauses, surrender and disconnects.
