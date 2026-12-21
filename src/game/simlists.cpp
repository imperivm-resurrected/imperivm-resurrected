// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/simlists.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "addr/engine.h"
#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/cellbits.h"
#include "core/flattable.h"
#include "core/log.h"
#include "game/gamehook.h"
#include "hooks/codepatch.h"

// With hundreds of units the scripts make and drop thousands of queries a second, and the engine pays for each one by going through
// whole lists: the script threads of its bucket to take out the query's (CVXThreadManager::UnlinkThread), every cell of the map to
// collect the objects of a class (CVXMap::ForEachObjectInRect), and every query there is to find the one made of the same two
// (FindOrCreateSetOpQuery) or those made of the one that goes (~CVXSetOpQuery).
//
// The lists stay the engine's, with their order, which the simulation depends on. The first calls of each kind and some of the later
// ones are also answered the engine's way and compared: a difference turns that table off and leaves the engine's answer.
namespace {
// Answers compared at the beginning, and one of each so many afterwards.
const unsigned kFirstChecks = 200, kCheckEvery = 1024;
const DWORD kReportMs = 30000;

template <class T> T &At(void *p, size_t offset) { return *reinterpret_cast<T *>(static_cast<char *>(p) + offset); }

struct PointerHash {
	uint32_t operator()(uintptr_t p) const { return MixBits(static_cast<uint32_t>(p) >> 3); }
};

// One of the tables: whether it is used, and how often.
struct Use {
	const char *what;
	bool on = false;
	unsigned calls = 0, slow = 0;

	bool Check()
	{
		const unsigned n = calls++;
		return n < kFirstChecks || n % kCheckEvery == 0;
	}
	void Differs()
	{
		on = false;
		LogE("game", "simulation lists: %s does not match the game's own (call %u); the game's way from now on", what, calls);
	}
};
Use g_threads{"the place of a script thread"}, g_cells{"the objects of a class"}, g_queries{"the query made of two"};

void Report()
{
	static DWORD since = 0;
	static unsigned threads = 0, cells = 0, queries = 0;
	const DWORD now = GetTickCount();
	if (!since) since = now;
	if (now - since < kReportMs) return;
	LogD("game", "simulation lists: in %.0f s, %u threads unlinked (%u the game's way in all), %u searches of a class (%u), %u queries looked for "
		"(%u tables made again)", (now - since) / 1000.0, g_threads.calls - threads, g_threads.slow, g_cells.calls - cells, g_cells.slow,
		g_queries.calls - queries, g_queries.slow);
	since = now;
	threads = g_threads.calls;
	cells = g_cells.calls;
	queries = g_queries.calls;
}

typedef void(__cdecl *Free_t)(void *memory);
void GameFree(void *memory) { reinterpret_cast<Free_t>(addr::kGameFree)(memory); }

// ---- Script threads.

// CVXThreadManager: the buckets (list<CVXThread*>: +4 its head node, +8 its size), their count, the thread being run, and the next node
// of the bucket being run. CVXThread +4: its time, which says its bucket.
const size_t kMgrBuckets = 0xc, kMgrBucketCount = 0x18, kMgrRunning = 0x1c, kMgrNextNode = 0x20, kMgrBucket = 0x24, kBucketSize = 0xc;
const size_t kThreadTime = 4;

struct Node {
	Node *next, *prev;
	void *thread;
};

// Where a thread is. Linked more than once (a new time without taking it out first), only the game's search says which goes.
struct Linked {
	void *mgr = nullptr;
	Node *node = nullptr;
	uint32_t bucket = 0;
	int times = 0;
};

typedef void(__fastcall *ThreadCall_t)(void *mgr, void *edx, void *thread);
typedef void(__fastcall *ClearThreads_t)(void *mgr);
ThreadCall_t g_origLink = nullptr, g_origUnlink = nullptr;
ClearThreads_t g_origClearThreads = nullptr;
FlatTable<uintptr_t, Linked, PointerHash> g_linked;
SRWLOCK g_linkedLock = SRWLOCK_INIT;

struct Locked {
	Locked() { AcquireSRWLockExclusive(&g_linkedLock); }
	~Locked() { ReleaseSRWLockExclusive(&g_linkedLock); }
	Locked(const Locked &) = delete;
	Locked &operator=(const Locked &) = delete;
};

uint32_t BucketOf(void *mgr, void *thread) { return At<uint32_t>(thread, kThreadTime) % At<uint32_t>(mgr, kMgrBucketCount); }
char *BucketAt(void *mgr, uint32_t bucket) { return At<char *>(mgr, kMgrBuckets) + bucket * kBucketSize; }

// One link of the thread is gone, and not known which when there were more.
void Forget(uintptr_t thread)
{
	Linked *l = g_linked.Find(thread);
	if (!l) return;
	if (--l->times <= 0) g_linked.Erase(thread);
	else l->node = nullptr;
}

void __fastcall HookLink(void *mgr, void *edx, void *thread)
{
	const Locked lock;
	g_origLink(mgr, edx, thread);
	if (!g_threads.on) return;
	const uint32_t bucket = BucketOf(mgr, thread);
	Linked &l = g_linked.Insert(reinterpret_cast<uintptr_t>(thread));
	l.mgr = mgr;
	l.bucket = bucket;
	// It always goes to the end of the bucket's list.
	l.node = ++l.times == 1 ? At<Node *>(BucketAt(mgr, bucket), 4)->prev : nullptr;
}

void __fastcall HookUnlink(void *mgr, void *edx, void *thread)
{
	const Locked lock;
	const uint32_t bucket = BucketOf(mgr, thread);
	char *list = BucketAt(mgr, bucket);
	const Linked *l = g_threads.on ? g_linked.Find(reinterpret_cast<uintptr_t>(thread)) : nullptr;
	if (l && l->node && l->mgr == mgr && l->bucket == bucket && g_threads.Check()) {
		const Node *head = At<Node *>(list, 4), *n = head->next;
		while (n != head && n->thread != thread) n = n->next;
		if (n != l->node) {
			g_threads.Differs();
			l = nullptr;
		}
	}
	if (!l || !l->node || l->mgr != mgr || l->bucket != bucket) {
		g_threads.slow++;
		const int size = At<int>(list, 8);
		g_origUnlink(mgr, edx, thread);
		if (At<int>(list, 8) < size) Forget(reinterpret_cast<uintptr_t>(thread));
		return;
	}
	Node *node = l->node;
	g_linked.Erase(reinterpret_cast<uintptr_t>(thread));
	if (At<void *>(mgr, kMgrRunning) == thread) At<void *>(mgr, kMgrRunning) = nullptr;
	if (At<uint32_t>(mgr, kMgrBucket) == bucket && At<Node *>(mgr, kMgrNextNode) == node) At<Node *>(mgr, kMgrNextNode) = node->next;
	node->prev->next = node->next;
	node->next->prev = node->prev;
	GameFree(node);
	At<int>(list, 8)--;
}

// In place of free() for the node of a thread that ended.
void __cdecl FreeEndedThread(void *node)
{
	{
		const Locked lock;
		Forget(reinterpret_cast<uintptr_t>(static_cast<Node *>(node)->thread));
	}
	GameFree(node);
}

void __fastcall HookClearThreads(void *mgr)
{
	g_origClearThreads(mgr);
	const Locked lock;
	g_linked.Filter([mgr](uintptr_t, const Linked &l) { return l.mgr != mgr; });
}

// ---- The objects of a class.

// CVXMap: its cells of 256x256 and its limits (left, top, right, bottom, inclusive). Each row has 128 cells of 28 bytes: +8 the first
// object, +0x10 the flags of all of them.
const size_t kMapCells = 0x24, kMapLimits = 0xb4, kCellSize = 0x1c, kCellFirst = 8, kCellFlags = 0x10;
const int kRowCells = 128, kCellSide = 256;
// CVXMapObj: its handle, its place, its flags (the low ones its player), the next of its cell and its class.
const size_t kObjHandle = 8, kObjX = 0x24, kObjY = 0x28, kObjFlags = 0x2c, kObjNext = 0x34, kObjClass = 0x3c;
const uint32_t kObjNotListed = 0x8000000;
// TRectArea: left, top, right, bottom.
const size_t kAreaRect = 8;
// deque<ushort>, in blocks of 8: its map of blocks and how many, the first element and their count.
const size_t kDequeMap = 4, kDequeMapSize = 8, kDequeFirst = 0xc, kDequeSize = 0x10;

// CClassObjCollector.
struct Collector {
	uint32_t flags;
	void *player, *cls;
	char *list;
	void *Deque() const { return list + 8; }
};

typedef void(__fastcall *CellCall_t)(void *object, void *edx, char *cell);
typedef void(__fastcall *Collect_t)(void *map, void *edx, void *area, Collector *collector);
typedef void(__fastcall *PushBack_t)(void *deque, void *edx, const uint16_t *value);
typedef int(__fastcall *IsDerivedFrom_t)(void *cls, void *edx, void *from);
typedef void *(__fastcall *KindOf_t)(void *self, void *edx, const char *name);
typedef int(__fastcall *IsDead_t)(void *self);
CellCall_t g_origLinkCell = nullptr, g_origUnlinkCell = nullptr;
Collect_t g_origCollect = nullptr;

// The cells with objects of the map at g_cellsAt. A cell may stay marked with nothing in it, never the opposite.
CellBits g_filled;
char *g_cellsAt = nullptr;
std::vector<uint16_t> g_found;

bool CellIndex(const char *cell, size_t &i)
{
	if (!g_cellsAt || cell < g_cellsAt) return false;
	i = static_cast<size_t>(cell - g_cellsAt) / kCellSize;
	return i < g_filled.Cells();
}

void __fastcall HookLinkCell(void *object, void *edx, char *cell)
{
	g_origLinkCell(object, edx, cell);
	size_t i = 0;
	if (CellIndex(cell, i)) g_filled.Set(i);
}

void __fastcall HookUnlinkCell(void *object, void *edx, char *cell)
{
	g_origUnlinkCell(object, edx, cell);
	size_t i = 0;
	if (CellIndex(cell, i) && !At<void *>(cell, kCellFirst)) g_filled.Clear(i);
}

void ReadCells(char *cells, size_t count)
{
	g_filled.Reset(count);
	g_cellsAt = cells;
	for (size_t i = 0; i < count; i++)
		if (At<void *>(cells + i * kCellSize, kCellFirst)) g_filled.Set(i);
}

// The classes met in a search and whether each comes from the one looked for: the objects of a cell are of many, in any order.
struct Derived {
	struct Entry {
		void *cls = nullptr;
		bool derived = false;
	};
	Entry entries[128];

	bool Is(void *cls, void *from)
	{
		Entry &e = entries[(reinterpret_cast<uintptr_t>(cls) >> 4) * 0x9e3779b1u >> 25];
		if (e.cls != cls) {
			e.cls = cls;
			e.derived = reinterpret_cast<IsDerivedFrom_t>(addr::kIsDerivedFrom)(cls, nullptr, from) != 0;
		}
		return e.derived;
	}
};

// CClassObjCollector::Visit without its push_back.
bool Collects(char *object, void *cls, Derived &derived)
{
	if (!derived.Is(At<void *>(object, kObjClass), cls)) return false;
	char *base = object + 4 + At<int>(At<void *>(object, 4), 4);
	void *script = reinterpret_cast<KindOf_t>(At<void **>(base, 0)[1])(base, nullptr, *reinterpret_cast<const char *const *>(addr::kScriptObjClassName));
	return script && !reinterpret_cast<IsDead_t>(At<void **>(script, 0)[0x50 / 4])(script);
}

// The handles the game's function would add, in its order. False when the area is not inside the map as that function expects it.
bool CollectFilled(void *map, void *area, const Collector &c, std::vector<uint16_t> &out)
{
	const int *limits = &At<int>(map, kMapLimits), *rect = &At<int>(area, kAreaRect);
	const int left = std::max(rect[0], limits[0]), top = std::max(rect[1], limits[1]);
	const int right = std::min(rect[2], limits[2]), bottom = std::min(rect[3], limits[3]);
	const int rows = (limits[3] + 1) / kCellSide;
	if (left < 0 || top < 0 || right < left || bottom < top || right / kCellSide >= kRowCells || bottom / kCellSide >= rows) return false;
	char *cells = At<char *>(map, kMapCells);
	const size_t count = static_cast<size_t>(rows) * kRowCells;
	if (!cells) return false;
	if (cells != g_cellsAt || count != g_filled.Cells()) ReadCells(cells, count);
	Derived derived;
	for (int row = top / kCellSide; row <= bottom / kCellSide; row++) {
		const size_t end = static_cast<size_t>(row) * kRowCells + right / kCellSide + 1;
		for (size_t i = g_filled.Next(static_cast<size_t>(row) * kRowCells + left / kCellSide, end); i < end; i = g_filled.Next(i + 1, end)) {
			char *cell = cells + i * kCellSize;
			if (!(At<uint32_t>(cell, kCellFlags) & c.flags)) continue;
			const int x = static_cast<int>(i % kRowCells) * kCellSide, y = row * kCellSide;
			const bool inside = x >= rect[0] && x + kCellSide <= rect[2] && y >= rect[1] && y + kCellSide <= rect[3];
			for (char *o = At<char *>(cell, kCellFirst); o; o = At<char *>(o, kObjNext)) {
				const uint32_t flags = At<uint32_t>(o, kObjFlags);
				if (!(flags & c.flags) || (flags & kObjNotListed)) continue;
				if (!inside) {
					const int ox = At<int>(o, kObjX), oy = At<int>(o, kObjY);
					if (ox < rect[0] || ox > rect[2] || oy < rect[1] || oy > rect[3]) continue;
				}
				if (Collects(o, c.cls, derived)) out.push_back(At<uint16_t>(o, kObjHandle));
			}
		}
	}
	return true;
}

// The deque ends with those handles, after the first `before`.
bool EndsWith(void *deque, uint32_t before, const std::vector<uint16_t> &found)
{
	if (At<uint32_t>(deque, kDequeSize) != before + found.size()) return false;
	for (size_t i = 0; i < found.size(); i++) {
		const uint32_t at = At<uint32_t>(deque, kDequeFirst) + before + static_cast<uint32_t>(i);
		uint32_t block = at >> 3;
		if (block >= At<uint32_t>(deque, kDequeMapSize)) block -= At<uint32_t>(deque, kDequeMapSize);
		if (At<uint16_t **>(deque, kDequeMap)[block][at & 7] != found[i]) return false;
	}
	return true;
}

void __fastcall HookCollect(void *map, void *edx, void *area, Collector *c)
{
	Report();
	g_found.clear();
	if (!g_cells.on || !CollectFilled(map, area, *c, g_found)) {
		g_cells.slow++;
		g_origCollect(map, edx, area, c);
		return;
	}
	if (g_cells.Check()) {
		const uint32_t before = At<uint32_t>(c->Deque(), kDequeSize);
		g_origCollect(map, edx, area, c);
		if (!EndsWith(c->Deque(), before, g_found)) g_cells.Differs();
		return;
	}
	for (const uint16_t handle : g_found) reinterpret_cast<PushBack_t>(addr::kDequeUShortPushBack)(c->Deque(), nullptr, &handle);
}

// ---- The queries made of two.

// CVXSetOpQuery: its operation and the two queries.
const size_t kQueryOp = 0x54, kQueryFirst = 0x58, kQuerySecond = 0x5c, kQueryBytes = 0x68;

struct QueryKey {
	uint32_t op = 0;
	uintptr_t first = 0, second = 0;
	bool operator==(const QueryKey &o) const { return op == o.op && first == o.first && second == o.second; }
};
struct QueryHash {
	uint32_t operator()(const QueryKey &k) const { return MixBits(MixBits(static_cast<uint32_t>(k.first) + k.op) + static_cast<uint32_t>(k.second)); }
};

struct QueryVector {
	void *allocator;
	void **first, **last, **end;
	size_t Size() const { return first ? static_cast<size_t>(last - first) : 0; }
};
QueryVector &Queries() { return *reinterpret_cast<QueryVector *>(addr::kSetOpQueries); }

typedef void *(__cdecl *FindQuery_t)(int op, void *first, void *second);
typedef void(__fastcall *QueryDtor_t)(void *query);
typedef void(__cdecl *PersistQueries_t)(void *stream);
typedef void *(__cdecl *New_t)(size_t bytes);
typedef void *(__fastcall *QueryCtor_t)(void *memory, void *edx, int op, void *first, void *second, int full);
typedef void(__fastcall *VectorInsert_t)(void *vector, void *edx, void **at, size_t n, void **value);
typedef void(__fastcall *StartQuery_t)(void *query);
FindQuery_t g_origFindQuery = nullptr;
QueryDtor_t g_origQueryDtor = nullptr;
PersistQueries_t g_origPersistQueries = nullptr;

FlatTable<QueryKey, void *, QueryHash> g_byParts;
// How many queries are made of each one.
FlatTable<uintptr_t, int, PointerHash> g_partOf;
size_t g_known = 0;
// Some queries have the same parts: the game takes the first, so taking one out needs the table made again.
bool g_repeated = false;
bool g_stale = true;

QueryKey KeyOf(void *query)
{
	QueryKey k;
	k.op = At<uint32_t>(query, kQueryOp);
	k.first = At<uintptr_t>(query, kQueryFirst);
	k.second = At<uintptr_t>(query, kQuerySecond);
	return k;
}

void Know(void *query)
{
	const QueryKey k = KeyOf(query);
	if (g_byParts.Find(k)) g_repeated = true;
	else g_byParts.Insert(k) = query;
	g_partOf.Insert(k.first)++;
	g_partOf.Insert(k.second)++;
}

void KnowAll()
{
	const QueryVector &all = Queries();
	if (!g_stale && g_known == all.Size()) return;
	g_queries.slow++;
	g_byParts.Clear();
	g_partOf.Clear();
	g_repeated = g_stale = false;
	g_known = all.Size();
	for (size_t i = 0; i < g_known; i++)
		if (all.first[i]) Know(all.first[i]);
}

void NotPart(uintptr_t query)
{
	int *n = g_partOf.Find(query);
	if (n && --*n <= 0) g_partOf.Erase(query);
}

void *SearchQuery(const QueryKey &key)
{
	const QueryVector &all = Queries();
	for (size_t i = 0; i < all.Size(); i++)
		if (all.first[i] && KeyOf(all.first[i]) == key) return all.first[i];
	return nullptr;
}

// As the end of FindOrCreateSetOpQuery.
void *NewQuery(int op, void *first, void *second)
{
	void *query = reinterpret_cast<New_t>(addr::kOperatorNew)(kQueryBytes);
	if (query) query = reinterpret_cast<QueryCtor_t>(addr::kSetOpQueryCtor)(query, nullptr, op, first, second, 1);
	QueryVector &all = Queries();
	if (all.first && all.last < all.end) *all.last++ = query;
	else reinterpret_cast<VectorInsert_t>(addr::kQueryVectorInsert)(&all, nullptr, all.last, 1, &query);
	reinterpret_cast<StartQuery_t>(addr::kStartQueryThread)(query);
	return query;
}

void *__cdecl HookFindQuery(int op, void *first, void *second)
{
	if (!g_queries.on) return g_origFindQuery(op, first, second);
	KnowAll();
	QueryKey key;
	key.op = static_cast<uint32_t>(op);
	key.first = reinterpret_cast<uintptr_t>(first);
	key.second = reinterpret_cast<uintptr_t>(second);
	void **known = g_byParts.Find(key);
	void *query = known ? *known : nullptr;
	if (g_queries.Check() && SearchQuery(key) != query) {
		g_queries.Differs();
		return g_origFindQuery(op, first, second);
	}
	if (query) return query;
	query = NewQuery(op, first, second);
	Know(query);
	g_known++;
	return query;
}

// The game's loop over every query, which its destructor no longer does: those made of this one lose it.
void ForgetPart(void *query)
{
	const QueryVector &all = Queries();
	for (size_t i = 0; i < all.Size(); i++) {
		if (!all.first[i] || all.first[i] == query) continue;
		for (const size_t part : {kQueryFirst, kQuerySecond})
			if (At<void *>(all.first[i], part) == query) {
				At<void *>(all.first[i], part) = nullptr;
				g_stale = true;
			}
	}
}

void __fastcall HookQueryDtor(void *query)
{
	// With the tables out of date (a match that ends destroys every query in a row) the loop is cheaper than making them again.
	if (!g_queries.on || g_stale || g_known != Queries().Size()) {
		g_stale = true;
		ForgetPart(query);
		g_origQueryDtor(query);
		return;
	}
	if (g_partOf.Find(reinterpret_cast<uintptr_t>(query))) ForgetPart(query);
	const QueryKey key = KeyOf(query);
	void **known = g_byParts.Find(key);
	if (known && *known == query) g_byParts.Erase(key);
	NotPart(key.first);
	NotPart(key.second);
	if (g_repeated) g_stale = true;
	if (g_known) g_known--;
	// It takes the query out of the vector and then drops its two parts, which come back here when nobody else has them.
	g_origQueryDtor(query);
}

void __cdecl HookPersistQueries(void *stream)
{
	g_stale = true;
	g_origPersistQueries(stream);
	g_stale = true;
}

bool InstallThreads()
{
	uint8_t original[5], patched[5];
	CallBytes(original, addr::kThreadEndedFree, addr::kGameFree);
	CallBytes(patched, addr::kThreadEndedFree, reinterpret_cast<uintptr_t>(&FreeEndedThread));
	return HookFunction(addr::kClearAllThreads, &HookClearThreads, &g_origClearThreads) && HookFunction(addr::kLinkThread, &HookLink, &g_origLink) &&
		HookFunction(addr::kUnlinkThread, &HookUnlink, &g_origUnlink) && PatchCode(addr::kThreadEndedFree, original, patched, sizeof(patched));
}

bool InstallCells()
{
	return HookFunction(addr::kLinkIntoCell, &HookLinkCell, &g_origLinkCell) && HookFunction(addr::kUnlinkFromCell, &HookUnlinkCell, &g_origUnlinkCell) &&
		HookFunction(addr::kCollectClassInRect, &HookCollect, &g_origCollect);
}

bool InstallQueries()
{
	const uint8_t ifNone[2] = {0x74, 0x25}, always[2] = {0xeb, 0x25};
	// The destructor's hook does what the jump leaves out, so it goes first.
	return HookFunction(addr::kSetOpQueryDtor, &HookQueryDtor, &g_origQueryDtor) && PatchCode(addr::kSetOpQueryForgetJump, ifNone, always, 2) &&
		HookFunction(addr::kPersistSetOpQueries, &HookPersistQueries, &g_origPersistQueries) &&
		HookFunction(addr::kFindOrCreateSetOpQuery, &HookFindQuery, &g_origFindQuery);
}
}

void InstallSimLists(bool knownExe)
{
	if (!knownExe) return;
	g_threads.on = InstallThreads();
	g_cells.on = InstallCells();
	g_queries.on = InstallQueries();
	for (const Use *u : {&g_threads, &g_cells, &g_queries})
		if (!u->on) LogE("game", "simulation lists: %s could not be hooked; the game's way", u->what);
	LogI("game", "simulation lists: script threads, objects of a class and queries found by table");
}
