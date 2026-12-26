// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>

#include <atomic>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include <cstdint>

#include "net/netdrop.h"
#include "net/dropwait.h"
#include "net/leagueclient.h"
#include "net/spectator.h"
#include "net/turnplay.h"
#include "MinHook.h"
#include "hooks/hookcount.h"
#include "core/log.h"
#include "i18n/tr.h"
#include "addr/engine.h"
#include "addr/state.h"
#include "addr/net.h"
#include "addr/ui.h"
#include "addr/world.h"
#include "addr/media.h"
#include "core/leagueranked.h"
#include "core/leagueteam.h"
#include "core/uiport.h"
#include "game/gamelayout.h"
#include "game/gamestats.h"
#include "game/scriptevents.h"
#include "net/steamnet.h"

namespace {
const unsigned kGameConsole = 0x44cc;
// In NetDropRecord: they left by themselves, and the AI keeps their army.
const uint32_t kQuitRecord = UINT32_MAX;

typedef void(__fastcall *Split_t)(void *cmd);
typedef void(__cdecl *CreateAI_t)(int player, char *profile, short difficulty);
typedef int(__cdecl *IsDemo_t)();
typedef void(__cdecl *VoidFn_t)();
typedef void(__fastcall *QueueCommand_t)(void *game, void *edx, int *cmd);
VoidFn_t g_origEndDlg = nullptr;
QueueCommand_t g_origQueue = nullptr;
bool g_windowClosing = false;

void __cdecl HookEndDlg()
{
	const uintptr_t from = reinterpret_cast<uintptr_t>(_ReturnAddress());
	g_windowClosing = from >= addr::kWindowHandler && from < addr::kWindowHandler + 0x400;
	g_origEndDlg();
	g_windowClosing = false;
}

void __fastcall HookQueueCommand(void *game, void *edx, int *cmd)
{
	if (g_windowClosing && cmd && static_cast<uintptr_t>(cmd[0]) == addr::kWantsToQuitVtable) {
		LogI("match", "online game: the window is closing; no leave notice is sent (the others will see it as a drop)");
		return;
	}
	if (cmd) rejoin_impl::TurnOrderQueued(cmd);
	g_origQueue(game, edx, cmd);
}

Split_t g_origSplit = nullptr;
Split_t g_origWantsToQuit = nullptr;
Split_t g_origSurrender = nullptr;
typedef char *(__cdecl *LocFormat_t)(void *db, char *out, const char *key, ...);
typedef void(__fastcall *LocFormatV_t)(void *db, void *edx, const char *context, char *out, const char *key, va_list args);
typedef void(__cdecl *ConsolePrintf_t)(void *console, const char *fmt, ...);
LocFormat_t g_origLocFormat = nullptr;
int g_inQuit = 0;
CreateAI_t g_origCreateAI = nullptr;
int g_inSplit = 0;

std::mutex g_lock;
std::set<int> g_dropped;
// The players the AI plays for since they dropped: they may come back, and then it goes.
std::set<int> g_dropAi;
// The game's clock when each of those dropped (the drop notice runs on the same tick everywhere): their 5 minutes to come back are counted
// from it, the same on every computer.
std::map<int, uint32_t> g_dropClock;
// The players whose AI went for them to come back, who are not in yet, and the clock of their drop.
std::map<int, uint32_t> g_returning;

std::atomic<bool> g_dropRules{false};
bool g_hooksReady = false;

// The league's drop rules (a ranked or a cup game) hold for the game played or watched: its players read them once when its network starts
// (NetDropNetworkStarted), a spectator of the broadcast from the spectator room, which copies the game room's "drop". Whatever changes the
// game under them must be the same in all those copies.
bool TeamRules(bool demo)
{
	// Only while an online game's network runs: the value of the last one stays behind after it.
	if (!demo) return g_dropRules && *reinterpret_cast<void **>(addr::kTransport) != nullptr;
	return SpectatorViewing() && SteamCurrentRoom().info.dropAi;
}

std::string ReadString(const char *s)
{
	const unsigned size = *reinterpret_cast<const unsigned *>(s + 0x14);
	const unsigned cap = *reinterpret_cast<const unsigned *>(s + 0x18);
	const char *text = cap < 0x10 ? s + 4 : *reinterpret_cast<const char *const *>(s + 4);
	return text && size < 256 ? std::string(text, size) : std::string();
}

std::string WithoutAiSuffix(const std::string &name)
{
	const size_t open = name.find_last_of('(');
	return open == std::string::npos || name.back() != ')' || name.size() - open > 6 ? name : name.substr(0, open);
}

std::string StripAiSuffix(char *s)
{
	const std::string name = ReadString(s);
	std::string clean = WithoutAiSuffix(name);
	if (clean.size() == name.size()) return name;
	const unsigned cap = *reinterpret_cast<const unsigned *>(s + 0x18);
	char *text = cap < 0x10 ? s + 4 : *reinterpret_cast<char *const *>(s + 4);
	text[clean.size()] = 0;
	*reinterpret_cast<unsigned *>(s + 0x14) = static_cast<unsigned>(clean.size());
	while (!clean.empty() && clean.back() == ' ') clean.pop_back();
	return clean;
}

// The players still in the lockstep (the gate's mask) and the tick: each computer decides a drop alone, so a notice on one computer only, or
// at another tick, is what to look for next to a desync.
int LockstepMask(int &tick)
{
	const char *t = *reinterpret_cast<const char *const *>(addr::kTransport);
	tick = t ? *reinterpret_cast<const int *>(t + 0x54) : -1;
	return t && *reinterpret_cast<const char *const *>(t + 0x50) ? static_cast<int>(rejoin_impl::ConnectedSeats(t)) : -1;
}

uint8_t *GateMask()
{
	char *t = *reinterpret_cast<char **>(addr::kTransport);
	char *gate = t ? *reinterpret_cast<char **>(t + 0x50) : nullptr;
	return gate ? reinterpret_cast<uint8_t *>(gate + 0x108) : nullptr;
}

// The game's mask while the coordinated turns keep it empty; null when it is the game's own business.
uint8_t *LentMask()
{
	return rejoin_impl::TurnsTaken() && !reinterpret_cast<IsDemo_t>(addr::kIsDemoPlayback)() ? GateMask() : nullptr;
}

void __fastcall HookSplit(void *cmd)
{
	int tick = -1;
	const int before = LockstepMask(tick);
	// The game takes for gone whoever is missing from its mask, which the coordinated turns keep empty: it is lent one where only those of
	// the command are missing.
	uint8_t *mask = LentMask();
	const uint8_t own = mask ? *mask : 0;
	if (mask) *mask = static_cast<uint8_t>(~*reinterpret_cast<const unsigned *>(static_cast<const char *>(cmd) + 0xc));
	g_inSplit++;
	g_origSplit(cmd);
	g_inSplit--;
	if (mask && GateMask() == mask) *mask = own;
	int tickAfter = -1;
	const int after = LockstepMask(tickAfter);
	LogI("match", "online game: drop notice at tick %d (players %02x; the lockstep had %02x, now %02x)", tick,
		*reinterpret_cast<unsigned *>(static_cast<char *>(cmd) + 0xc), static_cast<unsigned>(before) & 0xff, static_cast<unsigned>(after) & 0xff);
}

void TellFarewell(int player);

void __fastcall HookWantsToQuit(void *cmd)
{
	const int player = *reinterpret_cast<const int *>(static_cast<const char *>(cmd) + 0x10);
	// Lent a full mask (see HookSplit), the player who leaves is the only one missing, on every computer alike.
	uint8_t *mask = LentMask();
	const uint8_t before = mask ? *mask : 0;
	TellFarewell(player);
	if (mask) *mask = 0xff;
	g_inQuit++;
	g_origWantsToQuit(cmd);
	g_inQuit--;
	if (!mask) return;
	if (GateMask() == mask) *mask = before;
	rejoin_impl::TurnPlayerQuit(player);
}

std::string PlayerName(int player)
{
	char *game = *reinterpret_cast<char **>(addr::kGame);
	if (!game || player < 0 || player >= 16) return std::string();
	return ReadString(game + 0x12cc + player * 800 + 0x90);
}

void ConsoleMessage(const std::string &text)
{
	char *game = *reinterpret_cast<char **>(addr::kGame);
	void *console = game ? *reinterpret_cast<void **>(game + kGameConsole) : nullptr;
	if (console) reinterpret_cast<ConsolePrintf_t>(addr::kConsolePrintf)(console, "%s", text.c_str());
}

// Who had lost already when they left: told once.
std::set<int> g_farewells;
bool g_surrendering = false;

void TellFarewell(int player)
{
	const char *game = *reinterpret_cast<char **>(addr::kGame);
	if (!game || player < 0 || player >= 8 || reinterpret_cast<IsDemo_t>(addr::kIsDemoPlayback)()) return;
	const char *p = layout::PlayerAt(game, player);
	if (p == Field<const char *>(game, 0x12c8) || Field<int>(p, layout::kPlayerState) == layout::kStatePlaying) return;
	const std::string name = NetDropPlayerName(player);
	if (name.empty() || !g_farewells.insert(player).second) return;
	LogI("match", "online game: player %d left, out of the match already", player);
	ConsoleMessage(name + Tr(" has left the game."));
}

void OnDefeat(int player)
{
	// A surrender has its own line.
	if (g_surrendering || !*reinterpret_cast<void **>(addr::kTransport) || reinterpret_cast<IsDemo_t>(addr::kIsDemoPlayback)()) return;
	const std::string name = NetDropPlayerName(player);
	if (!name.empty()) ConsoleMessage(TrFmt("%s has been defeated.", {name}));
}

// The other player of that one's alliance, from the game's state; -1 when there is none.
int AllyOf(int index)
{
	std::vector<StatsLivePlayer> players;
	uint32_t clock = 0;
	if (!GameStatsLive(players, clock)) return -1;
	int team = -1;
	for (const StatsLivePlayer &p : players) {
		if (p.info.index == index) team = p.info.team;
	}
	for (const StatsLivePlayer &p : players) {
		if (p.playable && p.info.index != index && p.info.team == team) return p.info.index;
	}
	return -1;
}

// A ranked 2v2's player surrenders while the AI plays for their partner, who dropped or left: the team gives up, so the partner's army
// is defeated with them, as the surrender itself does (the game's slot 0x48, OnPlayerGameOver). Every computer, and a spectator of the
// broadcast, runs the surrender on the same tick and decides this by the game's state, so all of them do it.
void SurrenderTeam(int index, bool demo)
{
	char *game = *reinterpret_cast<char **>(addr::kGame);
	if (!game || index < 0 || index >= 16 || !TeamRules(demo)) return;
	const int partner = AllyOf(index);
	if (partner < 0 || partner >= 16) return;
	char *slot = game + partner * 800 + 0x12cc;
	if (!*reinterpret_cast<void **>(slot + 0x88) || *reinterpret_cast<int *>(slot + 0x290) != 1) return;
	int who = partner;
	void **vt = *reinterpret_cast<void ***>(game);
	reinterpret_cast<void(__fastcall *)(void *, void *, int *, int)>(vt[0x48 / 4])(game, nullptr, &who, 1);
	LeagueMatchSurrendered(partner);
	LogI("match", "ranked 2v2: player %d surrenders with the partner the AI plays for (%d)", index, partner);
}

// Whether `player` left the game for good, by the game's state and the drop notices alone (the same on every computer at the same tick):
// still in it for the game, who quit under the drop rules, or who dropped 5 minutes of the game's clock ago or more and did not come back.
bool GoneForGood(const char *game, int player)
{
	if (!game || player < 0 || player >= 8) return false;
	if (Field<int>(layout::PlayerAt(game, player), layout::kPlayerState) != layout::kStatePlaying) return false;
	std::lock_guard<std::mutex> lock(g_lock);
	if (!g_dropped.count(player)) return false;
	if (!g_dropAi.count(player)) return true;
	const auto at = g_dropClock.find(player);
	return at != g_dropClock.end() && LeagueTeamDropOver(at->second, Field<uint32_t>(game, layout::kGameClock));
}

void __fastcall HookSurrender(void *cmd)
{
	char *player = *reinterpret_cast<char **>(static_cast<char *>(cmd) + 4);
	const int index = player ? *reinterpret_cast<int *>(player + 8) : -1;
	const bool demo = reinterpret_cast<IsDemo_t>(addr::kIsDemoPlayback)() != 0;
	if (!demo) {
		const std::string name = PlayerName(index);
		LogI("match", "online game: player %d (%s) surrenders", index, name.c_str());
		LeagueMatchSurrendered(index);
		ConsoleMessage((name.empty() ? std::string("A player") : name) + Tr(" has surrendered."));
	}
	g_surrendering = true;
	g_origSurrender(cmd);
	g_surrendering = false;
	SurrenderTeam(index, demo);
}

// The match waits for the player whom the game calls like this.
bool Awaited(const char *name)
{
	const unsigned seats = rejoin_impl::TurnWaitState().seats;
	for (int i = 0; name && i < 8; i++) {
		if ((seats & (1u << i)) && PlayerName(i) == name) return true;
	}
	return false;
}

char *__cdecl HookLocFormat(void *db, char *out, const char *key, ...)
{
	va_list args;
	va_start(args, key);
	if ((g_inSplit > 0 || g_inQuit > 0) && key && out && strncmp(key, "Player %s1 dropped", 18) == 0 &&
		!reinterpret_cast<IsDemo_t>(addr::kIsDemoPlayback)()) {
		const char *raw = va_arg(args, const char *);
		std::string name = raw ? raw : "";
		if (name.empty()) name = "A player";
		// Under the drop rules the AI plays for whoever drops while they come back; nobody takes the place of who leaves a 1v1, the AI keeps
		// the army of who leaves a ranked 2v2.
		const bool rules = TeamRules(false);
		std::string text;
		if (g_inQuit > 0) text = name + Tr(rules && !LeagueMatchRankedTeam() ? " has left the game." : " has left the game; their army is controlled by the AI.");
		else if (Awaited(raw)) text = TrFmt("%s has dropped: the game waits for them up to %s.", {name, LeagueClockText(turns::DropWait::kMs)});
		else if (rules) text = TrFmt("%s has dropped: the AI controls them. They have %s to come back.", {name, LeagueClockText(kLeagueTeamDropWaitMs)});
		else text = TrFmt(SteamCurrentRoom().id ? "%s has dropped: the AI controls their army. They can rejoin the game from Multiplayer." :
			"%s has dropped: the AI controls their army.", {name});
		strncpy_s(out, 1024, text.c_str(), _TRUNCATE);
		va_end(args);
		return out;
	}
	reinterpret_cast<LocFormatV_t>(addr::kLocFormatV)(db, nullptr, "", out, key, args);
	va_end(args);
	return out;
}

void __cdecl HookCreateAI(int player, char *profile, short difficulty)
{
	void *game = *reinterpret_cast<void **>(addr::kGame);
	if (game && player >= 0 && player < 16) {
		char *slot = static_cast<char *>(game) + player * 800 + 0x12cc;
		LogI("game", "ai: CreatePlayerAI(player %d, human=%d, previous AI %p) from %p%s", player, *reinterpret_cast<int *>(slot + 0x290),
			*reinterpret_cast<void **>(slot + 0x88), _ReturnAddress(), g_inSplit > 0 ? " [dropped]" : "");
	}
	// A live broadcast is the replay of a game played with this rule, so its drops must not bring the AI either, or
	// the spectator's copy drifts from the game. Saved replays keep the game's behaviour: they may come from without the mod.
	const bool demo = reinterpret_cast<IsDemo_t>(addr::kIsDemoPlayback)() != 0;
	// The AI plays for whoever drops, in any game. Under the drop rules, for whoever quits only with a partner to play beside (a 2v2): a
	// 1v1's quitter has lost. The partner is read from the game's state, the same on every computer and in the broadcast.
	const bool rules = (g_inSplit > 0 || g_inQuit > 0) && TeamRules(demo);
	const bool team = g_inSplit > 0 || (rules && AllyOf(player) >= 0);
	if (g_inQuit > 0 && rules && demo && SpectatorViewing() && game && player >= 0 && player < 16 && !team) {
		LogI("match", "broadcast: player %d left the game; the AI does not replace them", player);
		return;
	}
	// The AI plays for whoever drops, as in the game itself, and their return takes it away (NetDropAiRelease); a 2v2's player who quits
	// keeps it, as in a normal game. The broadcast does the same.
	if (team && game && player >= 0 && player < 16) {
		char *slot = static_cast<char *>(game) + player * 800 + 0x12cc;
		// A normal game keeps the name as it was, without the game's "(AI)".
		const std::string name = rules ? ReadString(slot + 0x90) : StripAiSuffix(slot + 0x90);
		bool first;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			first = g_dropped.insert(player).second;
			if (g_inSplit > 0) {
				if (g_dropAi.insert(player).second) g_dropClock[player] = Field<uint32_t>(game, layout::kGameClock);
			}
			else {
				g_dropAi.erase(player);
				g_dropClock.erase(player);
			}
		}
		if (g_inQuit > 0 && !demo) LeagueMatchPlayerQuit(player);
		if (first) {
			LogI("match", "%s game: player %d (%s) %s; the AI plays for them%s", rules ? "league" : "online", player, name.c_str(),
				g_inSplit > 0 ? "dropped" : "left", g_inSplit > 0 ? " until they come back" : "");
			if (!rules && !demo && !(rejoin_impl::TurnWaitState().seats & (1u << player))) UiToast(TrFmt("%s has dropped: the AI controls their army.", {name.empty() ? std::string("A player") : name}));
		}
		g_origCreateAI(player, profile, difficulty);
		return;
	}
	// Nobody takes the place of the one who leaves a league 1v1: the game is the other's.
	if (g_inQuit > 0 && rules && game && player >= 0 && player < 16 && !demo) {
		char *slot = static_cast<char *>(game) + player * 800 + 0x12cc;
		const std::string name = StripAiSuffix(slot + 0x90);
		bool first;
		{
			std::lock_guard<std::mutex> lock(g_lock);
			first = g_dropped.insert(player).second;
		}
		LeagueMatchPlayerQuit(player);
		if (first) LogI("match", "league game: player %d (%s) left; the AI does not replace them", player, name.c_str());
		return;
	}
	g_origCreateAI(player, profile, difficulty);
}

}

void NetDropNetworkStarted()
{
	const OnlineRoom room = SteamCurrentRoom();
	const bool rules = room.id && room.info.dropAi;
	g_dropRules = rules;
	if (room.id) LogI("match", "online game: drop rules of the league %s (the room's data, read once)", rules ? "on" : "off");
}

bool NetDropHooksReady()
{
	return g_hooksReady;
}

std::string NetDropPlayerName(int player)
{
	std::string name = WithoutAiSuffix(PlayerName(player));
	while (!name.empty() && name.back() == ' ') name.pop_back();
	return name;
}

void NetDropPlaying(unsigned &playing, unsigned &people)
{
	playing = people = 0;
	const char *game = *reinterpret_cast<char **>(addr::kGame);
	for (int i = 0; game && i < 8; i++) {
		const char *p = layout::PlayerAt(game, i);
		if (Field<int>(p, layout::kPlayerState) != layout::kStatePlaying) continue;
		playing |= 1u << i;
		if (!Field<void *>(p, layout::kPlayerAi)) people |= 1u << i;
	}
}

unsigned NetDropQueue(unsigned seats)
{
	char *game = *reinterpret_cast<char **>(addr::kGame);
	char *transport = *reinterpret_cast<char **>(addr::kTransport);
	void *pump = transport ? *reinterpret_cast<void **>(transport + 0x28) : nullptr;
	if (!g_hooksReady || !game || !pump) return 0;
	// As CNetTransport::SplitNetwork does: only who was still playing, and by themselves.
	unsigned playing = 0, people = 0;
	NetDropPlaying(playing, people);
	const unsigned told = seats & people;
	for (int i = 0; i < 8; i++) {
		if (seats & (1u << i)) TellFarewell(i);
	}
	if (!told) return 0;
	int *cmd = static_cast<int *>(reinterpret_cast<void *(__cdecl *)(unsigned)>(addr::kOperatorNew)(0x10));
	if (!cmd) return 0;
	cmd[0] = static_cast<int>(addr::kNetworkSplitVtable);
	cmd[1] = 0;
	cmd[2] = -1;
	cmd[3] = 0;
	reinterpret_cast<void(__fastcall *)(void *, void *, void *)>((*reinterpret_cast<void ***>(cmd))[3])(cmd, nullptr, layout::PlayerAt(game, 0));
	cmd[3] = static_cast<int>(told);
	reinterpret_cast<void(__fastcall *)(void *, void *, int *)>(addr::kInsertCommandFront)(pump, nullptr, cmd);
	return told;
}

void NetDropReset()
{
	std::lock_guard<std::mutex> lock(g_lock);
	g_dropped.clear();
	g_dropAi.clear();
	g_dropClock.clear();
	g_returning.clear();
	g_farewells.clear();
}

void NetDropAwaited(int player, unsigned seconds)
{
	void *db = *reinterpret_cast<void **>(addr::kUiLocalization);
	const std::string name = PlayerName(player);
	if (!db || name.empty()) return;
	char text[2048] = {};
	reinterpret_cast<LocFormat_t>(addr::kLocFormat)(db, text, "Waiting for player %s1 (%d2)", name.c_str(), seconds);
	ConsoleMessage(text);
}

void NetDropRecord(uint32_t drops[8])
{
	std::lock_guard<std::mutex> lock(g_lock);
	for (int i = 0; i < 8; i++) {
		const auto at = g_dropClock.find(i);
		drops[i] = g_dropAi.count(i) && at != g_dropClock.end() ? at->second + 1 : g_dropped.count(i) && !g_dropAi.count(i) ? kQuitRecord : 0;
	}
}

void NetDropRestore(const uint32_t drops[8])
{
	NetDropReset();
	std::lock_guard<std::mutex> lock(g_lock);
	for (int i = 0; i < 8; i++) {
		if (!drops[i]) continue;
		g_dropped.insert(i);
		if (drops[i] == kQuitRecord) continue;
		g_dropAi.insert(i);
		g_dropClock[i] = drops[i] - 1;
	}
}

bool NetDropAiReturnable(int player)
{
	std::lock_guard<std::mutex> lock(g_lock);
	return g_dropAi.count(player) != 0;
}

void NetDropAiRelease(int player)
{
	char *game = *reinterpret_cast<char **>(addr::kGame);
	if (!game || player < 0 || player >= 16) return;
	char *slot = game + player * 800 + 0x12cc;
	void **ai = reinterpret_cast<void **>(slot + 0x88);
	{
		// The next drop is a new one, and is told.
		std::lock_guard<std::mutex> lock(g_lock);
		const auto at = g_dropClock.find(player);
		if (*ai) g_returning[player] = at != g_dropClock.end() ? at->second : Field<uint32_t>(game, layout::kGameClock);
		g_dropAi.erase(player);
		g_dropped.erase(player);
		g_dropClock.erase(player);
	}
	if (!*ai) return;
	// What the game's script native AIStop does, and CreatePlayerAI before it makes a new one: the AI's deleting
	// destructor (vtable slot 0, with 1), then no AI.
	void **vt = *reinterpret_cast<void ***>(*ai);
	reinterpret_cast<void(__fastcall *)(void *, void *, int)>(vt[0])(*ai, nullptr, 1);
	*ai = nullptr;
	const std::string name = StripAiSuffix(slot + 0x90);
	LogI("match", "online game: player %d (%s) is coming back; the AI stops playing for them", player, name.c_str());
}

int NetDropUnattended(unsigned connected)
{
	const char *game = *reinterpret_cast<char **>(addr::kGame);
	if (!game) return -1;
	std::lock_guard<std::mutex> lock(g_lock);
	for (const auto &r : g_returning) {
		if (r.first >= 8 || (connected & (1u << r.first))) continue;
		const char *p = layout::PlayerAt(game, r.first);
		if (Field<int>(p, layout::kPlayerState) == layout::kStatePlaying && !Field<void *>(p, layout::kPlayerAi)) return r.first;
	}
	return -1;
}

void NetDropAiAgain(int player)
{
	const char *game = *reinterpret_cast<char **>(addr::kGame);
	if (!game || player < 0 || player >= 8) return;
	// By what every copy of the game holds: the stop order that took the AI away ran on all of them.
	const char *p = layout::PlayerAt(game, player);
	uint32_t dropped = 0;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		const auto at = g_returning.find(player);
		if (at == g_returning.end() || Field<int>(p, layout::kPlayerState) != layout::kStatePlaying || Field<void *>(p, layout::kPlayerAi)) return;
		dropped = at->second;
		g_returning.erase(at);
	}
	LogI("match", "online game: player %d did not come back in; the AI plays for them again", player);
	g_inSplit++;
	HookCreateAI(player, nullptr, 0);
	g_inSplit--;
	// Their time to come back is the one they had.
	std::lock_guard<std::mutex> lock(g_lock);
	if (g_dropAi.count(player)) g_dropClock[player] = dropped;
}

bool NetDropGoneDue(int player)
{
	const char *game = *reinterpret_cast<char **>(addr::kGame);
	return TeamRules(false) && GoneForGood(game, player);
}

bool NetDropGoneCommand(void *cmd, const char *text, unsigned size)
{
	const int target = LeagueGoneParse(text, size);
	if (target < 0) return false;
	char *game = *reinterpret_cast<char **>(addr::kGame);
	const char *sender = cmd ? *reinterpret_cast<char *const *>(static_cast<char *>(cmd) + 4) : nullptr;
	const int from = sender ? Field<int>(sender, layout::kPlayerId) : -1;
	const bool demo = reinterpret_cast<IsDemo_t>(addr::kIsDemoPlayback)() != 0;
	// Everything below is the game's state at this tick, the same on every computer that runs the command: they all defeat the player, or
	// none does. A sender still playing, whose enemy the player is.
	if (!game || !TeamRules(demo) || from < 0 || from >= 8 || from == target) return true;
	const char *by = layout::PlayerAt(game, from);
	if (Field<int>(by, layout::kPlayerState) != layout::kStatePlaying || !(Field<uint32_t>(by, layout::kPlayerEnemies) & (1u << target))) {
		LogW("match", "league game: player %d asked to end the game of player %d, who is not their enemy; ignored", from, target);
		return true;
	}
	// Only what every copy of the game holds, a reloaded one too (a player who came back, a spectator who joined later): this computer's
	// record of the drops is not. The sender asked once its own record said they left for good (NetDropGoneDue). Already out (the
	// other player of the side asked it too): nothing to do.
	const char *gone = layout::PlayerAt(game, target);
	if (Field<int>(gone, layout::kPlayerState) != layout::kStatePlaying) return true;
	if (!Field<void *>(gone, layout::kPlayerAi)) {
		LogW("match", "league game: player %d asked to end the game of player %d, whom the AI does not play for; ignored", from, target);
		return true;
	}
	// The game's own defeat of a player (CVXBasicGame::OnPlayerGameOver, the slot 0x48 a surrender runs): once the other side has nobody
	// left, it declares the victory of the side that stayed and opens its end of the game.
	int who = target;
	void **vt = *reinterpret_cast<void ***>(game);
	reinterpret_cast<void(__fastcall *)(void *, void *, int *, int)>(vt[0x48 / 4])(game, nullptr, &who, 1);
	LogI("match", "league game: player %d left the game for good; player %d's side ends it", target, from);
	return true;
}

void InstallNetDrop(bool knownExe)
{
	if (!knownExe) return;
	SetDefeatListener(&OnDefeat);
	void *split = reinterpret_cast<void *>(addr::kNetworkSplitExecute);
	void *create = reinterpret_cast<void *>(addr::kCreatePlayerAI);
	void *endDlg = reinterpret_cast<void *>(addr::kShowEndMultiplayerDlg);
	void *queue = reinterpret_cast<void *>(addr::kQueueCommand);
	if (HookCreate(endDlg, reinterpret_cast<void *>(&HookEndDlg), reinterpret_cast<void **>(&g_origEndDlg)) != MH_OK ||
		HookCreate(queue, reinterpret_cast<void *>(&HookQueueCommand), reinterpret_cast<void **>(&g_origQueue)) != MH_OK ||
		HookEnable(endDlg) != MH_OK || HookEnable(queue) != MH_OK) {
		LogE("match", "online game: could not hook the window close");
	}
	bool messages = HookCreate(reinterpret_cast<void *>(addr::kWantsToQuitExecute), reinterpret_cast<void *>(&HookWantsToQuit),
						reinterpret_cast<void **>(&g_origWantsToQuit)) == MH_OK &&
		HookCreate(reinterpret_cast<void *>(addr::kSurrenderExecute), reinterpret_cast<void *>(&HookSurrender),
			reinterpret_cast<void **>(&g_origSurrender)) == MH_OK &&
		HookCreate(reinterpret_cast<void *>(addr::kLocFormat), reinterpret_cast<void *>(&HookLocFormat),
			reinterpret_cast<void **>(&g_origLocFormat)) == MH_OK;
	messages = messages && HookEnable(reinterpret_cast<void *>(addr::kWantsToQuitExecute)) == MH_OK &&
		HookEnable(reinterpret_cast<void *>(addr::kSurrenderExecute)) == MH_OK && HookEnable(reinterpret_cast<void *>(addr::kLocFormat)) == MH_OK;
	LogI("match", "online game: drop, leave and surrender notices %s", messages ? "custom" : "from the game (could not be hooked)");
	if (HookCreate(split, reinterpret_cast<void *>(&HookSplit), reinterpret_cast<void **>(&g_origSplit)) == MH_OK &&
		HookCreate(create, reinterpret_cast<void *>(&HookCreateAI), reinterpret_cast<void **>(&g_origCreateAI)) == MH_OK &&
		HookEnable(split) == MH_OK && HookEnable(create) == MH_OK) {
		g_hooksReady = true;
		LogI("match", "online game: the AI plays for whoever drops, until they come back");
	}
	else {
		LogE("match", "online game: could not hook the drop notice");
	}
}
