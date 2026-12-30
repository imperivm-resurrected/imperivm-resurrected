// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "game/worldzoom.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iterator>
#include <memory>
#include <mutex>
#include <new>
#include <utility>
#include <vector>

#include "addr/script.h"
#include "addr/state.h"
#include "addr/world.h"
#include "core/config.h"
#include "core/log.h"
#include "core/perfstats.h"
#include "core/playout.h"
#include "game/bigmap.h"
#include "game/chat.h"
#include "game/controls.h"
#include "game/gamelayout.h"
#include "game/loadcurtain.h"
#include "game/mapcursor.h"
#include "game/minimap.h"
#include "game/povfog.h"
#include "game/respawnsites.h"
#include "game/routedots.h"
#include "game/supplyroutes.h"
#include "game/worldcam.h"
#include "game/worldfog.h"
#include "game/worldhooks.h"
#include "game/worldnear.h"
#include "game/worldterrain.h"
#include "game/zoomview.h"
#include "hooks/displaymode.h"

namespace {
typedef void(__fastcall *CenterOn_t)(void *view, void *edx, int *pos, int *x);

// CVXVisibleMgr: the view (+0x618) and the bounds of the map (+0x628), inclusive int rectangles of the projected space.
const ptrdiff_t kViewRect = 0x618, kMapBounds = 0x628;
// CWindow: its rectangle (+0x10, inclusive shorts) and its flags (+0x28, 2 while shown).
const ptrdiff_t kWindowRect = 0x10, kWindowFlags = 0x28;
// The background work (the land, the explored ground and the decor) runs at most this often, on the outermost update only.
const double kStepEveryMs = 15;
// The land is drawn whole under the loading curtain, for this long at most; what is left then comes with the updates, this much with each:
// with more, a match stuttered for its first 25 s.
const double kLandLoadingMs = 4000, kLandStepMs = 2;
// The scene is read again at most this often; the camera moves over it at the pace of the screen.
const double kSceneEveryMs = 16;
// Units are seen to jump when a scene comes later than this after the one before.
const double kSceneLateMs = 40;
// Reading it takes at most one part in this of the game's thread, as long as that leaves a scene each kSceneAtLeastMs.
const double kSceneShare = 3, kSceneAtLeastMs = 33;
// Each notch of the wheel takes z this much further in; a z this close to a whole number is that number, so pixels stay square blocks.
const float kZMax = 4.0f;
// The wheel is also the middle button, easily pressed while it turns fast: it drags the camera once the mouse has gone this far (in the
// game's pixels) with it down, and not if the wheel turned this recently.
const int kDragFrom = 6;
const double kDragAfterWheelMs = 250;
// The middle button let go sooner than this, where it was pressed, is a click.
const double kClickMs = 500;
// A step of the wheel that moves the camera: the share of the map view's height, and how long after one the next adds to it.
const float kCameraStep = 0.22f;
const double kCameraStepsMs = 600;
// The game's world stays silenced while the presenter drew the world this recently.
const double kSilenceAfterMs = 1000;
// A scene at z = 1 waits this long at most for the pictures of all its objects before the game's world is silenced.
const double kPicturesWaitMs = 3000;
// Below z = 1 the game's view follows the camera when it is a quarter of the view away, at most this often, while the cursor is not over
// the map view; while it is, the game's view follows the world point under the cursor instead, once that point is more than kPointerOff of
// the view from the view's centre and the mouse has been still for kPointerStillMs (at once when the point is out of the view and a button
// is down, goes down or comes up, so the game never takes a press, a box or a drag at a point other than the one under the cursor): each
// time it moves costs the game some milliseconds, a hitch of the mouse if it came along with every sweep of it. The cursor does not wait
// for it (game/mapcursor.h).
const double kFollowFarEveryMs = 150;
const float kPointerOff = 0.25f;
const double kPointerStillMs = 150;
// The whole of a small map counts as far below this z.
const float kFarOnSmallMap = 0.8f;
// A cave is under the cursor this near it at least, in logical pixels.
const float kCaveReach = 14;
// After the camera moves under a still cursor, the game is given a move of the mouse where it is (its hover, its box, its cursor and its
// building's ghost follow the world point under the cursor), at most this often.
const double kPointerPostEveryMs = 30;
// What is under a still cursor is looked at again this often: a unit that comes under it changes the cursor without the mouse moving.
const double kPointerPickEveryMs = 25;
// While the mouse goes over bare land or along one object its cursor is looked at again this often.
const double kCursorMovedEveryMs = 100;
// CVXMapObj: its visual.
const ptrdiff_t kObjVisual = 0x40;
// Past z = 1 the camera's footprint may stick out of the game's view this much (SetViewRect rounds its left to 4).
const float kFollowSlack = 4;
// The strips of the land at 1:1 are drawn for up to this long in each scene.
const double kNearBudgetMs = 4.0;
// The same when the camera goes from far to z = 1 at once: the land there is wanted in the first frame.
const double kNearJumpBudgetMs = 20.0;
// The supply routes and the respawn timers are read again this often while they show.
const DWORD kMarksEveryMs = 200;
// The routes of what is selected are read again this often.
const DWORD kUnitRoutesEveryMs = 100;
const DWORD kReportEveryMs = 10000;
// The game's mouse messages (CDesktop::HandleMessage 00633d80, CSelectionManager::OnMessage 005ea4e0): 0x101 a move; 0x111 / 0x112 the
// left button down / up (0x113 a double click), 0x121 / 0x122 / 0x123 the right one's, 0x131 / 0x132 the middle one's.
const int kMouseMove = 0x101;
// The selection manager (CSelectionManager::OnMessage 005ea4e0): +0x54 set while its box is open (BeginBoxSelect to EndBoxSelect).
// +0x4c set while the interface is hidden (SetInterfaceHidden 005e31e0).
const ptrdiff_t kManagerBoxOpen = 0x54, kManagerHidden = 0x4c;
// The game leaves the scoreboard this far over the minimap.
const int kScoreboardGap = 4;

bool MouseMessage(int msg) { return msg == kMouseMove || (msg >= 0x110 && msg < 0x140); }
bool PressMessage(int msg) { return msg >= 0x110 && msg < 0x140 && ((msg & 0xf) == 1 || (msg & 0xf) == 3); }
bool ReleaseMessage(int msg) { return msg >= 0x110 && msg < 0x140 && (msg & 0xf) == 2; }
bool ButtonsDown() { return ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000) != 0; }

// The code of this file runs: a draw from the match's shared random generator then is counted.
thread_local int t_ours = 0;
thread_local int t_scroll = 0;
std::atomic<int> g_randomDraws{0};
struct Ours {
	Ours() { ++t_ours; }
	~Ours() { --t_ours; }
};
std::atomic<DWORD> g_thread{0};

void NoteThread(const char *where)
{
	const DWORD id = GetCurrentThreadId();
	DWORD first = 0;
	if (g_thread.compare_exchange_strong(first, id) || first == id) return;
	static std::atomic<bool> warned{false};
	if (!warned.exchange(true)) LogW("game", "zoom: %s come on thread %lu, not on %lu as the rest", where, id, first);
}

double MsSince(int64_t then, int64_t now)
{
	static const int64_t f = [] {
		LARGE_INTEGER q;
		QueryPerformanceFrequency(&q);
		return q.QuadPart > 0 ? q.QuadPart : 1;
	}();
	return 1000.0 * static_cast<double>(now - then) / static_cast<double>(f);
}

// The map view, the game's view and the map's bounds, exclusive.
struct Rects {
	RECT map, view, bounds;
};

bool ReadRectsRaw(Rects &r)
{
	__try {
		const char *window = *reinterpret_cast<const char **>(addr::kMapView);
		const char *visible = *reinterpret_cast<const char **>(addr::kVisibleMgr);
		if (!window || !visible || !(Field<unsigned>(window, kWindowFlags) & 2)) return false;
		const short *m = reinterpret_cast<const short *>(window + kWindowRect);
		const int *v = reinterpret_cast<const int *>(visible + kViewRect);
		const int *b = reinterpret_cast<const int *>(visible + kMapBounds);
		r.map = {m[0], m[1], m[2] + 1, m[3] + 1};
		r.view = {v[0], v[1], v[2] + 1, v[3] + 1};
		r.bounds = {b[0], b[1], b[2] + 1, b[3] + 1};
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool ReadRects(Rects &r)
{
	if (!ReadRectsRaw(r)) return false;
	const int mw = r.map.right - r.map.left, mh = r.map.bottom - r.map.top;
	const bool ok = mw > 16 && mh > 16 && r.view.right - r.view.left == mw && r.view.bottom - r.view.top == mh && r.bounds.right - r.bounds.left > mw / 2 &&
		r.bounds.bottom - r.bounds.top > mh / 2;
	if (!ok) {
		static int logged = 0;
		if (logged++ < 4) {
			LogW("game", "zoom: the map view (%ld,%ld-%ld,%ld) and the game's view (%ld,%ld-%ld,%ld, bounds %ld,%ld-%ld,%ld) do not match; no camera",
				r.map.left, r.map.top, r.map.right, r.map.bottom, r.view.left, r.view.top, r.view.right, r.view.bottom, r.bounds.left, r.bounds.top,
				r.bounds.right, r.bounds.bottom);
		}
	}
	return ok;
}

void *Game() { return *reinterpret_cast<void **>(addr::kGame); }
void *GameMap() { return *reinterpret_cast<void **>(addr::kMap); }
bool ViewLocked() { return *reinterpret_cast<const int *>(addr::kViewLocked) != 0; }

// The game's view follows an object of its own (CVXMapView::Render centres on it every frame): the game moves it, not the cursor.
bool ViewFollowsObject()
{
	__try {
		const unsigned short handle = *reinterpret_cast<const unsigned short *>(addr::kViewFollowHandle);
		return handle != 0xffff && reinterpret_cast<void *const *>(addr::kHandleTable)[handle] != nullptr;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool Eligible(const char *&why)
{
	why = nullptr;
	if (!ControlsLiveMap()) why = "the game's own strategic map";
	else if (!WorldCamPresenterReady()) why = "no Direct3D presenter";
	else if (!WorldHooksReady()) why = "the game's world cannot be silenced";
	else if (!Game() || !GameMap()) why = "no match";
	else if (LoadCurtainUp()) why = "loading";
	return !why;
}

int WheelSteps(int &rest, int delta)
{
	if ((rest > 0 && delta < 0) || (rest < 0 && delta > 0)) rest = 0;
	rest += delta;
	const int steps = rest / WHEEL_DELTA;
	rest -= steps * WHEEL_DELTA;
	return steps;
}

// The camera, and what it was started with.
struct Camera {
	bool on = false;
	void *gameMap = nullptr;
	RECT map = {}, bounds = {};
	float zMin = 1;
	// The classic way of playing (WorldCamStart's stretch): where it was before the whole map, to go back there.
	bool classic = false;
	float backX = 0, backY = 0;
	// The z the camera was at when it was sent out to the whole map (WorldZoomTakeBigMap): it comes back to it.
	float backZ = 1;
	// The game's view as last seen (after our own CenterOn too): a change is the game's.
	RECT lastView = {};
	// The camera glides to a place the game asked for: the game's view does not follow it meanwhile.
	bool external = false;
	int64_t followAt = 0;
	// The last CenterOn asked and the view it gave: not asked again while nothing changes.
	int askX = 0, askY = 0;
	RECT askView = {};
	int wheelRest = 0;
	bool drag = false, dragMoved = false;
	int64_t wheelAt = 0, pressedAt = 0;
	// The world point the game was last given with a mouse message; the game's view still has to come to it (it moved too recently).
	float seenX = 0, seenY = 0;
	bool seen = false, pointerWaits = false;
	// That point came from the minimap: nothing is under the mouse, only land.
	bool onMinimap = false;
	int64_t postedAt = 0;
	// What was drawn under it then, when that was looked at last, and one the game made no visual of with its view there.
	const char *under = nullptr, *noVisual = nullptr;
	int64_t pickedAt = 0;
	// What the cursor was last worked out with (RefreshCursor), and when.
	const char *cursorUnder = nullptr, *cursorNoVisual = nullptr;
	uint64_t cursorState = 0;
	float cursorX = 0, cursorY = 0;
	int64_t cursorAt = 0;
	// Moves posted that the map view has not seen come back (the mouse is held by another window of the game): a few, then no more until
	// the mouse's own comes.
	int unseenPosts = 0;
	int dragX = 0, dragY = 0;
	// Where the mouse was with its last message, and when it last moved.
	int mouseX = 0, mouseY = 0;
	int64_t mouseAt = 0, startedAt = 0;
};
Camera g_cam;

// The minimap: its place in the map view, the drag that moves the camera, the one that moves it (and where it was taken), the buttons that
// went down out of it (a box, a turn of the troops: it is the land under it while they are held) and where it was when the scoreboard was
// last placed.
struct Minimap {
	MinimapPlace at;
	bool drag = false, move = false;
	int grabX = 0, grabY = 0;
	WPARAM outside = 0;
	MinimapBox placed;
	bool Held() const { return drag || move; }
};
Minimap g_mini;
// The middle button went down on the camera: its release is the camera's too, however the drag ended, or the game would open its big map.
bool g_middleOurs = false;

std::atomic<int64_t> g_drawnAt{0};
std::mutex g_latestLock;
std::shared_ptr<const WorldFrame> g_latest;
// The last scenes, the newest at the end, and when each is shown.
std::deque<std::shared_ptr<const WorldScene>> g_scenes;
Playout g_playout;
const size_t kScenesKept = 12;
std::shared_ptr<const WorldScene> g_lastScene;
uint64_t g_frameSerial = 0;
int64_t g_capturedAt = 0;
// What reading a scene takes lately.
double g_captureMs = 0;
uint64_t g_updates = 0, g_capturedUpdates = 0;
int64_t g_steppedAt = 0;
std::vector<WorldNearRef> g_nearRefs;
WorldNearShow g_nearShow;
// The land the camera shows at 1:1 is all there (or the camera is further out): the game's world may be silenced. Once it is, it stays
// so while the presenter draws.
bool g_landReady = false;
// The supply routes and the respawn timers read last.
std::vector<SupplyRoute> g_routes;
std::vector<WorldTimer> g_timers;
DWORD g_marksAt = 0;
bool g_marksFailed = false;
// Alt went down and nothing else since.
bool g_altAlone = false;
// The caves linked now (under the cursor, or selected).
std::vector<SupplyRoute> g_caves;
bool g_cavesFailed = false;
// Where what is selected is going, as read last.
std::shared_ptr<const std::vector<UnitRoute>> g_unitRoutes;
DWORD g_unitRoutesAt = 0;
bool g_unitRoutesFailed = false;

void ReadTimers(std::vector<WorldTimer> &timers)
{
	timers.clear();
	const unsigned clock = RespawnClock();
	for (const RespawnMark &m : RespawnMarks()) {
		const unsigned left = m.stocked ? 0 : RespawnSecondsUntil(m.due, clock);
		if (!left) continue;
		int x = 0, y = 0;
		MapProject(GameMap(), m.x, m.y, x, y);
		char text[16];
		RespawnTimeText(left, m.approximate, text);
		timers.push_back({static_cast<float>(x), static_cast<float>(y), text});
	}
}

bool ReadMarks(std::vector<SupplyRoute> *routes, std::vector<WorldTimer> *timers)
{
	__try {
		WithPovFog([routes] { ReadSupplyRoutes(*routes); });
		ReadTimers(*timers);
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

void RefreshMarks()
{
	const DWORD now = GetTickCount();
	if (g_marksFailed || (g_marksAt && now - g_marksAt < kMarksEveryMs)) return;
	g_marksAt = now;
	if (ReadMarks(&g_routes, &g_timers)) return;
	g_routes.clear();
	g_timers.clear();
	g_marksFailed = true;
	LogE("game", "zoom: ERROR reading the supply routes and the respawn timers; they are not drawn any more");
}

bool ReadUnitRoutesSafely(std::vector<UnitRoute> *routes)
{
	__try {
		WithPovFog([routes] { ReadUnitRoutes(*routes); });
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

void RefreshUnitRoutes()
{
	const DWORD now = GetTickCount();
	if (g_unitRoutesFailed || (g_unitRoutesAt && now - g_unitRoutesAt < kUnitRoutesEveryMs)) return;
	g_unitRoutesAt = now;
	g_unitRoutes.reset();
	if (GetConfig().unitRoutes == kUnitRoutesNone) return;
	std::vector<UnitRoute> routes;
	if (!ReadUnitRoutesSafely(&routes)) {
		g_unitRoutesFailed = true;
		LogE("game", "zoom: ERROR reading where the selected units go; their routes are not drawn any more");
		return;
	}
	if (!routes.empty()) g_unitRoutes = std::make_shared<const std::vector<UnitRoute>>(std::move(routes));
}

bool g_matchSeen = false;
// The map what is kept of the match was read from.
const void *g_seenMap = nullptr;
// The game made its view of the match again: the camera goes on from here.
struct Resume {
	bool viewAgain = false, camera = false;
	float cx = 0, cy = 0, z = 1;
	float backX = 0, backY = 0, backZ = 1;
};
Resume g_resume;
// The next match is this one, loaded again (WorldZoomKeepOver).
bool g_keepOver = false;
std::atomic<uint64_t> g_matchSerial{0};
// The graphics card lost what it was given (WorldZoomCardLost).
std::atomic<bool> g_cardLost{false};

struct Timing {
	int centers = 0, captures = 0, failed = 0;
	int64_t centerTicks = 0, centerWorst = 0, captureTicks = 0, captureWorst = 0;
	DWORD since = 0;
	int late = 0;
	double gapWorst = 0;
	int picks = 0, brought = 0, inVain = 0;
	int64_t pickTicks = 0, pickWorst = 0;
};
Timing g_timing;

void Report()
{
	Timing &t = g_timing;
	const DWORD now = GetTickCount();
	if (!t.since) t.since = now;
	if (now - t.since < kReportEveryMs) return;
	const auto ms = [](int64_t ticks) { return MsSince(0, ticks); };
	double behind = 0;
	{
		std::lock_guard<std::mutex> lock(g_latestLock);
		behind = g_playout.DelayMs();
	}
	LogD("game", "zoom: in %.1f s, %d scenes (%.2f ms on average, %.2f ms at most, %d not read; %d came over %.0f ms after the one before, %.0f ms at most; shown %.0f ms late), %d CenterOn of the game's view (%.2f ms on average, "
		"%.2f ms at most, %d for what was under the mouse, %d in vain), %d looks for that (%.3f ms on average, %.3f ms at most), %d draws of the shared random generator",
		(now - t.since) / 1000.0, t.captures, t.captures ? ms(t.captureTicks) / t.captures : 0.0, ms(t.captureWorst), t.failed, t.late, kSceneLateMs, t.gapWorst, behind, t.centers,
		t.centers ? ms(t.centerTicks) / t.centers : 0.0, ms(t.centerWorst), t.brought, t.inVain, t.picks, t.picks ? ms(t.pickTicks) / t.picks : 0.0,
		ms(t.pickWorst), g_randomDraws.load());
	t = Timing();
	t.since = now;
}

void Publish(std::shared_ptr<const WorldFrame> frame)
{
	std::lock_guard<std::mutex> lock(g_latestLock);
	g_latest = std::move(frame);
	if (!g_latest || !g_latest->scene) {
		g_scenes.clear();
		g_playout.Clear();
		return;
	}
	const std::shared_ptr<const WorldScene> &scene = g_latest->scene;
	if (!g_scenes.empty() && g_scenes.back() == scene) return;
	if (!g_scenes.empty() && (scene->tick < g_scenes.back()->tick || scene->epoch != g_scenes.back()->epoch)) {
		g_scenes.clear();
		g_playout.Clear();
	}
	g_scenes.push_back(scene);
	if (g_scenes.size() > kScenesKept) g_scenes.pop_front();
	g_playout.Add(MsSince(0, scene->at), scene->tick);
}

// The game's view moved to (x, y) through its own CenterOn. False when it could not be.
bool CenterOn(int x, int y)
{
	void *view = *reinterpret_cast<void **>(addr::kVisibleMgr);
	if (!view) return false;
	int pos[2] = {x, y};
	const int64_t t0 = WorldCamNow();
	bool ok = true;
	__try {
		reinterpret_cast<CenterOn_t>(addr::kCenterOn)(view, nullptr, pos, nullptr);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		ok = false;
	}
	const int64_t ticks = WorldCamNow() - t0;
	g_timing.centers++;
	g_timing.centerTicks += ticks;
	g_timing.centerWorst = std::max(g_timing.centerWorst, ticks);
	if (!ok) LogE("game", "zoom: CenterOn(%d, %d) faulted", x, y);
	return ok;
}

// The game's view to the camera's place.
void MoveView(float x, float y, int64_t now)
{
	const int ax = static_cast<int>(std::lround(x)), ay = static_cast<int>(std::lround(y));
	Rects r;
	if (ax == g_cam.askX && ay == g_cam.askY && ReadRectsRaw(r) && EqualRect(&r.view, &g_cam.askView)) return;
	g_cam.followAt = now;
	if (!CenterOn(ax, ay) || !ReadRectsRaw(r)) return;
	g_cam.askX = ax;
	g_cam.askY = ay;
	g_cam.askView = r.view;
	g_cam.lastView = r.view;
}

float ZMin(const Rects &r)
{
	const float mw = static_cast<float>(r.map.right - r.map.left), mh = static_cast<float>(r.map.bottom - r.map.top);
	const float bw = static_cast<float>(r.bounds.right - r.bounds.left), bh = static_cast<float>(r.bounds.bottom - r.bounds.top);
	const float bounds[4] = {0, 0, bw, bh};
	if (g_cam.classic) return WorldCamMapZoom(mw, mh, bounds);
	return std::min(1.0f, 0.9f * std::min(mw / bw, mh / bh));
}

// The camera going to z shows the whole map.
bool Whole(float z) { return g_cam.classic ? WorldCamWholeMap(z, g_cam.zMin) : z <= g_cam.zMin * 1.01f; }

// The minimap is of the modern way of playing.
bool MinimapOn() { return !g_cam.classic && GetConfig().minimap; }

void BoundsOf(const Rects &r, float out[4])
{
	out[0] = static_cast<float>(r.bounds.left);
	out[1] = static_cast<float>(r.bounds.top);
	out[2] = static_cast<float>(r.bounds.right);
	out[3] = static_cast<float>(r.bounds.bottom);
}

void Capture(bool now, float toZ = 0);

MinimapBox BoxOf(const RECT &b) { return {b.left, b.top, b.right, b.bottom}; }

MinimapPlace PlaceOf(const RECT &map, const RECT &bounds)
{
	const Config &c = GetConfig();
	return PlaceMinimap(BoxOf(map), BoxOf(bounds), c.minimapSize, {c.minimapX, c.minimapY});
}

// Whether it shows with the camera at `z`: not over the whole map, which it would only repeat, nor while a script or a spectator hides the
// interface.
bool MinimapShows(float z)
{
	if (!g_cam.on || !g_mini.at.on || !MinimapOn() || ViewLocked() || Whole(z)) return false;
	const char *manager = *reinterpret_cast<const char **>(addr::kSelectionManager);
	return manager && !Field<int>(manager, kManagerHidden);
}

bool OverMinimap(int x, int y)
{
	return g_mini.at.outer.Has(x, y) && !g_mini.outside && WorldSilenceOn() && MinimapShows(WorldCamTarget()) && GameMapWindowAt(x, y) && !GameDialogOpen();
}

bool Start()
{
	Rects r;
	if (!ReadRects(r)) return false;
	const float mw = static_cast<float>(r.map.right - r.map.left), mh = static_cast<float>(r.map.bottom - r.map.top);
	const float mcx = (r.map.left + r.map.right) * 0.5f, mcy = (r.map.top + r.map.bottom) * 0.5f;
	const float cx = (r.view.left + r.view.right) * 0.5f, cy = (r.view.top + r.view.bottom) * 0.5f;
	float bounds[4];
	BoundsOf(r, bounds);
	g_cam = Camera();
	g_landReady = false;
	g_nearShow = WorldNearShow();
	g_cam.on = true;
	g_cam.classic = !ControlsModern();
	g_cam.gameMap = GameMap();
	g_cam.map = r.map;
	g_cam.bounds = r.bounds;
	g_cam.zMin = ZMin(r);
	g_mini = Minimap();
	g_mini.at = PlaceOf(r.map, r.bounds);
	g_cam.lastView = r.view;
	g_cam.startedAt = WorldCamNow();
	g_cam.backX = cx;
	g_cam.backY = cy;
	WorldCamStart(mcx, mcy, mw, mh, cx, cy, g_cam.zMin, kZMax, bounds, WorldCamNow(), g_cam.classic);
	if (g_resume.camera) {
		WorldCamRestore(g_resume.cx, g_resume.cy, g_resume.z, WorldCamNow());
		g_cam.backX = g_resume.backX;
		g_cam.backY = g_resume.backY;
		g_cam.backZ = g_resume.backZ;
	}
	g_resume.camera = false;
	const WorldCamSample s = WorldCamAt(WorldCamNow());
	LogI("game", "zoom: camera on at z %.3f, centre %.0f,%.0f (map view %ld,%ld-%ld,%ld, bounds %ld,%ld-%ld,%ld, z from %.3f to %.0f)", s.z, s.cx, s.cy, r.map.left,
		r.map.top, r.map.right, r.map.bottom, r.bounds.left, r.bounds.top, r.bounds.right, r.bounds.bottom, g_cam.zMin, kZMax);
	Capture(true);
	return true;
}

void Stop(const char *why)
{
	if (!g_cam.on) return;
	const WorldCamSample s = WorldCamAt(WorldCamNow());
	LogI("game", "zoom: camera off (%s) at z %.3f, centre %.0f,%.0f, %d draws of the shared random generator", why, s.z, s.cx, s.cy, g_randomDraws.load());
	WorldCamStop();
	g_cam = Camera();
	g_mini = Minimap();
	WorldSilenceSet(false);
	Publish(nullptr);
	g_lastScene.reset();
}

// The camera of the view to come starts where this one is.
void KeepCamera()
{
	if (!g_cam.on) return;
	const WorldCamSample s = WorldCamAt(WorldCamNow());
	g_resume.camera = true;
	g_resume.cx = s.cx;
	g_resume.cy = s.cy;
	// The whole map may have another z in the view to come.
	g_resume.z = g_cam.classic && Whole(WorldCamTarget()) ? 0 : WorldCamTarget();
	g_resume.backX = g_cam.backX;
	g_resume.backY = g_cam.backY;
	g_resume.backZ = g_cam.backZ;
}

// What is known of the match is dropped when it ends or another one loads.
void ForgetMatch(const char *why)
{
	Stop(why);
	g_seenMap = nullptr;
	if (g_keepOver) WorldTerrainLetGo();
	else {
		g_resume = Resume();
		WorldTerrainForget();
	}
	WorldFogForget();
	g_routes.clear();
	SupplyRoutesForget();
	g_timers.clear();
	g_marksAt = 0;
	g_unitRoutes.reset();
	ClassicRoutesForget();
	g_unitRoutesAt = 0;
	g_caves.clear();
	WorldObjectsForget();
	g_lastScene.reset();
	if (g_matchSeen) {
		g_matchSeen = false;
		++g_matchSerial;
	}
}

bool CursorOverMap(int &x, int &y);

// The game's view and the camera, one behind the other: a move of the game's own that is not a CenterOn (WorldZoomNoteCenterOn takes those)
// moves the camera as much, or to it when it is far; else the game's view is brought to the camera when it shows what the game's view does not (below z = 1 only while the cursor is not over
// the map view: there the view follows the cursor, BringViewToPointer).
void Follow(int64_t now)
{
	Rects r;
	if (!ReadRects(r)) {
		Stop("the map view is gone");
		return;
	}
	if (!EqualRect(&r.map, &g_cam.map) || !EqualRect(&r.bounds, &g_cam.bounds)) {
		float bounds[4];
		BoundsOf(r, bounds);
		g_cam.map = r.map;
		g_cam.bounds = r.bounds;
		g_cam.zMin = ZMin(r);
		g_mini.at = PlaceOf(r.map, r.bounds);
		WorldCamSetFrame((r.map.left + r.map.right) * 0.5f, (r.map.top + r.map.bottom) * 0.5f, static_cast<float>(r.map.right - r.map.left),
			static_cast<float>(r.map.bottom - r.map.top), g_cam.zMin, bounds, now);
		LogI("game", "zoom: the map view is now %ld,%ld-%ld,%ld (bounds %ld,%ld-%ld,%ld)", r.map.left, r.map.top, r.map.right, r.map.bottom, r.bounds.left,
			r.bounds.top, r.bounds.right, r.bounds.bottom);
	}
	const float vw = static_cast<float>(r.view.right - r.view.left), vh = static_cast<float>(r.view.bottom - r.view.top);
	const float vcx = (r.view.left + r.view.right) * 0.5f, vcy = (r.view.top + r.view.bottom) * 0.5f;
	if (!EqualRect(&r.view, &g_cam.lastView)) {
		const float dx = vcx - (g_cam.lastView.left + g_cam.lastView.right) * 0.5f, dy = vcy - (g_cam.lastView.top + g_cam.lastView.bottom) * 0.5f;
		g_cam.lastView = r.view;
		if (std::fabs(dx) < vw / 2 && std::fabs(dy) < vh / 2) {
			WorldCamPan(dx, dy, now);
		}
		else {
			WorldCamGlideTo(vcx, vcy, now);
			g_cam.external = true;
		}
		return;
	}
	if (ViewLocked() || ViewFollowsObject()) return;
	if (g_cam.external && !WorldCamSettled(now)) return;
	g_cam.external = false;
	const WorldCamSample s = WorldCamAt(now);
	bool need = false;
	if (!s.stretched && s.z >= 0.999f) {
		const float hw = 0.5f * s.mw / s.z, hh = 0.5f * s.mh / s.z;
		need = s.cx - hw < r.view.left - kFollowSlack || s.cx + hw > r.view.right + kFollowSlack || s.cy - hh < r.view.top - kFollowSlack ||
			s.cy + hh > r.view.bottom + kFollowSlack;
	}
	else {
		int x = 0, y = 0;
		need = !CursorOverMap(x, y) && (std::fabs(s.cx - vcx) > vw / 4 || std::fabs(s.cy - vcy) > vh / 4) &&
			MsSince(g_cam.followAt, now) >= kFollowFarEveryMs;
	}
	// Dragged over the minimap the camera goes far with each move, and the game's view takes its time to come.
	if (g_mini.drag && MsSince(g_cam.followAt, now) < kFollowFarEveryMs) need = false;
	if (need) MoveView(s.cx, s.cy, now);
}

// The centre the game's view needs to show (wx, wy): the point, or as near it as the map's bounds let the view go (as the game's own
// SetViewRect keeps the view in them), so a point by the edge does not move the view again and again.
void ViewCentreFor(const Rects &r, float wx, float wy, float &cx, float &cy)
{
	const auto axis = [](float p, float lo, float hi, float half) {
		const float a = lo + half, b = hi - half;
		return a > b ? (lo + hi) * 0.5f : std::min(std::max(p, a), b);
	};
	cx = axis(wx, static_cast<float>(r.bounds.left), static_cast<float>(r.bounds.right), (r.view.right - r.view.left) * 0.5f);
	cy = axis(wy, static_cast<float>(r.bounds.top), static_cast<float>(r.bounds.bottom), (r.view.bottom - r.view.top) * 0.5f);
}

char *PickAt(float wx, float wy, float z)
{
	const int64_t t0 = WorldCamNow();
	char *object = WorldObjectsPick(wx, wy, z);
	const int64_t ticks = WorldCamNow() - t0;
	g_timing.picks++;
	g_timing.pickTicks += ticks;
	g_timing.pickWorst = std::max(g_timing.pickWorst, ticks);
	return object;
}

// What is drawn under the mouse has no visual while the game's view is elsewhere: the view goes there at once, once for each such object,
// so the game takes the very object (its cursor, its hint, its order). True when it went.
bool BringViewToObject(const WorldCamSample &s, float wx, float wy, int64_t now, Rects &r)
{
	const char *object = g_cam.under;
	if (!object || object == g_cam.noVisual || (!s.stretched && s.z >= 0.999f) || Field<const void *>(object, kObjVisual)) return false;
	float cx = 0, cy = 0;
	ViewCentreFor(r, wx, wy, cx, cy);
	MoveView(cx, cy, now);
	ReadRectsRaw(r);
	g_cam.pointerWaits = false;
	g_cam.noVisual = Field<const void *>(object, kObjVisual) ? nullptr : object;
	g_timing.brought++;
	if (g_cam.noVisual) g_timing.inVain++;
	return true;
}

// The game's view brought where the game takes the mouse at (wx, wy) as it is: its hover and cursor, its press, its box, its drag. Past
// z = 1 the camera's footprint lies in the game's view (Follow), so only a lag of it leaves the point out (a box held while the camera
// scrolls), and the view goes back to the camera. Below, the view follows the point; with `exact` (a press, a release, a button held) it
// moves at once when the point is out of it, and not while it is in; else it waits until the mouse is still (PostPointerMove posts a move
// then).
void BringViewToPointer(const WorldCamSample &s, float wx, float wy, bool exact, int64_t now, Rects &r)
{
	g_cam.pointerWaits = false;
	const bool outside = wx < r.view.left || wx >= r.view.right || wy < r.view.top || wy >= r.view.bottom;
	float cx = 0, cy = 0;
	if (!s.stretched && s.z >= 0.999f) {
		if (!outside) return;
		ViewCentreFor(r, s.cx, s.cy, cx, cy);
	}
	else {
		ViewCentreFor(r, wx, wy, cx, cy);
		const float vw = static_cast<float>(r.view.right - r.view.left), vh = static_cast<float>(r.view.bottom - r.view.top);
		const float vcx = (r.view.left + r.view.right) * 0.5f, vcy = (r.view.top + r.view.bottom) * 0.5f;
		if ((exact && !outside) || (std::fabs(cx - vcx) <= vw * kPointerOff && std::fabs(cy - vcy) <= vh * kPointerOff)) return;
		const double since = MsSince(g_cam.followAt, now);
		if (!exact && (MsSince(g_cam.mouseAt, now) < kPointerStillMs || since < kPointerStillMs)) {
			g_cam.pointerWaits = true;
			return;
		}
	}
	MoveView(cx, cy, now);
	ReadRectsRaw(r);
}

// The camera moved under a still cursor (the wheel, a scroll, a glide), or the game's view still has to come to it: the game is given a
// move of the mouse where it is, through the window as the mouse's own, so what it shows under the cursor is of the world point there.
void PostPointerMove(int64_t now)
{
	int x = 0, y = 0, cx = 0, cy = 0;
	if (ViewLocked() || g_cam.drag || !CursorOverMap(x, y)) return;
	if (g_cam.unseenPosts >= 3 || (g_cam.postedAt && MsSince(g_cam.postedAt, now) < kPointerPostEveryMs)) return;
	const WorldCamSample s = WorldCamAt(now);
	float wx = 0, wy = 0;
	WorldCamToWorld(s, static_cast<float>(x), static_cast<float>(y), wx, wy);
	bool moved = !g_cam.seen || std::fabs(wx - g_cam.seenX) >= 0.5f || std::fabs(wy - g_cam.seenY) >= 0.5f;
	if (!moved && WorldSilenceOn() && MsSince(g_cam.pickedAt, now) >= kPointerPickEveryMs) {
		g_cam.pickedAt = now;
		const char *under = PickAt(wx, wy, s.z);
		// Or its visual came later than the view.
		moved = under != g_cam.under || (under && under == g_cam.noVisual && Field<const void *>(under, kObjVisual));
		if (moved) g_cam.noVisual = nullptr;
	}
	const bool waits = g_cam.pointerWaits && MsSince(g_cam.mouseAt, now) >= kPointerStillMs && MsSince(g_cam.followAt, now) >= kPointerStillMs;
	if (!moved && !waits) return;
	HWND hwnd = DisplayGameWindow();
	if (!hwnd || !DisplayGameCursorClient(cx, cy)) return;
	WPARAM keys = 0;
	if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) keys |= MK_LBUTTON;
	if (GetAsyncKeyState(VK_RBUTTON) & 0x8000) keys |= MK_RBUTTON;
	if (GetAsyncKeyState(VK_SHIFT) & 0x8000) keys |= MK_SHIFT;
	if (GetAsyncKeyState(VK_CONTROL) & 0x8000) keys |= MK_CONTROL;
	if (!PostMessageA(hwnd, WM_MOUSEMOVE, keys, MAKELPARAM(cx, cy))) return;
	g_cam.postedAt = now;
	g_cam.unseenPosts++;
}

// The cursor, at once when what is under the mouse, the selection or the order that waits changes: the game's own looks are 400 ms apart.
// Not with a button down: a box, a turn of the troops or an item that is dragged has its own.
void RefreshCursor(int64_t now)
{
	int x = 0, y = 0;
	if (!g_cam.seen || g_cam.drag || !WorldSilenceOn() || ButtonsDown() || !CursorOverMap(x, y)) return;
	const uint64_t state = MapCursorState();
	const bool changed = g_cam.under != g_cam.cursorUnder || g_cam.noVisual != g_cam.cursorNoVisual || state != g_cam.cursorState;
	const bool moved = g_cam.seenX != g_cam.cursorX || g_cam.seenY != g_cam.cursorY;
	if (!changed && !(moved && MsSince(g_cam.cursorAt, now) >= kCursorMovedEveryMs)) return;
	g_cam.cursorUnder = g_cam.under;
	g_cam.cursorNoVisual = g_cam.noVisual;
	g_cam.cursorState = state;
	g_cam.cursorX = g_cam.seenX;
	g_cam.cursorY = g_cam.seenY;
	g_cam.cursorAt = now;
	MapCursorRefresh(MsSince(g_cam.mouseAt, now) >= kPointerStillMs);
}

// With the game's own strategic map: the routes of what is selected go on the game's own picture (game/routedots.h) and its strategic map. Until
// what the player has explored is read there are none, as they would tell what is in the black.
void StepClassic()
{
	if (!Game() || !GameMap()) return;
	if (ControlsLiveMap()) {
		ClassicRoutesSet(nullptr);
		return;
	}
	Rects r;
	const int64_t now = WorldCamNow();
	if ((!g_steppedAt || MsSince(g_steppedAt, now) >= kStepEveryMs) && ReadRectsRaw(r)) {
		g_steppedAt = now;
		g_matchSeen = true;
		g_seenMap = GameMap();
		perf::SpanTimer span(perf::kSpanFog);
		const int bounds[4] = {r.bounds.left, r.bounds.top, r.bounds.right, r.bounds.bottom};
		WorldFogStep(bounds, ClassicRoutes() != nullptr);
	}
	if (WorldFogShaded() && !WorldFogExplored()) {
		ClassicRoutesSet(nullptr);
		return;
	}
	RefreshUnitRoutes();
	ClassicRoutesSet(g_unitRoutes);
}

// The background work of the world: its land, what the player has explored and the decor, from the start of the match, near the camera
// first.
void StepBackground(double landMs)
{
	if (!ControlsLiveMap() || !WorldCamPresenterReady() || !Game() || !GameMap()) return;
	const int64_t now = WorldCamNow();
	if (g_steppedAt && MsSince(g_steppedAt, now) < kStepEveryMs) return;
	g_steppedAt = now;
	Rects r;
	if (!ReadRectsRaw(r)) return;
	g_matchSeen = true;
	g_seenMap = GameMap();
	float cx = (r.view.left + r.view.right) * 0.5f, cy = (r.view.top + r.view.bottom) * 0.5f;
	if (g_cam.on) {
		const WorldCamSample s = WorldCamAt(now);
		cx = s.cx;
		cy = s.cy;
	}
	const int bounds[4] = {r.bounds.left, r.bounds.top, r.bounds.right, r.bounds.bottom};
	{
		perf::SpanTimer span(perf::kSpanLand);
		WorldTerrainStep(bounds, cx, cy, landMs);
	}
	{
		perf::SpanTimer span(perf::kSpanFog);
		WorldFogStep(bounds, g_cam.on);
	}
	perf::SpanTimer span(perf::kSpanObjects);
	WorldObjectsStep();
}

// The scene the camera may show before the next one: what it shows now, or at the z it glides to if that is further out, and half as
// much again around it; and the land at 1:1 of what it shows when z is near 1 or past it. With `now` (the camera was moved by hand) even
// without an update of the match, but never more often than kSceneEveryMs.
//
// With `toZ` the camera is about to be put at that z: the scene is read for it at once.
bool ReadCavesSafely(std::vector<SupplyRoute> *links, bool pointed, float px, float py, float reach)
{
	__try {
		WithPovFog([=] { ReadCaveLinks(*links, pointed, px, py, reach); });
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// The caves linked, again: true when they are others than before.
bool RefreshCaves()
{
	if (g_cavesFailed) return false;
	const WorldCamSample s = WorldCamAt(WorldCamNow());
	int x = 0, y = 0;
	float px = 0, py = 0;
	const bool over = CursorOverMap(x, y);
	if (over) WorldCamToWorld(s, static_cast<float>(x), static_cast<float>(y), px, py);
	std::vector<SupplyRoute> links;
	if (!ReadCavesSafely(&links, over, px, py, kCaveReach / std::max(s.z, 0.01f))) {
		g_cavesFailed = true;
		g_caves.clear();
		LogE("game", "zoom: ERROR reading the caves; the way between them is not drawn any more");
		return true;
	}
	const bool same = std::equal(links.begin(), links.end(), g_caves.begin(), g_caves.end(),
		[](const SupplyRoute &a, const SupplyRoute &b) { return a.ax == b.ax && a.ay == b.ay && a.bx == b.bx && a.by == b.by; });
	g_caves = std::move(links);
	return !same;
}

void Capture(bool now, float toZ)
{
	perf::SpanTimer span(perf::kSpanScene);
	if (!g_cam.on) return;
	const int64_t t0 = WorldCamNow();
	const double every = std::clamp(kSceneShare * g_captureMs, kSceneEveryMs, kSceneAtLeastMs);
	if (toZ <= 0 && ((!now && g_capturedUpdates == g_updates) || (g_capturedAt && MsSince(g_capturedAt, t0) < every))) return;
	const WorldCamSample s = WorldCamAt(t0);
	const float target = toZ > 0 ? toZ : WorldCamTarget();
	const float z = std::max(0.01f, std::min(s.z, target));
	const float hw = 0.75f * s.mw / z, hh = 0.75f * s.mh / z;
	float view[4] = {s.cx - hw, s.cy - hh, s.cx + hw, s.cy + hh};
	const bool whole = Whole(target);
	// How far it is for what shows from afar only (WorldCamSample::Far).
	const float marksZ = g_cam.classic && whole ? std::min(z, 0.25f) : z;
	if (toZ > 0 && whole) {
		view[0] = static_cast<float>(g_cam.bounds.left);
		view[1] = static_cast<float>(g_cam.bounds.top);
		view[2] = static_cast<float>(g_cam.bounds.right);
		view[3] = static_cast<float>(g_cam.bounds.bottom);
	}
	const bool minimap = MinimapShows(target);
	std::shared_ptr<const WorldScene> scene;
	try {
		scene = WorldObjectsCapture(view, marksZ < kWorldZonesFromZ && GetConfig().ownerOutlines, minimap);
	}
	catch (const std::bad_alloc &) {
		static int logged = 0;
		if (logged++ < 4) LogE("game", "zoom: no memory for the objects");
	}
	if (scene) g_lastScene = scene;
	else g_timing.failed++;
	std::shared_ptr<WorldFrame> frame;
	try {
		frame = std::make_shared<WorldFrame>();
	}
	catch (const std::bad_alloc &) {
		return;
	}
	frame->serial = ++g_frameSerial;
	frame->map = g_cam.map;
	// The classic map has no line round it: it fills the view, as the original did.
	if (!g_cam.classic) frame->bounds = g_cam.bounds;
	frame->scene = g_lastScene;
	frame->water = WorldTerrainWaterNow();
	frame->fogShaded = WorldFogShaded();
	if (minimap) {
		frame->minimap = g_mini.at;
		RefreshMarks();
		if (GetConfig().minimapRoutes) std::copy_if(g_routes.begin(), g_routes.end(), std::back_inserter(frame->minimapRoutes), [](const SupplyRoute &r) { return r.own && r.flows; });
	}
	if (marksZ < kWorldMarksFromZ) {
		RefreshMarks();
		if (!SupplyRoutesHidden()) frame->routes = g_routes;
		frame->timers = g_timers;
	}
	RefreshCaves();
	frame->caves = g_caves;
	int cursorX = 0, cursorY = 0;
	frame->placingFollows = CursorOverMap(cursorX, cursorY);
	RefreshUnitRoutes();
	frame->unitRoutes = g_unitRoutes;
	frame->unitRoutesEnds = GetConfig().unitRoutes == kUnitRoutesEnds;
	frame->unitRoutesOnMinimap = GetConfig().minimapRoutes;
	bool ready = true;
	if (std::max(s.z, target) >= kWorldNearFromZ) {
		const float nz = std::max(kWorldNearFromZ, z);
		const float nw = 0.6f * s.mw / nz, nh = 0.6f * s.mh / nz;
		const float around[4] = {s.cx - nw, s.cy - nh, s.cx + nw, s.cy + nh};
		const float sw = 0.5f * s.mw / std::max(kWorldNearFromZ, s.z), sh = 0.5f * s.mh / std::max(kWorldNearFromZ, s.z);
		const float shown[4] = {s.cx - sw, s.cy - sh, s.cx + sw, s.cy + sh};
		WorldNearCount count;
		const bool whole = WorldTerrainNear(around, shown, frame->serial, toZ > 0 ? kNearJumpBudgetMs : kNearBudgetMs, g_nearRefs, count);
		g_nearShow.Step(count.there, count.needed, toZ > 0 || !WorldSilenceOn(), WorldCamNow());
		frame->landAt = WorldCamNow();
		if (s.z >= kWorldNearFromZ) ready = whole;
		if (!g_nearShow.on) g_nearRefs.clear();
		for (const WorldNearRef &n : g_nearRefs) {
			WorldLandStrip t;
			t.x = n.x;
			t.y = n.y;
			t.w = static_cast<float>(kWorldNearW);
			t.h = static_cast<float>(kWorldNearH);
			t.slot = static_cast<float>(n.slot);
			t.shown = static_cast<float>(MsSince(g_nearShow.From(n.made), frame->landAt) / 1000);
			frame->land.push_back(t);
		}
	}
	else g_nearShow = WorldNearShow();
	const bool pictures = (scene && !scene->missing) || MsSince(g_cam.startedAt, t0) > kPicturesWaitMs;
	g_landReady = ready && pictures;
	Publish(std::move(frame));
	if (g_capturedAt) {
		const double gap = MsSince(g_capturedAt, t0);
		g_timing.gapWorst = std::max(g_timing.gapWorst, gap);
		if (gap > kSceneLateMs) g_timing.late++;
	}
	g_capturedAt = t0;
	g_capturedUpdates = g_updates;
	const int64_t ticks = WorldCamNow() - t0;
	g_captureMs += (MsSince(0, ticks) - g_captureMs) * 0.1;
	g_timing.captures++;
	g_timing.captureTicks += ticks;
	g_timing.captureWorst = std::max(g_timing.captureWorst, ticks);
}

bool InsideMap(int x, int y) { return x >= g_cam.map.left && x < g_cam.map.right && y >= g_cam.map.top && y < g_cam.map.bottom; }

// The cursor (in the game's logical pixels) is over the map view itself, not over the interface or the minimap on it nor under a menu of the
// game.
bool CursorOverMap(int &x, int &y)
{
	return DisplayGameCursor(x, y) && InsideMap(x, y) && !g_mini.Held() && !OverMinimap(x, y) && GameMapWindowAt(x, y) && !GameDialogOpen();
}

// The zoom of a wheel over the minimap is that of the view: on its middle.
void ZoomPoint(int &x, int &y)
{
	if (!OverMinimap(x, y)) return;
	x = (g_cam.map.left + g_cam.map.right) / 2;
	y = (g_cam.map.top + g_cam.map.bottom) / 2;
}

// The camera at once to the point (x, y) of the minimap, with its scene read again: whatever it takes with `whole`.
void MinimapGo(int x, int y, bool whole)
{
	float wx = 0, wy = 0;
	g_mini.at.ToWorld(x, y, wx, wy);
	WorldCamJump(wx, wy, WorldCamNow());
	g_cam.external = false;
	Capture(true, whole ? WorldCamTarget() : 0);
}

// Ctrl and the left button take the minimap itself elsewhere.
void MinimapMove(int x, int y)
{
	const MinimapSpot spot = MinimapSpotAt(BoxOf(g_cam.map), g_mini.at.outer, x - g_mini.grabX, y - g_mini.grabY);
	Config &c = MutableConfig();
	c.minimapX = spot.x;
	c.minimapY = spot.y;
	g_mini.at = PlaceOf(g_cam.map, g_cam.bounds);
	Capture(true);
}

void MinimapLetGo()
{
	const bool moved = g_mini.move;
	g_mini.drag = g_mini.move = false;
	if (!moved) return;
	SaveConfig();
	Capture(true, WorldCamTarget());
}

// The mouse on the minimap: the left button takes the camera there and moves it while it is held. The right one goes on to the game, which
// gives its order there (game/worldhooks.cpp). True when the message was taken.
bool MinimapMouse(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, int x, int y)
{
	switch (msg) {
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
		if (!OverMinimap(x, y)) {
			g_mini.outside |= MK_LBUTTON;
			return false;
		}
		if (wp & MK_CONTROL) {
			g_mini.move = true;
			g_mini.grabX = x - g_mini.at.outer.left;
			g_mini.grabY = y - g_mini.at.outer.top;
			return true;
		}
		g_mini.drag = true;
		MinimapGo(x, y, true);
		return true;
	case WM_LBUTTONUP:
		g_mini.outside &= ~static_cast<WPARAM>(MK_LBUTTON);
		if (!g_mini.Held()) return false;
		MinimapLetGo();
		return true;
	case WM_RBUTTONDOWN:
	case WM_RBUTTONDBLCLK:
		if (!OverMinimap(x, y)) g_mini.outside |= MK_RBUTTON;
		return false;
	case WM_RBUTTONUP:
		g_mini.outside &= ~static_cast<WPARAM>(MK_RBUTTON);
		return false;
	case WM_MOUSEMOVE:
		g_mini.outside &= wp;
		if (!g_mini.Held()) return false;
		if (!(wp & MK_LBUTTON) || !MinimapShows(WorldCamTarget())) {
			MinimapLetGo();
			return false;
		}
		if (g_mini.move) MinimapMove(x, y);
		else MinimapGo(x, y, false);
		// The game is given the move without the button it never saw go down.
		--t_ours;
		DisplayForwardMessage(hwnd, msg, wp & ~static_cast<WPARAM>(MK_LBUTTON), lp);
		++t_ours;
		return true;
	default:
		return false;
	}
}

bool ZoomSteps(int x, int y, int steps)
{
	// Until the world is drawn in place of the game's, the game's own stays at z = 1.
	if (ViewLocked() || !WorldSilenceOn()) return false;
	const float target = WorldCamWheelTarget(WorldCamTarget(), steps, GetConfig().zoomSpeed);
	WorldCamZoomAt(static_cast<float>(x), static_cast<float>(y), target, WorldCamNow());
	// Out to the whole map with the wheel there is none to come back to.
	g_cam.backZ = 1;
	Capture(true);
	return true;
}

// `times` presses of a key of the mouse, the whole way of a key of the keyboard.
void PressMouseKey(HWND hwnd, unsigned short vk, int times)
{
	--t_ours;
	for (int i = 0; i < times; i++) {
		SendMessageW(hwnd, WM_KEYDOWN, vk, 1);
		SendMessageW(hwnd, WM_KEYUP, vk, static_cast<LPARAM>(0xC0000001));
	}
	++t_ours;
}

// The camera glides a share of the map view for each step; the next one goes on from where the last was going.
void CameraSteps(unsigned short vk, int steps)
{
	static int64_t last = 0;
	static float toX = 0, toY = 0;
	int dx = 0, dy = 0;
	ControlsMouseCamera(vk, dx, dy);
	if (ViewLocked() || (!dx && !dy)) return;
	const int64_t now = WorldCamNow();
	const WorldCamSample s = WorldCamAt(now);
	if (!last || MsSince(last, now) > kCameraStepsMs || WorldCamSettled(now)) {
		toX = s.cx;
		toY = s.cy;
	}
	last = now;
	const float z = s.z > 0 ? s.z : 1.0f, step = kCameraStep * s.mh / z * static_cast<float>(steps);
	toX = std::clamp(toX + static_cast<float>(dx) * step, static_cast<float>(g_cam.bounds.left), static_cast<float>(g_cam.bounds.right));
	toY = std::clamp(toY + static_cast<float>(dy) * step, static_cast<float>(g_cam.bounds.top), static_cast<float>(g_cam.bounds.bottom));
	WorldCamGlideTo(toX, toY, now);
	Capture(true);
}

// Without the camera, over the game's own view of the map.
bool OverGameView()
{
	int x = 0, y = 0;
	return Game() && DisplayGameCursor(x, y) && GameMapWindowAt(x, y);
}

// The classic way of playing: Ctrl and the wheel. From the whole map it goes in, at once, to the point under the cursor.
void ClassicZoom(int x, int y, int steps)
{
	if (ViewLocked() || !WorldSilenceOn()) return;
	const int64_t now = WorldCamNow();
	const float from = WorldCamTarget();
	if (Whole(from)) {
		if (steps < 0) return;
		const float z = WorldCamNearTarget(0, 0, 100, g_cam.zMin);
		WorldCamZoomNow(static_cast<float>(x), static_cast<float>(y), z, now);
		Capture(true, z);
		return;
	}
	const float target = WorldCamNearTarget(from, steps, GetConfig().zoomSpeed, g_cam.zMin);
	if (target == from) return;
	WorldCamZoomAt(static_cast<float>(x), static_cast<float>(y), target, now);
	Capture(true);
}

bool Wheel(HWND hwnd, WPARAM wp)
{
	const unsigned short vk = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? kVkWheelUp : kVkWheelDown;
	if (!g_cam.on || g_cam.classic) {
		// The game's, unless the player gave it an action.
		const bool over = OverGameView();
		const MouseUse use = over ? ControlsMouseUse(vk) : kMouseFree;
		if (g_cam.on && over && use == kMouseFree && (GET_KEYSTATE_WPARAM(wp) & (MK_CONTROL | MK_SHIFT)) == MK_CONTROL) {
			int x = 0, y = 0;
			const int steps = WheelSteps(g_cam.wheelRest, GET_WHEEL_DELTA_WPARAM(wp));
			if (steps && DisplayGameCursor(x, y) && InsideMap(x, y)) ClassicZoom(x, y, steps);
			return true;
		}
		if (use != kMouseKey && use != kMouseWholeMap) return false;
		if (const int steps = std::abs(WheelSteps(g_cam.wheelRest, GET_WHEEL_DELTA_WPARAM(wp)))) PressMouseKey(hwnd, vk, steps);
		return true;
	}
	int x = 0, y = 0;
	if (!DisplayGameCursor(x, y) || !InsideMap(x, y) || !GameMapWindowAt(x, y)) return false;
	const MouseUse use = ControlsMouseUse(vk);
	// With no action of its own it is the game's only with Shift: it goes through the heroes (game/worldhooks.cpp).
	if (use == kMouseFree) {
		if (!(GET_KEYSTATE_WPARAM(wp) & MK_SHIFT)) return true;
		g_cam.wheelAt = WorldCamNow();
		return false;
	}
	const int steps = std::abs(WheelSteps(g_cam.wheelRest, GET_WHEEL_DELTA_WPARAM(wp)));
	if (!steps) return true;
	if (use == kMouseCamera) CameraSteps(vk, steps);
	else if (use != kMouseZoomIn && use != kMouseZoomOut) PressMouseKey(hwnd, vk, steps);
	else {
		ZoomPoint(x, y);
		if (ZoomSteps(x, y, use == kMouseZoomIn ? steps : -steps)) g_cam.wheelAt = WorldCamNow();
	}
	return true;
}
}

bool WorldZoomOverMap()
{
	int x = 0, y = 0;
	return g_cam.on ? CursorOverMap(x, y) : OverGameView();
}

void WorldZoomStep(int steps)
{
	Ours ours;
	if (!g_cam.on) return;
	int x = 0, y = 0;
	if (!DisplayGameCursor(x, y) || !InsideMap(x, y) || !GameMapWindowAt(x, y)) {
		x = (g_cam.map.left + g_cam.map.right) / 2;
		y = (g_cam.map.top + g_cam.map.bottom) / 2;
	}
	ZoomPoint(x, y);
	ZoomSteps(x, y, steps);
}

bool WorldZoomHandleMouse(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	Ours ours;
	NoteThread("the window's mouse messages");
	if (msg == WM_MOUSEWHEEL) return Wheel(hwnd, wp);
	const int x = static_cast<short>(LOWORD(lp)), y = static_cast<short>(HIWORD(lp));
	if (MinimapMouse(hwnd, msg, wp, lp, x, y)) return true;
	switch (msg) {
	case WM_MBUTTONDOWN:
	case WM_MBUTTONDBLCLK:
		// Dragged, the middle button moves the camera; a click of it is seen when it is let go. The game never sees it.
		if (!g_cam.on || g_cam.classic || !InsideMap(x, y) || !GameMapWindowAt(x, y) || ViewLocked()) return false;
		g_middleOurs = true;
		g_cam.drag = true;
		g_cam.dragMoved = false;
		g_cam.dragX = x;
		g_cam.dragY = y;
		g_cam.pressedAt = WorldCamNow();
		return true;
	case WM_MBUTTONUP: {
		const bool click = g_cam.drag && !g_cam.dragMoved && g_cam.on;
		g_cam.drag = false;
		if (!g_middleOurs) return false;
		g_middleOurs = false;
		const int64_t now = WorldCamNow();
		// Pressed by accident while it turned, or held and thought better of.
		if (!click || ViewLocked() || MsSince(g_cam.pressedAt, now) > kClickMs || (g_cam.wheelAt && MsSince(g_cam.wheelAt, g_cam.pressedAt) < kDragAfterWheelMs)) return true;
		const MouseUse use = ControlsMouseUse(VK_MBUTTON);
		if (use == kMouseWholeMap) WorldZoomTakeBigMap();
		else if (use == kMouseCamera) CameraSteps(VK_MBUTTON, 1);
		else if (use != kMouseFree) PressMouseKey(hwnd, VK_MBUTTON, 1);
		return true;
	}
	case WM_MOUSEMOVE:
		if (!g_cam.drag) return false;
		if (!(wp & MK_MBUTTON) || !g_cam.on) {
			g_cam.drag = false;
			return false;
		}
		{
			const int64_t now = WorldCamNow();
			if (g_cam.wheelAt && MsSince(g_cam.wheelAt, now) < kDragAfterWheelMs) {
				g_cam.dragMoved = false;
				g_cam.dragX = x;
				g_cam.dragY = y;
			}
			else if (g_cam.dragMoved || std::abs(x - g_cam.dragX) >= kDragFrom || std::abs(y - g_cam.dragY) >= kDragFrom) {
				const WorldCamSample s = WorldCamAt(now);
				const float z = s.z > 0 ? s.z : 1.0f;
				if (g_cam.dragMoved) WorldCamPan(-(x - g_cam.dragX) / z, -(y - g_cam.dragY) / z, now);
				g_cam.dragMoved = true;
				g_cam.dragX = x;
				g_cam.dragY = y;
				Capture(true);
			}
		}
		// The game is given the move without the button it never saw go down.
		--t_ours;
		DisplayForwardMessage(hwnd, msg, wp & ~static_cast<WPARAM>(MK_MBUTTON), lp);
		++t_ours;
		return true;
	default:
		return false;
	}
}

void WorldZoomNoteAlt(UINT msg, WPARAM wp, LPARAM lp)
{
	const bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
	if (down && wp == VK_MENU) {
		// Held down it repeats (bit 30 set). AltGr comes with Ctrl.
		if (!(lp & (1L << 30))) g_altAlone = GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_SHIFT) >= 0;
	}
	else if (down || msg == WM_KILLFOCUS || msg == WM_ACTIVATEAPP || (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST && msg != WM_MOUSEMOVE)) g_altAlone = false;
}

// Alt pressed and let go with nothing in between, while the map shows the supply routes.
void AltLetGo()
{
	if (!std::exchange(g_altAlone, false) || !ControlsMapHasFocus()) return;
	Ours ours;
	const bool afar = g_cam.on && WorldCamAt(WorldCamNow()).Far() < kWorldMarksFromZ;
	if (!afar && !ZoomViewOpen()) return;
	SupplyRoutesToggleHidden();
	if (afar) Capture(true);
}

bool WorldZoomHandleKey(UINT msg, WPARAM wp, LPARAM lp)
{
	if ((msg == WM_KEYUP || msg == WM_SYSKEYUP) && wp == VK_MENU) {
		AltLetGo();
		return false;
	}
	// The character of the key it took goes with it: that of Ctrl+M is the one of Enter.
	static bool s_eatChar = false;
	if (msg == WM_CHAR || msg == WM_SYSCHAR) return std::exchange(s_eatChar, false);
	if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) s_eatChar = false;
	if ((msg != WM_KEYDOWN && msg != WM_SYSKEYDOWN) || g_mini.Held() || !MinimapShows(WorldCamTarget())) return false;
	if (!ControlsModKeyPressed(kModKeyMinimapSize, static_cast<unsigned>(wp))) return false;
	s_eatChar = MapVirtualKeyA(static_cast<UINT>(wp), MAPVK_VK_TO_CHAR) != 0;
	// Held down, the key repeats (bit 30 set): one size with each press.
	if (lp & (1L << 30)) return true;
	Ours ours;
	Config &c = MutableConfig();
	c.minimapSize = (c.minimapSize + 1) % kMinimapSizeCount;
	SaveConfig();
	g_mini.at = PlaceOf(g_cam.map, g_cam.bounds);
	Capture(true, WorldCamTarget());
	return true;
}

void WorldZoomButtonsLost()
{
	Ours ours;
	g_cam.drag = false;
	MinimapLetGo();
	g_mini.outside = 0;
}

void WorldZoomMatchLoaded()
{
	Ours ours;
	StepBackground(g_resume.viewAgain ? kLandStepMs : kLandLoadingMs);
}

void WorldZoomKeepOver(bool on)
{
	g_keepOver = on;
	if (!on) return;
	g_resume.viewAgain = false;
	KeepCamera();
}

void WorldZoomViewAgain()
{
	Ours ours;
	g_resume.viewAgain = true;
	KeepCamera();
	WorldSilenceDrop();
	Stop("the game makes its view again");
}

void WorldZoomMapGone(const void *map)
{
	Ours ours;
	if (map && map == g_seenMap) ForgetMatch("its map is gone");
}

void WorldZoomMatchOver()
{
	Ours ours;
	WorldSilenceDrop();
	ForgetMatch("the match ended");
}

void WorldZoomGameTick(bool outermost)
{
	Ours ours;
	NoteThread("the game's updates");
	g_updates++;
	if (!Game()) ForgetMatch("the match ended");
	if (!outermost) return;
	if (g_cardLost.exchange(false)) {
		WorldTerrainForget();
		WorldObjectsForget();
		g_lastScene.reset();
	}
	const char *why = nullptr;
	const bool ok = Eligible(why);
	if (g_cam.on && !ok) Stop(why);
	else if (g_cam.on && g_cam.classic == ControlsModern()) Stop("the other way of playing");
	else if (g_cam.on && GameMap() != g_cam.gameMap) ForgetMatch("another map");
	if (!g_cam.on && ok && !BigMapShown()) Start();
	if (!LoadCurtainUp()) {
		StepBackground(kLandStepMs);
		StepClassic();
	}
	if (g_cam.on) {
		const int64_t now = WorldCamNow();
		Follow(now);
		const int64_t drawn = g_drawnAt.load();
		const bool drawing = drawn != 0 && MsSince(drawn, now) < kSilenceAfterMs;
		if (g_cam.on) WorldSilenceSet(drawing && (WorldSilenceOn() || g_landReady));
		Capture(false);
		if (g_cam.on) {
			PostPointerMove(now);
			RefreshCursor(now);
		}
		const MinimapBox placed = g_cam.on && g_mini.at.on && MinimapOn() ? g_mini.at.outer : MinimapBox();
		if (!g_mini.move && memcmp(&placed, &g_mini.placed, sizeof(placed)) != 0) {
			g_mini.placed = placed;
			WorldScoreboardPlace();
		}
	}
	WorldSelectionBoxTick();
	Report();
}

bool WorldZoomCameraOn()
{
	return g_cam.on;
}

bool WorldZoomOverMinimap(int x, int y)
{
	return g_mini.Held() || OverMinimap(x, y);
}

bool WorldZoomMinimapPoint(int x, int y, float &wx, float &wy)
{
	if (!OverMinimap(x, y)) return false;
	g_mini.at.ToWorld(x, y, wx, wy);
	return true;
}

int WorldZoomCornerTaken(int w, int h)
{
	return g_cam.on && g_mini.at.on && MinimapOn() ? MinimapClears(BoxOf(g_cam.map), g_mini.at.outer, w, h, kScoreboardGap) : 0;
}

bool WorldZoomMinimapOrder(int x, int y, short local[2])
{
	Rects r;
	if (!g_cam.on || !g_mini.at.on || ViewLocked() || ViewFollowsObject() || !ReadRectsRaw(r)) return false;
	Ours ours;
	float wx = 0, wy = 0;
	g_mini.at.ToWorld(x, y, wx, wy);
	const auto outside = [&] { return wx < r.view.left || wx >= r.view.right || wy < r.view.top || wy >= r.view.bottom; };
	if (outside()) {
		float cx = 0, cy = 0;
		ViewCentreFor(r, wx, wy, cx, cy);
		MoveView(cx, cy, WorldCamNow());
		if (!ReadRectsRaw(r)) return false;
	}
	g_cam.under = g_cam.noVisual = nullptr;
	g_cam.seenX = wx;
	g_cam.seenY = wy;
	g_cam.seen = g_cam.onMinimap = true;
	g_cam.pointerWaits = false;
	local[0] = static_cast<short>(std::clamp(static_cast<int>(wx), static_cast<int>(r.view.left), static_cast<int>(r.view.right) - 1) - r.view.left);
	local[1] = static_cast<short>(std::clamp(static_cast<int>(wy), static_cast<int>(r.view.top), static_cast<int>(r.view.bottom) - 1) - r.view.top);
	return true;
}

void WorldZoomMousePoint(int msg, int sx, int sy, short local[2])
{
	if (!g_cam.on) return;
	Ours ours;
	const int64_t now = WorldCamNow();
	const WorldCamSample s = WorldCamAt(now);
	float wx = 0, wy = 0;
	WorldCamToWorld(s, static_cast<float>(sx), static_cast<float>(sy), wx, wy);
	Rects r;
	if (!ReadRectsRaw(r)) return;
	if (MouseMessage(msg)) {
		g_cam.onMinimap = false;
		g_cam.under = WorldSilenceOn() ? PickAt(wx, wy, s.z) : nullptr;
		g_cam.pickedAt = now;
		if (!ViewLocked() && !ViewFollowsObject() && !BringViewToObject(s, wx, wy, now, r)) {
			const bool exact = PressMessage(msg) || ReleaseMessage(msg) || (!g_cam.drag && ButtonsDown());
			BringViewToPointer(s, wx, wy, exact, now, r);
		}
		if (sx != g_cam.mouseX || sy != g_cam.mouseY) {
			g_cam.mouseX = sx;
			g_cam.mouseY = sy;
			g_cam.mouseAt = now;
		}
		g_cam.seenX = wx;
		g_cam.seenY = wy;
		g_cam.seen = true;
		g_cam.unseenPosts = 0;
	}
	const int px = static_cast<int>(std::floor(wx)), py = static_cast<int>(std::floor(wy));
	local[0] = static_cast<short>(std::clamp(px, static_cast<int>(r.view.left), static_cast<int>(r.view.right) - 1) - r.view.left);
	local[1] = static_cast<short>(std::clamp(py, static_cast<int>(r.view.top), static_cast<int>(r.view.bottom) - 1) - r.view.top);
}

bool WorldZoomPointer(int point[2])
{
	if (!g_cam.on || !g_cam.seen) return false;
	point[0] = std::clamp(static_cast<int>(std::floor(g_cam.seenX)), static_cast<int>(g_cam.bounds.left), static_cast<int>(g_cam.bounds.right) - 1);
	point[1] = std::clamp(static_cast<int>(std::floor(g_cam.seenY)), static_cast<int>(g_cam.bounds.top), static_cast<int>(g_cam.bounds.bottom) - 1);
	return true;
}

bool WorldZoomPick(char **object)
{
	*object = nullptr;
	if (!g_cam.on || !g_cam.seen || !WorldSilenceOn()) return false;
	if (g_cam.onMinimap) return true;
	Ours ours;
	char *under = PickAt(g_cam.seenX, g_cam.seenY, WorldCamAt(WorldCamNow()).z);
	if (under && Field<const void *>(under, kObjVisual)) *object = under;
	return true;
}

bool WorldZoomToScreen(float px, float py, float &sx, float &sy)
{
	if (!g_cam.on) return false;
	const WorldCamSample s = WorldCamAt(WorldCamNow());
	sx = s.mcx + (px - s.cx) * s.zx;
	sy = s.mcy + (py - s.cy) * s.zy;
	return true;
}

void WorldZoomMarksMoved(bool placing)
{
	if (!g_cam.on) return;
	Ours ours;
	if (RefreshCaves() || placing) Capture(true);
}

bool WorldZoomFootprint(int rect[4])
{
	if (!g_cam.on) return false;
	Rects r;
	if (!ReadRectsRaw(r)) return false;
	const WorldCamSample s = WorldCamAt(WorldCamNow());
	if (s.z <= 0) return false;
	const float hw = 0.5f * s.mw / s.zx, hh = 0.5f * s.mh / s.zy;
	rect[0] = std::max(static_cast<int>(std::floor(s.cx - hw)), static_cast<int>(r.bounds.left));
	rect[1] = std::max(static_cast<int>(std::floor(s.cy - hh)), static_cast<int>(r.bounds.top));
	rect[2] = std::min(static_cast<int>(std::ceil(s.cx + hw)) - 1, static_cast<int>(r.bounds.right) - 1);
	rect[3] = std::min(static_cast<int>(std::ceil(s.cy + hh)) - 1, static_cast<int>(r.bounds.bottom) - 1);
	return rect[0] <= rect[2] && rect[1] <= rect[3];
}

bool WorldZoomFollowView(int x, int y, int zoom)
{
	if (!g_cam.on || ViewLocked()) return false;
	Ours ours;
	WorldCamRestore(static_cast<float>(x), static_cast<float>(y), zoom > 0 ? zoom / 1000.0f : WorldCamTarget(), WorldCamNow());
	g_cam.external = false;
	Capture(true);
	return true;
}

bool WorldZoomTakeBigMap()
{
	if (!g_cam.on) return false;
	if (!WorldSilenceOn()) return true;
	if (g_cam.classic) WorldSelectionBoxFinish();
	Ours ours;
	const int64_t now = WorldCamNow();
	const WorldCamSample s = WorldCamAt(now);
	// Out to the whole map at once, in the middle of the view; asked again while there, back in to the z it had, where
	// the cursor is.
	const float target = WorldCamTarget();
	if (Whole(target)) {
		if (g_cam.classic) {
			// As the big map: closed, the view is where it was, or where the game centred it since (a hero, a group).
			WorldCamRestore(g_cam.backX, g_cam.backY, g_cam.backZ, now);
			g_cam.external = false;
			Capture(true, g_cam.backZ);
			return true;
		}
		int x = static_cast<int>(s.mcx), y = static_cast<int>(s.mcy);
		if (!DisplayGameCursor(x, y) || !InsideMap(x, y)) {
			x = static_cast<int>(s.mcx);
			y = static_cast<int>(s.mcy);
		}
		WorldCamZoomNow(static_cast<float>(x), static_cast<float>(y), g_cam.backZ, now);
		Capture(true, g_cam.backZ);
	}
	else {
		// Less than a step of the wheel from the whole map would hardly be coming back.
		g_cam.backZ = g_cam.classic || target > g_cam.zMin * 1.25f ? target : 1.0f;
		g_cam.backX = s.cx;
		g_cam.backY = s.cy;
		Capture(true, g_cam.zMin);
		const RECT &b = g_cam.bounds;
		WorldCamRestore(static_cast<float>(b.left + b.right) * 0.5f, static_cast<float>(b.top + b.bottom) * 0.5f, g_cam.zMin, WorldCamNow());
	}
	return true;
}

bool WorldZoomMapKeyLetGo()
{
	if (!g_cam.on) return false;
	if (g_cam.classic && Whole(WorldCamTarget())) WorldZoomTakeBigMap();
	return true;
}

bool WorldZoomFar()
{
	if (!g_cam.on || ViewLocked() || !WorldSilenceOn()) return false;
	const float z = WorldCamTarget();
	if (g_cam.classic) return Whole(z);
	return z < kWorldArmiesFromZ || (z < kFarOnSmallMap && Whole(z));
}

void WorldZoomComeNear()
{
	int at[2];
	if (!WorldZoomPointer(at)) return;
	Ours ours;
	const float z = g_cam.classic ? g_cam.backZ : 1.0f;
	WorldCamRestore(static_cast<float>(at[0]), static_cast<float>(at[1]), z, WorldCamNow());
	Capture(true, z);
}

void WorldZoomScrollBegin()
{
	++t_scroll;
}

void WorldZoomScrollEnd()
{
	--t_scroll;
}

bool WorldZoomTakeViewRect(const int *rect)
{
	if (t_scroll <= 0 || !g_cam.on || !rect || ViewLocked()) return false;
	// Dragged from the minimap to the edge of the screen, the camera stays where the minimap says.
	if (g_mini.Held()) return true;
	Ours ours;
	Rects r;
	if (!ReadRectsRaw(r)) return false;
	const int64_t now = WorldCamNow();
	const WorldCamSample s = WorldCamAt(now);
	const float z = s.z > 0 ? s.z : 1.0f;
	// The step is in pixels of the screen: the camera moves as far on the screen whatever its z.
	WorldCamPan((rect[0] - r.view.left) / z, (rect[1] - r.view.top) / z, now);
	return true;
}

void WorldZoomNoteCenterOn(const int *pos)
{
	if (t_ours > 0 || !g_cam.on) return;
	Rects r;
	if (!ReadRectsRaw(r)) return;
	if (g_cam.classic && Whole(WorldCamTarget())) {
		// The whole map stays; closed, it leaves the camera there.
		g_cam.backX = static_cast<float>(pos[0]);
		g_cam.backY = static_cast<float>(pos[1]);
		g_cam.lastView = r.view;
		return;
	}
	WorldCamGlideTo(static_cast<float>(pos[0]), static_cast<float>(pos[1]), WorldCamNow());
	g_cam.lastView = r.view;
	g_cam.external = true;
}

void WorldZoomNoteWorldDrawn()
{
	g_drawnAt = WorldCamNow();
}

std::shared_ptr<const WorldFrame> WorldZoomLatest()
{
	std::lock_guard<std::mutex> lock(g_latestLock);
	return g_latest;
}

WorldShown WorldZoomShown(const WorldCamSample &cam, int64_t now)
{
	std::lock_guard<std::mutex> lock(g_latestLock);
	WorldShown shown;
	if (g_scenes.empty()) return shown;
	const double tick = g_playout.At(MsSince(0, now));
	shown.scene = g_scenes.back();
	if (tick >= shown.scene->tick || cam.z <= 0) return shown;
	size_t i = 0;
	while (g_scenes[i]->tick < tick) i++;
	const WorldScene &s = *g_scenes[i];
	// The camera went where the scene does not reach.
	const float hw = 0.5f * cam.mw / cam.z, hh = 0.5f * cam.mh / cam.z;
	if (cam.cx - hw < s.view[0] || cam.cy - hh < s.view[1] || cam.cx + hw > s.view[2] || cam.cy + hh > s.view[3]) return shown;
	shown.scene = g_scenes[i];
	if (i == 0 || g_scenes[i - 1]->serial + 1 != s.serial || s.tick <= g_scenes[i - 1]->tick) return shown;
	shown.back = static_cast<float>(std::clamp((s.tick - tick) / (s.tick - g_scenes[i - 1]->tick), 0.0, 1.0));
	return shown;
}

uint64_t WorldZoomMatchSerial()
{
	return g_matchSerial.load();
}

void WorldZoomCardLost()
{
	g_cardLost = true;
}

void WorldZoomNoteRandomDraw(const void *caller)
{
	if (t_ours <= 0) return;
	const int n = ++g_randomDraws;
	if (n <= 8) LogW("game", "zoom: the shared random generator was drawn from while the continuous zoom ran (from %p, %d so far)", caller, n);
}
