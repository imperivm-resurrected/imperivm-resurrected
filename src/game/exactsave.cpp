// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/exactsave.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "addr/engine.h"
#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/exactstate.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "game/gamelayout.h"
#include "hooks/gamefiles.h"
#include "hooks/gameload.h"

namespace {
const unsigned kReadMode = 1;
const size_t kGameTick = 0x1258;
const size_t kReplayPlayed = 0x44e4, kBucketsBegin = 0x44f0, kBucketsEnd = 0x44f4;
const size_t kBucketSize = 0xf8;
const size_t kThreadManagers = 0x1294;
const unsigned kManagers = 3, kRing = 1000;
const uint32_t kNoHandle = 0xffff;
const size_t kSquareSize = 0x1c;
const size_t kPathGoesOn = 0x88;
// TVXSquad: its number, its friends around (an ObjList, with its deque of handles) and who attacked it last.
const size_t kSquadNumber = 0x34, kSquadFriends = 0x90 + 8, kSquadAttacker = 0xc0;
const size_t kPlayerArmy = 0x8c;
const size_t kQueryAnswers = 0x24;
// CVXMapObj: its flags; CVXBuilding: whom its player told it to shoot at, which the game does not save.
const size_t kObjectFlags = 0x2c, kBuildingTarget = 0x1fc;
const uint32_t kIsBuilding = 0x800000;

template <class T> T &At(void *p, size_t off) { return *reinterpret_cast<T *>(static_cast<uint8_t *>(p) + off); }
uint8_t *Game() { return *reinterpret_cast<uint8_t **>(addr::kGame); }
bool IsDemo() { return reinterpret_cast<int(__cdecl *)()>(addr::kIsDemoPlayback)() != 0; }

// The nodes of the timers due at one tick of a manager's ring, a std::list.
struct TimerNode {
	TimerNode *next, *prev;
	uint32_t *timer;
};

TimerNode *RingAt(uint8_t *game, uint32_t key)
{
	uint8_t *manager = At<uint8_t *>(game, kThreadManagers + key / kRing * 4);
	return At<TimerNode *>(At<uint8_t *>(manager, 0xc), key % kRing * 0xc + 4);
}

uint16_t HandleOf(uint8_t *object) { return At<uint16_t>(object, 8); }

// What the game saves of an owner of timers that has no handle, so that it is known again: several of a class can be due at the same tick.
uint32_t OwnerWithoutHandle(uint8_t *game, uint8_t *owner)
{
	const uintptr_t vtable = At<uintptr_t>(owner, 0);
	uint32_t hash = static_cast<uint32_t>(vtable);
	const auto add = [&hash](uint32_t v) { hash = (hash ^ v) * 0x01000193u; };
	const auto place = [&](void *object) {
		if (!object) return;
		add(At<uint32_t>(object, 0x24));
		add(At<uint32_t>(object, 0x28));
	};
	if (vtable == addr::kSquadVtable) {
		add(At<uint16_t>(owner, kSquadNumber));
	}
	else if (vtable == addr::kArrowShotVtable) {
		place(owner);
		// Target and archer, times and points.
		for (size_t at = 0x70; at < 0x84; at += 4) add(At<uint32_t>(owner, at));
	}
	else if (vtable == addr::kFireSmokeVtable) {
		place(owner);
		add(At<uint32_t>(owner, 0x74));
		add(At<uint32_t>(owner, 0x78));
	}
	else if (vtable == addr::kFireSmokePointVtable) {
		if (uint8_t *building = At<uint8_t *>(owner, 0x1c)) add(HandleOf(building));
		place(At<void *>(owner, 0x28));
		place(At<void *>(owner, 0x2c));
	}
	else {
		for (int i = 0; i < 16; i++) {
			if (At<uint8_t *>(layout::PlayerAt(reinterpret_cast<char *>(game), i), layout::kPlayerAi) == owner) add(static_cast<uint32_t>(i) + 1);
		}
	}
	return hash | 0x80000000u;
}

// CVXThread: its number (+0x10) and its owner (+0x14).
uint64_t TimerKey(uint8_t *game, const TimerNode *node)
{
	uint8_t *owner = reinterpret_cast<uint8_t *>(node->timer[5]);
	const uint16_t handle = HandleOf(owner);
	return static_cast<uint64_t>(handle != kNoHandle ? handle : OwnerWithoutHandle(game, owner)) << 32 | node->timer[4];
}

std::vector<TimerNode *> TimersOf(TimerNode *head)
{
	std::vector<TimerNode *> out;
	for (TimerNode *n = head->next; n != head; n = n->next) out.push_back(n);
	return out;
}

// CVXMapCell: its first (+8) and last (+0xc) objects; CVXMapObj: the next (+0x34) and the one before (+0x38) in its square.
uint8_t *SquareAt(uint32_t i) { return At<uint8_t *>(*reinterpret_cast<uint8_t **>(addr::kMap), 0x24) + i * kSquareSize; }
// An array of the game's compiler, with its count before the first.
uint32_t Squares() { return *reinterpret_cast<const uint32_t *>(SquareAt(0) - 4); }

std::vector<uint8_t *> ObjectsOf(uint8_t *square)
{
	std::vector<uint8_t *> out;
	for (uint8_t *o = At<uint8_t *>(square, 8); o; o = At<uint8_t *>(o, 0x34)) out.push_back(o);
	return out;
}

// The queries that keep what they found until they look again (CVXComplexQuery): a deque of handles at +0x24.
bool KeepsAnswers(const void *object)
{
	const uintptr_t vtable = *static_cast<const uintptr_t *>(object);
	return vtable >= addr::kUnitsInSettlementQueryVtable && vtable <= addr::kCircleAreaQueryVtable;
}

// A deque of handles of the game's compiler: its blocks of eight (+4), how many (+8), the first item (+0xc) and how many (+0x10).
std::vector<uint16_t> HandlesOf(const uint32_t *deque)
{
	const uint16_t *const *blocks = reinterpret_cast<const uint16_t *const *>(deque[1]);
	std::vector<uint16_t> out;
	for (uint32_t i = deque[3]; i != deque[3] + deque[4]; i++) {
		uint32_t block = i >> 3;
		if (deque[2] <= block) block -= deque[2];
		out.push_back(blocks[block][i & 7]);
	}
	return out;
}

void AddHandle(uint32_t *deque, uint16_t handle)
{
	reinterpret_cast<void(__fastcall *)(void *, void *, const uint16_t *)>(addr::kDequeUShortPushBack)(deque, nullptr, &handle);
}

// CVXArmy (+0x8c of each player): its squads. Those without units too: they get new ones later and still know who attacked them.
template <class Fn> void EachSquad(uint8_t *game, Fn fn)
{
	for (int i = 0; i < 16; i++) {
		uint8_t *army = At<uint8_t *>(layout::PlayerAt(reinterpret_cast<char *>(game), i), kPlayerArmy);
		if (!army) continue;
		for (uint8_t **squad = At<uint8_t **>(army, 0xc), **end = At<uint8_t **>(army, 0x10); squad != end; squad++) {
			if (*squad) fn(At<uint16_t>(*squad, kSquadNumber), *squad);
		}
	}
}

// CVXFormObj: its hero (+8), and whether its path goes on, which a loaded game works out again and is not always the same.
struct FormationNode {
	FormationNode *next, *prev;
	uint8_t *formation;
};

template <class Fn> void EachFormation(Fn fn)
{
	FormationNode *head = *reinterpret_cast<FormationNode **>(addr::kFormations);
	if (!head) return;
	for (FormationNode *n = head->next; n != head; n = n->next) {
		if (uint8_t *hero = At<uint8_t *>(n->formation, 8)) fn(HandleOf(hero), At<uint32_t>(n->formation, kPathGoesOn));
	}
}

// A vector of the game's compiler: begin, end and end of its room after a first word that does not matter.
struct GameVector {
	uint32_t unused;
	uint32_t *begin, *end, *room;
	size_t Size() const { return begin ? static_cast<size_t>(end - begin) : 0; }
};

void *GameNew(size_t size) { return reinterpret_cast<void *(__cdecl *)(size_t)>(addr::kOperatorNew)(size); }

ExactState TakeState(uint8_t *game)
{
	ExactState s;
	s.tick = At<uint32_t>(game, kGameTick);
	const uint8_t *bucket = At<uint8_t *>(game, kBucketsBegin);
	const uint32_t buckets = bucket ? static_cast<uint32_t>((At<uint8_t *>(game, kBucketsEnd) - bucket) / kBucketSize) : 0;
	s.played = IsDemo() ? At<uint32_t>(game, kReplayPlayed) : buckets;
	std::memcpy(s.hashes, reinterpret_cast<const void *>(addr::kSyncHashes), sizeof(s.hashes));
	const uint32_t squares = Squares();
	for (uint32_t i = 0; i < squares; i++) {
		std::vector<uint16_t> handles;
		for (uint8_t *o : ObjectsOf(SquareAt(i))) {
			if (HandleOf(o) == kNoHandle) continue;
			handles.push_back(HandleOf(o));
			if (!(At<uint32_t>(o, kObjectFlags) & kIsBuilding)) continue;
			if (const uint16_t target = At<uint16_t>(o, kBuildingTarget); target != kNoHandle) s.targets.push_back({HandleOf(o), {target}});
		}
		if (handles.size() > 1) s.squares.emplace_back(i, std::move(handles));
	}
	for (uint32_t i = 0; i < kManagers * kRing; i++) {
		std::vector<uint64_t> keys;
		for (const TimerNode *n : TimersOf(RingAt(game, i))) keys.push_back(TimerKey(game, n));
		if (keys.size() > 1) s.timers.emplace_back(i, std::move(keys));
	}
	void **objects = reinterpret_cast<void **>(addr::kHandleTable);
	for (uint32_t i = 0; i < kNoHandle; i++) {
		if (!objects[i] || !KeepsAnswers(objects[i])) continue;
		std::vector<uint16_t> answers = HandlesOf(&At<uint32_t>(objects[i], kQueryAnswers));
		if (!answers.empty()) s.queries.emplace_back(i, std::move(answers));
	}
	EachFormation([&s](uint16_t hero, uint32_t goesOn) { s.formations.emplace_back(hero, std::vector<uint32_t>{goesOn}); });
	EachSquad(game, [&s](uint32_t number, uint8_t *squad) {
		std::vector<uint16_t> known = HandlesOf(&At<uint32_t>(squad, kSquadFriends));
		known.insert(known.begin(), At<uint16_t>(squad, kSquadAttacker));
		if (known.size() > 1 || known[0] != kNoHandle) s.squads.emplace_back(number, std::move(known));
	});
	const GameVector &sites = *reinterpret_cast<const GameVector *>(addr::kCatapultSites);
	for (uint32_t i = 0; i < sites.Size(); i++) {
		const GameVector *list = reinterpret_cast<const GameVector *>(sites.begin[i]);
		if (!list) continue;
		std::vector<uint32_t> places(list->begin, list->begin + list->Size());
		for (size_t k = 2; k < places.size(); k += 3) places[k] = HandleOf(reinterpret_cast<uint8_t *>(places[k]));
		s.sites.emplace_back(i, std::move(places));
	}
	return s;
}

void PutState(uint8_t *game, const ExactState &s)
{
	unsigned missing = 0;
	for (const auto &list : s.squares) {
		if (list.first >= Squares()) continue;
		uint8_t *square = SquareAt(list.first);
		const std::vector<uint8_t *> now = ObjectsOf(square), then = exactstate::InOrder(now, list.second, HandleOf);
		if (now == then) continue;
		At<uint8_t *>(square, 8) = then.front();
		At<uint8_t *>(square, 0xc) = then.back();
		for (size_t i = 0; i < then.size(); i++) {
			At<uint8_t *>(then[i], 0x34) = i + 1 < then.size() ? then[i + 1] : nullptr;
			At<uint8_t *>(then[i], 0x38) = i ? then[i - 1] : nullptr;
		}
	}
	for (const auto &list : s.timers) {
		if (list.first >= kManagers * kRing) continue;
		TimerNode *head = RingAt(game, list.first), *last = head;
		for (TimerNode *n : exactstate::InOrder(TimersOf(head), list.second, [game](const TimerNode *n) { return TimerKey(game, n); })) {
			last->next = n;
			n->prev = last;
			last = n;
		}
		last->next = head;
		head->prev = last;
	}
	void **objects = reinterpret_cast<void **>(addr::kHandleTable);
	for (const auto &list : s.queries) {
		void *query = list.first < kNoHandle ? objects[list.first] : nullptr;
		if (!query || !KeepsAnswers(query)) {
			missing++;
			continue;
		}
		uint32_t *answers = &At<uint32_t>(query, kQueryAnswers);
		if (answers[4]) continue;
		for (const uint16_t handle : list.second) AddHandle(answers, handle);
	}
	for (const auto &list : s.targets) {
		void *building = list.first < kNoHandle ? objects[list.first] : nullptr;
		if (!building || !(At<uint32_t>(building, kObjectFlags) & kIsBuilding) || list.second.size() != 1) continue;
		At<uint16_t>(building, kBuildingTarget) = list.second[0];
	}
	EachFormation([&s](uint16_t hero, uint32_t &goesOn) {
		for (const auto &f : s.formations) {
			if (f.first == hero && f.second.size() == 1) goesOn = f.second[0];
		}
	});
	EachSquad(game, [&s](uint32_t number, uint8_t *squad) {
		for (const auto &list : s.squads) {
			if (list.first != number || list.second.empty()) continue;
			At<uint16_t>(squad, kSquadAttacker) = list.second[0];
			uint32_t *friends = &At<uint32_t>(squad, kSquadFriends);
			if (friends[4]) continue;
			for (size_t i = 1; i < list.second.size(); i++) AddHandle(friends, list.second[i]);
		}
	});
	GameVector &sites = *reinterpret_cast<GameVector *>(addr::kCatapultSites);
	for (const auto &list : s.sites) {
		if (list.first >= sites.Size() || sites.begin[list.first]) continue;
		std::vector<uint32_t> places;
		for (size_t k = 0; k + 2 < list.second.size(); k += 3) {
			void *building = list.second[k + 2] < kNoHandle ? objects[list.second[k + 2]] : nullptr;
			if (building) places.insert(places.end(), {list.second[k], list.second[k + 1], reinterpret_cast<uint32_t>(building)});
			else missing++;
		}
		GameVector *made = static_cast<GameVector *>(GameNew(sizeof(GameVector)));
		*made = GameVector();
		if (!places.empty()) {
			made->begin = static_cast<uint32_t *>(GameNew(places.size() * 4));
			made->end = made->room = std::copy(places.begin(), places.end(), made->begin);
		}
		sites.begin[list.first] = reinterpret_cast<uint32_t>(made);
	}
	std::memcpy(reinterpret_cast<void *>(addr::kSyncHashes), s.hashes, sizeof(s.hashes));
	if (IsDemo()) At<uint32_t>(game, kReplayPlayed) = s.played;
	if (missing) LogW("game", "exact save: %u objects of the state are not in the loaded game", missing);
}

// The game works that out again when it saves too, in the match being played: from then on the formation marched otherwise than in the
// computers that had not saved.
typedef void(__fastcall *Persist_t)(void *formation, void *edx, void *stream);
Persist_t g_origPersist = nullptr;

void __fastcall HookFormationPersist(void *formation, void *edx, void *stream)
{
	const bool saving = At<int>(stream, 0x10) == 0;
	const uint32_t goesOn = At<uint32_t>(formation, kPathGoesOn);
	g_origPersist(formation, edx, stream);
	if (saving) At<uint32_t>(formation, kPathGoesOn) = goesOn;
}

// The state goes in the file of the save as the game writes it, after all it reads back. Past the end of the file it broke the save: the game
// takes the size of the file for the end of the last compressed block. Only the saves to a file carry it: a MatchCopy has its own.
bool g_toFile = false;
typedef void(__fastcall *PersistGame_t)(void *self, void *edx, void *stream);
PersistGame_t g_origPersistGame = nullptr;

void __fastcall HookPersistSavedGame(void *self, void *edx, void *stream)
{
	std::string tail;
	if (g_toFile && At<int>(stream, 0x10) == 0) tail = exactstate::Tail(ExactSaveTake());
	g_origPersistGame(self, edx, stream);
	for (size_t i = 0; i < tail.size(); i += 4) {
		uint32_t part = 0;
		std::memcpy(&part, tail.data() + i, 4);
		reinterpret_cast<void(__fastcall *)(void *, void *, uint32_t *, const char *)>((*static_cast<void ***>(stream))[0x44 / 4])(stream, nullptr, &part, nullptr);
	}
}

void AfterGameLoad(const char *path, int result)
{
	if (result != 0 || !path) return;
	const std::string packed = ExactSaveRead(path);
	if (!packed.empty() && ExactSavePut(packed)) LogD("saves", "exact save: restored");
}
}

std::string ExactSaveTake()
{
	uint8_t *game = Game();
	return game && *reinterpret_cast<void **>(addr::kMap) ? exactstate::Pack(TakeState(game)) : std::string();
}

bool ExactSavePut(const std::string &packed)
{
	uint8_t *game = Game();
	ExactState state;
	if (!game || !exactstate::Unpack(packed, state) || state.tick != At<uint32_t>(game, kGameTick)) {
		LogW("saves", "exact save: what the save leaves out is not of this match; it may go its own way");
		return false;
	}
	PutState(game, state);
	return true;
}

ExactSaveToFile::ExactSaveToFile() { g_toFile = true; }
ExactSaveToFile::~ExactSaveToFile() { g_toFile = false; }

std::string ExactSaveRead(const char *gamePath)
{
	std::vector<char> file;
	uint32_t size = 0;
	const size_t end = exactstate::kTailEnd;
	if (!ReadGameFile(gamePath, kReadMode, file) || file.size() < end) return {};
	if (!exactstate::TailSize(std::string(file.end() - end, file.end()), size) || file.size() < end + size) return {};
	return std::string(file.end() - end - size, file.end() - end);
}

void InstallExactSave(bool knownExe)
{
	if (!knownExe) return;
	if (!HookFunction(addr::kFormationPersist, &HookFormationPersist, &g_origPersist)) LogE("saves", "exact save: saving can change the march of the formations");
	if (!HookFunction(addr::kPersistSavedGame, &HookPersistSavedGame, &g_origPersistGame)) LogE("saves", "exact save: the saves go without it");
	if (InstallGameLoadHook(knownExe)) OnGameLoadedFrom(&AfterGameLoad);
}
