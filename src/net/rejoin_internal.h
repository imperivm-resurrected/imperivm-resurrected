// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#define NOMINMAX
#include <windows.h>
#include <deque>
#include <mutex>
#include <string>
#include <vector>
#include <atomic>
#include <utility>
#include <cstdint>
#include "MinHook.h"
#include "net/dropwait.h"
#include "net/rejoin.h"
#include "net/sharemsg.h"
#include "net/turnelection.h"
#include "net/turnplay.h"
#include "net/turnqueue.h"

struct SyncDossier;
struct SyncSnapshot;
namespace turns {
class Session;
struct Room;
}

namespace rejoin_impl {

const char kLogDir[] = "logs/imperivm/rejoin";

const char kAiHistFile[] = "logs/imperivm/rejoin/ai-history.txt";

const unsigned kSlotIsPaused = 22;

// The match's own exit to the menu: what RequestQuitToMenu calls when nobody else is connected, and CVXPlayerWantsToQuit::Execute for
// the local player.
const unsigned kSlotExitToMenu = 26;

// kRjDesync: a computer whose game desynced sends the others its sync snapshots. kRjTrace: and what it did on that turn (SyncDossier).
enum : uint8_t { kRjReq = 20, kRjAccept, kRjDeny, kRjCancel, kRjWait, kRjDesync, kRjReport, kRjTrace };
static_assert(kRejoinMessages.Has(kRjReq) && kRejoinMessages.Has(kRjTrace), "rejoin messages out of their range");

enum : uint8_t { kRjReload = kReloadMessages.first, kRjReloadFile, kRjReloadEnd, kRjReloadAck, kRjReloadGo };
static_assert(kReloadMessages.Has(kRjReloadGo), "reload messages out of their range");

const char kMagicPrefix[] = "#RJ:";
// The return of that player came to nothing: the AI plays for them again.
const char kAgainPrefix[] = "#RA:";

const char kOwnerRedirect[] = "#host:";

const char kDenyOut[] = "#out:";

const char kDenyBusy[] = "#busy:";

const char kSaveName[] = "Autosave rejoin";

typedef void *(__fastcall *AdvanceTick_t)(void *t);

typedef void(__stdcall *Desync_t)(unsigned tick, unsigned hash, unsigned compared);

typedef void(__fastcall *ThisOnly_t)(void *self);

typedef void *(__cdecl *Create_t)();

typedef void(__fastcall *Exec_t)(void *cmd);

typedef void(__fastcall *ThisPtr_t)(void *self, void *edx, void *arg);

typedef void(__fastcall *ThisInt_t)(void *self, void *edx, int arg);

typedef void *(__fastcall *Assign_t)(void *self, void *edx, const char *text, unsigned len);

typedef void *(__cdecl *OperatorNew_t)(unsigned size);

typedef int(__cdecl *IsDemo_t)();

typedef int(__fastcall *IntThis_t)(void *self);

typedef void *(__fastcall *LoadObject_t)(void *stream, void *edx, void *into, int a, int b);

typedef int(__fastcall *StreamOpen_t)(void *stream, void *edx, const char *path);

typedef void *(__fastcall *IsKindOf_t)(void *obj, void *edx, const char *name);

#pragma pack(push, 1)
struct WireState {
	uint32_t magic;
	int32_t tick;
	uint32_t hash58;
	uint32_t mask;
	// The player who comes back; -1 in a repair.
	int32_t slot;
	uint32_t settingsSize;
	uint32_t saveSize;
	uint32_t multi[13];
	// The host's rules of the game (ModRulesActive): everyone loads it again with these, never with what their own computer kept.
	uint32_t rules;
	// Whom the AI plays for until they come back, and since when (NetDropRecord).
	uint32_t drops[8];
	// Whom the match waited for already, and the turns of it still to come (turns::DropWait::Record).
	uint32_t waited;
	uint32_t several;
	uint16_t waitLeft[8];
	// Everybody loads the copy that most of them have because their games were no longer the same (turns::Session::Copy::round), or 0: a player
	// comes back.
	uint32_t round;
	// How many times that was done in this match, this one included, and the game's clock of the last one.
	uint32_t repairs;
	uint32_t repairedAt;
	// Who left while it was stopped, whose army nobody plays yet.
	uint32_t absent;
};
// kRjReloadGo of a repair: who is still in once everybody has the game.
struct WireGo {
	uint32_t round;
	uint32_t mask;
	uint32_t absent;
};
#pragma pack(pop)

const uint32_t kWireMagic = 0x384e4a52;

struct Msg {
	uint64_t peer;
	uint8_t type;
	std::string data;
};

enum Role { kNoRole, kHost, kBack, kOther };

enum HostPhase { kHWaitJoin = 1, kHWaitFreeze, kHWaitSave };

enum BackPhase { kBWaitAccept = 1, kBWaitData, kBFailed };

extern std::mutex g_mx;
extern std::deque<Msg> g_queue;
void *Game();
char *Transport();
void **Vt(void *obj);
char *Record(char *t, int peer, int tick);
std::string DiskPath(const std::string &vfs);
bool ReadFileAll(const std::string &path, std::string &out);
bool WriteFileAll(const std::string &path, const std::string &data);
void SetStatus(const std::string &text, bool failed = false);
void RaiseQuitTimeouts();
void Unfreeze();
void ResetRole();
std::vector<uint64_t> OtherMembers();
uint64_t RoomOwner();
// `peer` is who can bring a player back into this game: the one who stopped it, or who holds the room. Anybody can ask to return and cancel it,
// and that says nothing of the return under way.
bool FromRoomHost(uint64_t peer);
bool InOnlineGame();
int SlotOfNumber(int k);
void EnsureLogDir();
typedef void *(__fastcall *StartThread_t)(void *owner, void *edx, uint32_t id, uint32_t due);

void *__fastcall HookStartThread(void *owner, void *edx, uint32_t id, uint32_t due);
typedef void *(__fastcall *RescheduleThread_t)(void *owner, void *edx, uint32_t *thread, uint32_t due);

typedef void *(__fastcall *StopThread_t)(void *owner, void *edx, uint32_t id);

void *__fastcall HookRescheduleThread(void *owner, void *edx, uint32_t *thread, uint32_t due);
void *__fastcall HookStopThread(void *owner, void *edx, uint32_t id);
typedef void(__fastcall *DeleteThreadHook_t)(void *owner, void *edx, uint32_t id);
void __fastcall HookDeleteThread(void *owner, void *edx, uint32_t id);
typedef int(__fastcall *SetThreadTime_t)(void *owner, void *edx, uint32_t id, uint32_t due);
int __fastcall HookSetThreadTime(void *owner, void *edx, uint32_t id, uint32_t due);
typedef int(__fastcall *RandomRange_t)(void *rng, void *edx, int lo, int hi);

int __fastcall HookRandomRange(void *rng, void *edx, int lo, int hi);
typedef void(__fastcall *AiUpdate_t)(void *exec);

void WriteAiHistory();
void __fastcall HookAiUpdate(void *execv);
// `round`: of a repair, or 0.
std::string BuildState(const std::string &saveData, unsigned round);
bool LoadSettings(const std::string &vfsPath, int slot, const WireState &wire);
enum ReloadPhase { kRNone, kRWaitData, kRWaitSlot, kRWaitGo, kRWaitAcks, kRQuit, kRStart, kRLoading };
struct ReloadState {
	int phase = kRNone;
	uint64_t from = 0;
	std::string returning;
	uint64_t returningId = 0;
	std::vector<uint64_t> peers;
	std::vector<uint64_t> waiting;
	DWORD goneSince = 0;
	std::string wireRaw;
	WireState wire = {};
	std::string save;
	std::string cams;
	bool mine = false;
	// Of a repair, or 0.
	unsigned round = 0;
	bool quitAsked = false;
	unsigned rules = 0;
	DWORD deadline = 0;
};
extern ReloadState g_reload;
// The rules of the game being played here (ModRulesActive, or the room's when none are active): the host's go to everyone in WireState.
unsigned CurrentRules();
void ReloadBroadcast(const std::string &save, const std::string &cams, const std::string &returning, uint64_t returningId);
void ReloadBroadcastRepair(const std::string &save, const std::string &cams, unsigned round);
// Everybody is leaving the match to load it again: there is no way back.
bool ReloadCommitted();
void ReloadOnMessage(const Msg &m);
bool ReloadOnCancel(const Msg &m);
void ReloadTick();
void ReloadCancel(const std::string &why, bool tellHost);
void ReloadDrop();
// What tells the match being loaded again from the one before, the same on every computer; 0 when none is.
uint64_t ReloadRun();
void ReloadNetworkStarted(void *transport);
void HostCancel(const std::string &why);
void UnattendedTick();
void HostOnRequest(uint64_t peer, int number);
void HostTick();
void BackFail(const std::string &why);
// The one who lets this player in is busy with something else of the match (kDenyBusy): asked again until it is over.
void BackWait();
bool SaysBusy(const std::string &why);
struct RejoinSession {
	int role = kNoRole;
	int phase = 0;
	uint64_t peer = 0;
	// While another player's return holds this game (kOther): who held the room when it stopped, the one bringing them in.
	uint64_t host = 0;
	std::string peerName;
	std::vector<std::pair<uint64_t, std::string>> candidates;
	DWORD ignoreFreezeUntil = 0;
	int slot = -1;
	int freezeTick = -1;
	bool frozen = false;
	DWORD deadline = 0;
	DWORD saveAskedAt = 0;
	std::string savePath;
	uint64_t lobby = 0;
	std::string status;
	DWORD lastRequest = 0;
	int joinTries = 0;
	DWORD joinRetryAt = 0;
	// The game to come back to is over, or its host turned this player away for good.
	bool over = false;
};
extern RejoinSession g_session;
bool AskNext(const std::string &why);
void BackTick();
bool InstallTurnOrders();
bool CaptureTurnOrders(char *t, unsigned seat, bool pause, turns::Input &input);
// Adds the orders of the second batch to the first; false, and nothing done, when they do not fit in one.
bool JoinTurnOrders(turns::Input &first, const turns::Input &second);
// `order`: which of them cannot wait for a stopped match to go on.
bool ApplyTurnOrders(char *t, const turns::Frame &frame, turns::DropWait::Order &order);
turns::DropWait::Order TurnOrderKind(const void *cmd);
void GuardTurnFlush(void *pump, bool &handled);
void TurnInstall(bool ready);
void TurnReset();
// The waits of the match that starts: none yet, or what the one before it left.
void TurnWaitStart(const turns::DropWait::Record &kept);
// `back`: whose return ended the wait, or -1.
turns::DropWait::Record TurnWaitSave(int back);
// The return that ended the wait came to nothing.
void TurnWaitAgain();
bool TurnBeforeAdvance(char *transport);
void TurnAfterAdvance(char *transport);
void TurnRecordState(const SyncSnapshot &state);
void TurnReceive(uint64_t peer, const std::string &data);
void TurnGameThreadTick();
// The turns of the match being played; null before they start and once this computer is out of them, or alone.
turns::Session *TurnSession();
// The players' games differ, and everybody stops until all of them load the same copy (rejoin_repair.cpp).
bool TurnRepairing();
// The turn of the difference ran here, and no other one will.
bool TurnStopped();
// What arrived from the others since the last time.
void TurnCatchUp();
// The match closes for everybody, as when the difference has no repair.
void TurnGiveUp(const char *why);
// Writes and sends what this computer knows of the difference.
void TurnReportDesync();
unsigned TurnQuitSeats();

void RepairTick();
// The turns go on without a repair, with one player, or are closing. `ended`: the match is over here.
void RepairStop(bool ended = false);
// Whether `peer` is the one who gives their copy, for the reload of that round.
bool RepairAccepts(uint64_t peer, unsigned round);
// The rest of a return that the repair takes the place of.
void RepairTakesOver();
void RepairFailed(int phase, const std::string &why);
std::vector<uint64_t> RepairPeers();
// Who plays on in the match loaded again, among `peers`, and who left it with nobody in their place.
void RepairSeats(const std::vector<uint64_t> &peers, uint32_t &mask, uint32_t &absent);
void RepairFillState(WireState &state, unsigned round);
void RepairFillRoom(turns::Room &room);
void RepairNetworkStarted(const WireState &state);
void RepairForget();
// Who left while it was stopped (WireState::absent), in the match being played.
unsigned RepairAbsent();
// The match closes with no repair: what was known of it.
void RepairRefused(const turns::Session &session);
void RepairLoaded();
// The first turn of the match loaded again.
void RepairRunning();
void TurnLobbyTick();
turns::LinkCosts TurnRoomCosts(const turns::Room &room);
void TurnForgetLobby();
// False for a replay, a broadcast or a match without network.
bool TurnsNeeded();
// `others`: the seats of the other players.
bool TurnReadRoom(char *transport, unsigned others, turns::Room &room);
// The members of the room nobody knows the seat of.
std::vector<uint64_t> TurnStrangers(const turns::Room &room);
bool TurnReadMembership(const turns::Room &room, unsigned &mask, unsigned &owner);
void TurnSend(uint64_t peer, const std::string &data);
// A match without a Steam room: the computers talk straight to each other, from before the first coordinated turn.
void TurnLanStart(char *transport);
void TurnLanPoll();
void TurnLanStop();
bool TurnLan();
// Some other player was reached there, now or before.
bool TurnLanMet();
void *__fastcall HookAdvanceTick(void *tp);
// The files of a problem report that say what the match did before it split.
void WriteDesyncFiles(unsigned tick);
void __stdcall HookDesync(unsigned tick, unsigned hash, unsigned compared);
// The sync snapshots (rejoin_desync.cpp): the hook of the game's hash, what a desync logs and sends, and the others' answers, on the Steam
// thread (the game's own desync box stops the game thread).
bool InstallDesyncSnapshots();
void DesyncSnapshotsReset();
// `match`: of the coordinated turns, or 0.
void DesyncReport(unsigned tick, unsigned hash, unsigned compared, uint64_t match);
void DesyncOnPeerMessage(uint64_t peer, const std::string &data);
void DesyncOnPeerTrace(uint64_t peer, const std::string &data);
// The file of each desync, with everybody's data (rejoin_case.cpp).
void DesyncCaseMatch(uint64_t match);
void DesyncCaseMine(uint64_t match, int32_t tick, const std::vector<SyncSnapshot> &snapshots);
void DesyncCaseOnPeerMessage(uint64_t peer, const std::string &name, const std::string &data);
// While a shared timer of a local object (handle 40000 or more) runs: its handle and class, for the checks of what it touches.
bool LocalTimerRunning(uint16_t &handle, uint32_t &vtable);
void NoteLocalTimerTouch(const char *what, void *from);
void __fastcall HookMsgExecute(void *cmd);
typedef void(__fastcall *SetPosition_t)(void *self, void *edx, uint32_t *pt, int a, int b);

void __fastcall HookSetPosition(void *self, void *edx, uint32_t *pt, int a, int b);
typedef void(__fastcall *RemoveFromMap_t)(void *self);
void __fastcall HookRemoveFromMap(void *self);
const int kMovesTicksWritten = 40;
const char kMovesFile[] = "logs/imperivm/rejoin/moves.txt";
uint32_t PositionsHash();
const uint16_t kFirstLocalHandle = 40000;
bool KeepLocalOutOfPositionsHash(void *obj, uint32_t before);
uint32_t *ThreadsChecksum(void *owner);
bool KeepLocalOutOfThreadsHash(void *owner, uint32_t *checksum, uint32_t before);
void TimerPush(char kind, void *owner, uint32_t id, uint32_t due, uint32_t before, void *from);
void MovePush(char kind, void *obj, uint32_t before, void *from);
bool WriteMoves(int from);
// Those of two turns, both included.
void TakeMoves(int from, int to, SyncDossier &out);
typedef void(__cdecl *TraceTileLine_t)(int, int, int, int, void *);
typedef void(__cdecl *SmoothPath_t)(int, void *, int);

typedef int(__fastcall *TileLineVisit_t)(void *self, void *edx, int x, int y);

struct HookOriginals {
	AdvanceTick_t advance = nullptr;
	Desync_t desync = nullptr;
	Exec_t msgExec = nullptr;
	StartThread_t startThread = nullptr;
	RescheduleThread_t reschedule = nullptr;
	StopThread_t stopThread = nullptr;
	DeleteThreadHook_t deleteThread = nullptr;
	SetThreadTime_t setThreadTime = nullptr;
	RandomRange_t randomRange = nullptr;
	AiUpdate_t aiUpdate = nullptr;
	SetPosition_t setPosition = nullptr;
	RemoveFromMap_t removeFromMap = nullptr;
	TraceTileLine_t traceTileLine = nullptr;
	SmoothPath_t smoothPath = nullptr;
	TileLineVisit_t tileLineVisit = nullptr;
};
extern HookOriginals g_orig;
void __cdecl HookTraceTileLine(int x1, int y1, int x2, int y2, void *visitor);
void __cdecl HookSmoothPath(int path, void *out, int flag);
int __fastcall HookTileLineVisit(void *self, void *edx, int x, int y);
bool HookAt(uintptr_t addr, void *detour, void **orig);

}
