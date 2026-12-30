// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include "ui/contextmenu.h"
#include "ui/mpui_menus.h"
#include "ui/mpui_quick.h"
#include "ui/emojipanel.h"
#include "ui/mpui_clans.h"
#include "ui/fullscreen.h"
#include "ui/pager.h"
#include "ui/scrollpane.h"
#include "ui/widgets.h"
#include "core/tablelayout.h"
#include "core/teamcolors.h"
#include "core/transferrate.h"
#include "mods/downloads.h"
#include <functional>
#include <set>
#include <array>
#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <atomic>
#include <cstdint>
#include "MinHook.h"
#include "mods/mods.h"
#include "ui/mpui.h"
#include "game/chatlog.h"
#include "game/gameroom.h"
#include "game/civs.h"
#include "game/cupmaps.h"
#include "game/mapinfo.h"
#include "game/mappreview.h"
#include "net/leagueclient.h"
#include "net/mpsave.h"
#include "net/steamnet.h"

namespace mpui_impl {
using namespace ui;

const int kIdMultiplayer = 0x1003;

const int kIdLoadGame = 0x1004;

const int kIdMainMenuMods = 0x1041;

const unsigned kMsgButtonClick = 0x12345604;

typedef unsigned(__fastcall *OnMessage_t)(void *dlg, void *edx, int *msg);

typedef int(__fastcall *GetId_t)(void *ctrl);

extern OnMessage_t g_origMainMenu;
enum Action {
	kNone, kRanked, kCreate, kBack, kSelect, kJoin, kChatFocus, kChatSend, kFieldName, kFieldPass,
	kCreateOk, kListView, kRefresh, kFieldJoinPass, kInvite, kChatBottom, kLeave, kHostGame, kEnterGame,
	kGDropOpen, kGDropPick, kGDropClose, kGTeam, kGReady, kGStart, kGCancel,
	kGOptToggle, kGColor, kGSlotType, kTable, kFieldSearch, kSyncAccept, kSyncUpdate, kSyncCancel,
	kPickRow, kPickOk, kPickCancel,
	kRecoverYes, kRecoverNo, kRejoinCancel, kRejoinClose,
	kGKick, kGKickJoining, kVoiceMute, kPassOk, kPassCancel, kGSeat, kGMove, kGMoveTo, kGSwapAsk, kSwapAccept, kSwapDecline, kDropYes, kDropNo, kPassShow, kGSiteToggle, kGRuleToggle, kSpectate, kReturnGame,
	kFieldPickSearch, kPickDelete, kPickDeleteYes, kPickDeleteNo, kGResync, kCivSetToggle, kPatronLink, kCivSetsEdit, kProfile, kSteamProfile, kGTab, kFieldRoomName,
	kLeagueLink, kLeagueOpen, kLeagueCancel, kLeagueUnlink,
	kRankedAct,
	kTourney, kFieldTourney, kFieldCupName, kFieldCupDescription, kFieldCupCode,
	kFieldTeamName, kFieldTeamSearch, kFieldCupTime,
	kLinkOfferYes, kLinkOfferNo,
	kFieldRanked,
	// The colour menu's own colour: open the wheel, drag on it or on its brightness, take it, go back to the twelve.
	kGColorCustom, kGColorWheel, kGColorValue, kGColorUse, kGColorBack,
	// The list's filter tabs: the filter is the argument.
	kRoomFilter, kRoomAway, kBackToRoom,
	// The host's saved room setups: the dialogs that save one (with its name field) and load one, and their buttons.
	kSetupOpenSave, kSetupOpenLoad, kSetupOpenClan, kFieldSetupName, kSetupSave, kSetupLoad, kSetupDelete, kSetupCancel,
	// The room's game speed: pressed on its slider, which is then dragged (mpui_input).
	kGSpeedSlider, kTransferOpen, kTransferChoose, kTransferRetry, kGRequestReady,
	// The panel of emojis and gestures over the room's chat: open or close it, and one of each.
	kEmojiOpen, kEmojiClose, kEmojiTab, kEmojiPick, kEmojiForget,
	// The Clans tab (mpui_clans.h): what is asked is the argument. Its fields.
	kClanAct, kFieldClanSearch, kFieldClanFriend, kFieldClanName, kFieldClanTag, kFieldClanHex, kFieldClanAbout,
	// The menu of the right button: one of its lines, and closing it.
	kMenuPick, kMenuClose, kMenuDo,
	// The search and the notices beside "Back" (mpui_quick.h), and its field.
	kQuickAct, kFieldQuick,
	// The pages of a table (ui/pager.h): the table and the page are the argument (PageArg).
	kTurnPage,
};

// The tables with pages; the page each is on is State::pages. The league's board and history ask the server for theirs.
enum PagedTable { kPagesRooms, kPagesClans, kPagesMembers, kPagesCups, kPagesEntrants, kPagesStandings, kPagesRound, kPagesLog, kPagesFriends, kPagesBoard, kPagesHistory, kPagedTables };
inline int PageArg(int table, int page) { return table << 16 | page; }

typedef int(__cdecl *HostGame_t)(int, unsigned, int);

typedef void(__fastcall *ThisOnly_t)(void *self);

typedef void(__fastcall *SetSelectedItem_t)(void *list, void *edx, unsigned index, int notify, int redraw);

typedef void *(__fastcall *GetChild_t)(void *dlg, void *edx, int id, const char *cls);

extern ThisOnly_t g_origLobbyUpdate;
struct AutoJoinState {
	bool active = false;
	uint32_t handoffMembership = 0;
	DWORD start = 0;
	DWORD refresh = 0;
	bool lan = false;
	DWORD selected = 0;
	DWORD clickedAt = 0;
	int clicks = 0;
	unsigned countAtClick = 0;
	char *items = nullptr;
	unsigned itemCount = 0, selectedIndex = 0;
	// Told once for each join.
	bool saidOutside = false;
};
extern AutoJoinState g_autoJoin;
struct JoinFlowState {
	bool hostPending = false;
	uint64_t arrivingIds[8] = {};
	std::atomic<unsigned> joinCount{0};
	DWORD lastLobbyUpdate = 0;
	bool backToMain = false;
	std::atomic<bool> inJoin{false};
	std::atomic<bool> joinAbort{false};
	bool nameSwapPending = false;
};
extern JoinFlowState g_flow;
enum View { kViewList, kViewRanked, kViewCreate, kViewTournaments, kViewClans };

enum Field { kNoField, kChatField, kNameField, kPassField, kJoinPassField, kSearchField, kPickSearchField, kRoomNameField, kTourneyField, kCupNameField, kCupDescriptionField, kCupCodeField, kRankedField,
	kTeamNameField, kTeamSearchField, kCupTimeField, kSetupNameField, kClanSearchField, kClanFriendField, kClanNameField, kClanTagField, kClanHexField, kClanAboutField, kQuickField };

enum { kPredTeam, kPredRace, kPredAi, kPredReady, kPredOptSel, kPredOptVal, kPredColor };

enum { kDropRace, kDropAi, kDropOption, kDropColor, kDropSlot, kDropSites, kDropModOption, kDropPreset, kDropPlayers, kDropProfile, kDropVisibility, kDropSaveGame, kDropSpectators, kDropPickSort, kDropBonus, kDropTeam, kDropTourney, kDropRankedSeason, kDropMod, kDropChatTo };

// The room's game speed is a pace (gameroom.h); its slider is the options' one, 1 to 100, which the game turns into a pace with
// value * 0x8fd / 100 + 700 and reads back rounding to the nearest step.
inline int SpeedPace(int slider)
{
	const int pace = slider * 0x8fd / 100 + 700;
	return pace < kRoomSpeedMin ? kRoomSpeedMin : pace > kRoomSpeedMax ? kRoomSpeedMax : pace;
}
inline int SpeedSlider(int pace)
{
	const int value = ((pace - 700) * 100 + 0x8fd / 2) / 0x8fd;
	return value < 1 ? 1 : value > 100 ? 100 : value;
}
// The percent shown for a pace, as the options show it.
inline int SpeedPercent(int pace)
{
	return (pace / 10 + 2) / 5 * 5;
}
// The room's speed slider takes the mouse this far on each side of its track.
constexpr int kSpeedSliderPad = 6;
// The slider's value under x, in the room speed slider's hit.
inline int SpeedAt(const RECT &r, int x)
{
	const int w = (r.right - r.left) - 2 * kSpeedSliderPad;
	if (w <= 0) return 1;
	const int at = x - r.left - kSpeedSliderPad;
	return 1 + ((at < 0 ? 0 : at > w ? w : at) * 99 + w / 2) / w;
}
// The rows the dialog that loads a setup shows at once.
constexpr int kSetupRows = 7;

// The argument of kGDropOpen: the kind in the low bits and the slot or option index above them.
const int kDropKindBits = 5, kDropKindMask = (1 << kDropKindBits) - 1;

inline int DropArg(int kind, int index)
{
	return kind | (index << kDropKindBits);
}

// The ranked tab: what the player asked of its screens, as the argument of kRankedAct (rows of the leaderboard from kRkRow, and "Report a
// problem" of the history's games from kRkDisputeHistory).
enum RankedArg {
	kRkSearch = 1, kRkCancel, kRkAccept, kRkDecline, kRkBoard, kRkHub, kRkBoardMe, kRkRoom,
	kRkResultClose, kRkAgain, kRkResultBoard, kRkSkip, kRkSteam, kRkAbandon, kRkHistory,
	kRkDisputeResult, kRkDisputeSend, kRkDisputeCancel, kRkGuide, kRkGuideRanks, kRkGuideRules, kRkHubRecent, kRkHubMastery,
	kRkPrepareMods, kRkContentSwitch, kRkContentClose,
	// The panel of the match being played: ready or not in the room under it, and that room's own screen shown instead.
	kRkReady, kRkShowRoom,
	// The staging server's practice bot against the search.
	kRkPracticeBot,
	// Back to the hub from the panel of a match being played.
	kRkHidePanel,
	// Giving up a 1v1 whose game closed on this player.
	kRkSurrender,
	// The league server asked again now, after it could not be reached.
	kRkReconnect,
	// The window of a civilization's mastery: which of those the summary shows, from kRkMastery on.
	kRkMasteryClose,
	kRkMastery = 0x80,
	kRkRow = 0x100, kRkDisputeHistory = 0x300,
	kRkArgEnd = 0x400,
};
// The full leaderboard's filters and the player's card, and the end of season ceremony (mpui_ranked_seasons.cpp), after kRkArgEnd. The
// clicks on the players' badges of the multiplayer screens come from kRkBadge (LeagueBadgeClicksBegin).
enum RankedSeasonArg {
	kRkCeremonyEquip = kRkArgEnd, kRkCeremonyLater, kRkCeremonyBoard, kRkBoardAll, kRkBoardFriends, kRkBoardClear,
	kRkBadge = kRkArgEnd + 0x100, kRkBadgeEnd = kRkBadge + 0x100,
};
// The 2v2 (mpui_ranked_team.cpp), after the badges: the queue picked, the duo, the invitations got (kRkDuoAccept and kRkDuoDecline plus
// the invitation's place) and the friends to invite (kRkDuoFriend plus the row of the page).
enum RankedTeamArg {
	kRkQueueDuel = kRkBadgeEnd, kRkQueueTeam, kRkDuoInviteOpen, kRkDuoInviteClose, kRkDuoLeave,
	kRkDuoAccept = kRkBadgeEnd + 0x40, kRkDuoDecline = kRkBadgeEnd + 0x80, kRkDuoFriend = kRkBadgeEnd + 0x100, kRkTeamArgEnd = kRkBadgeEnd + 0x200,
};
// The games that open their page (ui/gamepage.h), by their place: of the history, of the summary's last ones and of the player's card.
enum RankedGameArg { kRkGameHistory = kRkTeamArgEnd, kRkGameRecent = kRkGameHistory + 0x40, kRkGameCard = kRkGameRecent + 0x40, kRkGameArgEnd = kRkGameCard + 0x40 };
// A player's public profile: of the player whose card is open, of the player's own row of the summary's leaderboard, of a row of its
// first ten (kRkProfileTop plus the row), and of a badge clicked where badges open the profile (kRkBadgeProfile, LeagueBadgeClicksBegin).
enum RankedProfileArg {
	kRkProfile = kRkGameArgEnd, kRkProfileMe, kRkProfileTop = kRkGameArgEnd + 0x10, kRkBadgeProfile = kRkProfileTop + 0x20,
	kRkProfileArgEnd = kRkBadgeProfile + 0x100,
};
enum RankedSub { kRankedHub, kRankedBoard, kRankedHistory, kRankedGuide };
// The rows of a page of the full leaderboard at most; RankedBoardRows says how many fit the screen.
const int kRankedBoardRows = 30;

struct RankedScreen {
	int sub = kRankedHub;
	// "How it works": its tab, the ranks (0) or the rules (1).
	int guideTab = 0;
	// The summary's middle card shows the mastery of the civilizations instead of the recent games.
	bool hubMastery = false;
	// The civilization whose window is open over it, empty for none.
	std::string masteryCiv;
	// The result screen is open while resultOpen; resultAt is when it opened, for the animation.
	bool resultOpen = false;
	int64_t resultMatch = 0;
	DWORD resultAt = 0;
	// The result's sounds already played (kLeagueCue*); skipping the animation silences the rest.
	int resultCues = 0;
	// The history's pages already passed, newest first: the `before` of each, to go back.
	std::vector<int64_t> historyBack;
	// "Report a problem": the match it is about (0: the dialog is closed), what the player wrote, and the last answer already shown.
	int64_t disputeMatch = 0;
	std::string disputeText;
	unsigned disputeSeen = 0;
	// The season needs other gameplay content: its dialog, the content's name, the profile that has it (empty when none does) and
	// whether switching to it needs no restart.
	bool contentOpen = false, contentSwitchable = false;
	std::string contentName, contentProfile;
	unsigned contentSeen = 0;
	// The full leaderboard's filters: the season (-1: the one being played), everyone or the Steam friends, and the name looked for, typed
	// in the ranked field while no report is being written (asked once it rests); the player whose card is open, and one whose row a
	// click on their badge asked for, until their card says where it is.
	int boardSeason = -1;
	bool boardFriends = false;
	std::string boardSearch, boardAsked, boardPick, boardSeek;
	DWORD boardTypedAt = 0;
	// The end of season ceremony: open, its season and queue (each queue has its own), the tab it opened over, and the ceremonies already
	// shown in this session (season and queue).
	bool ceremonyOpen = false;
	int ceremonySeason = -1, ceremonyBack = 0;
	std::string ceremonyQueue = "1v1";
	std::vector<std::string> ceremonyShown;
	// The 2v2's dialog to invite a Steam friend to the duo: open, and the name looked for (typed in the ranked field while it is
	// open).
	bool inviteOpen = false;
	std::string inviteSearch;
	// The match whose panel the player put away (its room's own screen, or the room left by hand): the panel shows again with Go to the room.
	int64_t panelOff = 0;
	LeagueRankedView view;
};

struct SaveEntry {
	std::string name, vfsPath, file;
	uint64_t time = 0;
	bool online = false;
};

std::string SaveLabel(const SaveEntry &e);
struct RecoverInfo {
	uint64_t start = 0;
	bool host = false;
	uint64_t hostId = 0;
	std::string hostName, others;
	std::string otherIds;
	// What it was of: the room's league tag, or its mode without one.
	std::string room;
};

struct ModRow {
	std::string name;
	int kind = 2;
	std::string status;
	COLORREF color = pal::text;
};

// A ruleset the host can pick: the layer of a package that is in the profile.
struct RulesetChoice {
	ModRuleset ruleset;
	std::string label;
};

struct ProfileSummary {
	std::vector<ModRow> rows;
	std::vector<RulesetChoice> rulesets;
};

extern ListGeom g_createModsGeomOut;
std::vector<ListLine> BuildModLines(const std::vector<ModRow> &rows, const std::string &emptyText);
int PaintLinesInline(Painter &p, const std::vector<ListLine> &lines, int x, int y, int w, int rowH);
// A room setup the player saved (imperivm-setups.json in the game's folder): its map, the game's options, the rules, the removed sites, the
// speed and the team colours.
struct RoomSetupOption {
	int id = 0;
	bool checkbox = false;
	bool value = false;
	// A list's choice: its text in the language it was saved in, the league's id of the item where there is one, and its place.
	std::string text, key;
	int sel = -1;
};

struct RoomSetup {
	std::string name;
	// A random map (its type is among the options), or the scenario's path; neither leaves the room's map as it is.
	bool random = false;
	std::string scenario;
	std::vector<RoomSetupOption> options;
	unsigned rules = 0, sites = 0;
	int speed = kRoomSpeedProfile;
};

// A setup being put in the room (StepRoomSetup).
struct SetupApply {
	bool on = false;
	RoomSetup setup;
	bool mapDone = false;
	int mapTries = 0, pick = -1, tries = 0;
	std::string offered;
	DWORD tick = 0;
	std::map<int, int> tried;
};

struct State {
	bool open = false;
	int view = kViewList;
	int filter = 0;
	int selected = 0;
	// The room selected in the list: `selected` is its row, which follows it when rooms fill, start or go away.
	uint64_t selectedId = 0;
	int focus = kNoField;
	// Who the room's chat is written to (ChatScope); a private one, to that player.
	int chatScope = 0;
	uint64_t chatTo = 0;
	std::string chatToName;
	std::string chatInput, nameInput, passInput, joinPassInput, searchInput;
	bool passShow = false;
	ListState opt;
	ListGeom optGeom;
	int createPlayers = 4;
	std::vector<OnlineLobby> lobbies;
	ListState detail;
	ListGeom detailGeom;
	bool passPrompt = false;
	OnlineLobby passLobby;
	bool passWatch = false;
	// The host's saved setups, read when the room opens; the dialog that saves one, and the one being put in the room.
	std::vector<RoomSetup> setups;
	// 0, or the dialog open: kSetupOpenSave, kSetupOpenLoad, kTransferOpen or kSetupOpenClan. In the second, the first row shown and the row whose delete asks again.
	int setupDialog = 0;
	int setupScroll = 0;
	int setupDeleteAsk = -1;
	std::string setupInput;
	SetupApply setupApply;
	std::vector<uint64_t> hostCandidates;
	bool changingHost = false, reconnectingHost = false;
	// The speed slider, while dragged and for a moment after it is let go (until the room has the new speed): its hit and its value.
	bool speedDrag = false;
	RECT speedRect = {};
	int speedTry = 1;
	DWORD speedHeld = 0;
	OnlineRoom room;
	bool loading = false;
	bool ready = false;
	std::string status;
	std::vector<ModInfo> mods;
	std::string ownKey;
	bool searching = false;
	bool found = false;
	int mouseX = -1, mouseY = -1;
	std::vector<Hit> hits;
	std::string player;
	bool classicPending = false;
	DWORD classicPendingAt = 0;
	DWORD lastRefresh = 0;
	struct JoinCheck {
		uint64_t id = 0;
		std::string password;
		DWORD since = 0;
		unsigned serial = 0;
		bool watch = false;
	} joinCheck;
	DWORD selectedPoll = 0;
	bool connecting = false;
	DWORD connectStart = 0;
	GameRoomSnapshot game;
	bool gameWasActive = false;
	int roomLimit = 0;
	bool readySeen = false;
	std::string readyConfig;
	bool gameWasOnline = false;
	// The room being made or joined is one of the game's own local network, without Steam: the game's old screen does it behind the
	// mod's, as for a Steam room. The name the host gave it, set once the room is open; when its announcement was last sent.
	bool lan = false;
	std::string lanRoomName;
	DWORD lanAnnouncedAt = 0;
	DWORD gameClosedAt = 0;
	struct Predicted {
		int kind;
		int index;
		int value;
		DWORD time;
	};
	std::vector<Predicted> predicted;
	int pressAction = -1, pressArg = 0;
	DWORD pressTime = 0;
	bool mouseDown = false;
	bool dropOpen = false;
	ui::EmojiPanel emojis;
	std::string createProfile;
	std::vector<std::string> profiles;
	ProfileSummary createProfileInfo;
	ModRuleset createRuleset;
	bool skirmishCivs = false; // the skirmish room owns CivRoomSets until the multiplayer menu opens
	bool civEdit = false; // the room's "Edit civilizations" row is on: the host sees the sets as toggles
	uint64_t civSetsRoom = 0; // the room whose sets civSetsSeen holds, to tell a guest that the host changed them
	std::string civSetsSeen;
	int createVisibility = 0;
	int createSpec = 1;
	bool syncConfirm = false;
	OnlineLobby syncLobby;
	uint64_t forcePackLobby = 0;
	bool syncWatch = false;
	bool syncLive = false;
	std::string syncPass;
	bool syncUpdate = false;
	std::string syncUsing;
	ListState syncList;
	ListGeom syncGeom;
	ListState createModsList;
	ListGeom createModsGeom;
	int syncPhase = 0;
	DWORD syncStart = 0;
	std::string syncError;
	OnlineModDownload dl;
	uint64_t hashDone = 0, hashTotal = 0;
	int syncStage = 0;
	std::vector<OnlineMod> syncHostList;
	std::map<std::string, std::string> syncInstalled;
	std::set<std::string> syncFromIo;
	bool syncRetryHost = false;
	RoomModStatus io;
	TransferRate rate;
	int pickSel = -1;
	std::string pickSearch;
	int pickSort = 0;
	int pickDelete = -1;
	std::set<std::string> pickGone;
	std::string pickNote;
	DWORD pickNoteUntil = 0;
	bool pickOpened = false;
	DWORD pickLastClick = 0;
	int pickLastIndex = -1;
	ListState pick;
	ListGeom pickGeom;
	ListState chat;
	ListGeom chatGeom;
	EditState edit;
	uint64_t discordJoin = 0;
	DWORD discordJoinAt = 0, discordJoinRefresh = 0;
	int tabAction = -1, tabArg = 0;
	OnlineMapStatus map;
	OnlineMapStatus save;
	std::vector<SaveEntry> saves;
	int createSave = -1;
	SaveEntry hostSave;
	bool hostSavePublished = false;
	bool autoEntered = false;
	uint64_t lastRoomId = 0;
	uint32_t lastRoomGen = 0, closedRoomGen = 0;
	bool autoHost = false;
	bool inOnlineGame = false;
	bool leftByUser = false;
	DWORD camTick = 0;
	int camX = 0, camY = 0, camZoom = 0;
	DWORD leagueTick = 0;
	// The line of each of the game's slots in what the host publishes of them; -1 for a slot it leaves out.
	std::array<int, 8> slotLines = {-1, -1, -1, -1, -1, -1, -1, -1};
	bool closedByUser = false;
	bool startingCover = false;
	RecoverInfo recover;
	bool recoverAsk = false;
	// When the way back was first offered: the headers keep it for a while after the question is put off.
	DWORD recoverAt = 0;
	std::vector<MpSavePlayer> savePlayers;
	bool savePlayersRead = false;
	std::string saveMap;
	bool saveMapRandom = false;
	int saveMapStep = 0;
	int saveMapPick = -1;
	int saveMapTries = 0;
	// The saved game's scenario, once offered to the game's selector.
	std::string saveMapOffered;
	DWORD saveMapTick = 0;
	std::string saveMapError;
	std::string saveConfiguredFor = "-";
	int saveColors[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
	int saveColorTries[8] = {};
	std::string saveColorWho[8];
	// "Team colours", of the rooms of a cup that has them: whether they are on, and the colour each
	// slot is being given with the tries made (TeamColorsStep).
	bool teamColors = false;
	int teamColorWant[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
	// The colours picked outside the game's twelve, per slot (0xRRGGBB, 0 for none): the host's and an offline room's own table.
	uint32_t customColors[8] = {};
	// The colour menu shows the wheel; the colour on it, and the part being dragged with its hit.
	bool colorWheel = false;
	uint32_t colorTry = 0;
	int colorDrag = 0;
	RECT colorRect = {};
	int teamColorTries[8] = {};
	DWORD teamColorTick = 0;
	// The slots' colours, ready checks and players when the tries were last counted from zero.
	std::string teamColorSeen;
	int guestColorSlot = -1;
	int guestColorTries = 0;
	DWORD guestColorTick = 0;
	DWORD saveColorTick = 0;
	DWORD saveSwapTick = 0;
	DWORD saveSeatStep = 0;
	std::set<std::string> savePlaced;
	std::map<std::string, std::pair<int, DWORD>> pendingSeat;
	int moveFrom = -1;
	uint64_t swapAskFrom = 0;
	std::map<uint64_t, std::pair<uint64_t, DWORD>> swapIntents;
	std::string swapAskName;
	DWORD swapAskTime = 0;
	bool dropAsk = false;
	std::vector<std::string> dropNames;
	int dropPositions = 0;
	int dropAnswer = -1;
	uint64_t swapPendingTo = 0;
	std::string swapPendingName;
	DWORD swapPendingTime = 0;
	// The parts that scroll when they are taller than their space (ui::ScrollPane), and where they were in the last frame.
	ui::PaneScrolls scrolls;
	std::vector<PaneArea> paneAreas;
	int pages[kPagedTables] = {};
	// What a small turn of the wheel leaves for the next one, over a table with pages.
	int pageWheel = 0;
	// The selected room moved without the mouse: its page shows on the next frame.
	bool lobbyReveal = false;
	// What the right button opened (mpui_menus.h).
	ui::ContextMenu menu;
	MenuSubject menuOn;
	QuickScreen quick;
	float uiScale = 1.0f;
	// The size of the frame being painted, in the units of ScreenView: dialogs and menus over it are placed in it.
	int viewW = 1920, viewH = 1080;
	int dropKind = 0, dropIndex = 0, dropScroll = 0;
	// The map type under the mouse in the open list of the room, which the pictures of the room show already; -1 without one.
	int mapTypeHover = -1;
	ScrollDrag dropBar;
	int roomTab = 0;
	// Gone from the room to the main menu (RoomAway); and when the way back was asked, the room's screen already up over the menu.
	bool roomAway = false;
	DWORD roomReturnAt = 0;
	bool canRequestReady = false;
	int readyUltimatumLeftMs = -1;
	std::string roomNameInput;
	RankedScreen ranked;
	ClansScreen clans;
	// The offer to link the account over Ranked or Tournaments: open now, and already made in this session.
	bool linkOffer = false, linkOffered = false;
	// The items of a menu the Tournaments tab opened (kDropTourney) and the one chosen now.
	std::vector<std::string> tourneyDropItems;
	int tourneyDropSel = -1;
};

// The player has gone from their room to the main menu: the room stays open behind it (RoomHeld), a pill takes them back, and they
// join, watch, create or search nothing else until they leave it.
inline bool RoomAway(const State &st)
{
	return st.game.active && st.game.online && st.roomAway;
}

// Under g_lock: the player's Steam room, and who comes and goes while they are away from it.
void ReadCurrentRoom();
// Under g_lock: back from the main menu to the room.
void BackToRoom();
// Asked by BackToRoom, done on the game thread out of the lock: the screens over the menus close, as their Back does, for the room to come
// back under no screen of its own.
extern std::atomic<bool> g_closeScreens;
void CloseScreensOverMenus();

extern std::mutex g_lock;
extern State g_s;
extern std::atomic<int> g_gameModal;
struct ChatPaneState {
	std::mutex mx;
	int scroll = 0;
	int lastTotal = 0;
	int unread = 0;
	uint32_t serial = 0;
	uint64_t room = 0;
	RECT rect = {};
	bool rectValid = false;
	ListGeom geomOut;
};
extern ChatPaneState g_chat;
struct DetailPaneState {
	RECT rect = {};
	bool rectValid = false;
	ListGeom geomOut;
};
extern DetailPaneState g_detail;
extern void *g_mainMenu;
extern Canvas g_canvas;
std::string SpectatorCount(int count);
std::string SpectatorText(bool enabled, int delay);
bool RoomHasNoSeat(const State &st);
// Whether the list shows a room with `filter` (State::filter: 0 all, 1 friends', 6 with open slots, 7 being played) and the search
// typed.
bool RoomShown(const State &st, const OnlineLobby &g, int filter);
// The two halves of RoomShown: the filter, and the search typed.
bool RoomInFilter(const OnlineLobby &g, int filter);
bool RoomMatchesSearch(const State &st, const OnlineLobby &g);
std::vector<int> Visible(const State &st);
// Selects the room on `row` of Visible (kept in the list), and puts its card back at the top when it is another room.
void SelectRoom(int row);
// Finds the selected room's row again after the list changed, or selects another one when it is gone.
void FollowSelectedRoom();
// The list's group of a room, in the order they show: one that can be joined (0), a game being played that can be watched (1), and one
// nobody can come into now (2), full, playing or that kicked this player.
int RoomGroup(const OnlineLobby &g);
const ModInfo *OlderInstalled(const State &st, const OnlineMod &m);
std::string MapTypeLabel(const std::string &item);
// The options the host published, "label: value" by label, with the choices of its lists in this player's language.
std::map<std::string, std::string> ParsePublishedOptions(const std::string &optionsText, std::vector<std::string> *order = nullptr);
std::string LobbyMapLabel(const OnlineLobby &g);
uint64_t LobbyPlayerId(const OnlineLobby &g, const std::string &name);
// The content of a room, and that as lines under a heading each kind.
std::vector<ModRow> OnlineLobbyRows(const State &st, const OnlineLobby &g, bool withStatus);
std::vector<ListLine> OnlineLobbyLines(const State &st, const OnlineLobby &g, bool withStatus);
// How long the game of a room has been going.
std::string PlayingTimeLabel(const OnlineLobby &g);
// The card of the room selected among `vis`, the rows of the list (mpui_paint_lobby.cpp).
void PaintLobbyDetail(ui::Painter &p, const State &st, const std::vector<int> &vis, int dx, int dy, int dw, int dh);
std::vector<OnlineMod> MissingMods(const State &st, const OnlineLobby &g);
extern std::string g_syncResult;
void SyncTick();
uint64_t UnixNow();
void RecordOnlineGame(const OnlineRoom &room);
// What the league's report needs of the room of the online game being played.
LeagueMatchInfo LeagueInfoOfRoom(const OnlineRoom &room);
void RecordOnlineGameRaw(const RecoverInfo &r);
void ClearOnlineGame();
void CheckRecover();
// Has it ready without asking, for the menus that open at another screen.
void LoadRecover();
// The game this player was cut off from can still be gone back to, and it is not being done already.
bool RecoverOffered(const State &st);
// The one offered is a game of that room (RecoverInfo::room).
bool RecoverOfferedOf(const State &st, const std::string &room);
// The header's buttons of every screen of Multiplayer: the way back to the game cut off, if there is one, before `back`.
std::vector<GhostButton> HeaderButtons(const State &st, const std::string &back, bool returns = true);
bool CanReturnToGame(const State &st, const OnlineLobby &g);
void TryJoinNow(const OnlineLobby &g, const std::string &password, bool watch = false);
void TryJoin(const OnlineLobby &g, const std::string &password, bool watch = false);
// A room of the local network: joined through the game's old screen, behind the mod's; and the rooms heard, added to the list.
void LanJoin(const OnlineLobby &g);
void AddLanRooms(std::vector<OnlineLobby> &lobbies);
void TrySpectate(const OnlineLobby &g, const std::string &password);
extern ListGeom g_pickGeomOut;

bool ChatBarDown(POINT pt);
void ChatBarMove(POINT pt);
extern RECT g_optRect;
extern ListGeom g_optGeomOut;
const int kDropRows = 12;
// Every pane of the multiplayer screens, one id each: their scrolls share State::scrolls. Clear of the tournament bars (kBarBracketY and up).
constexpr int kPaneRoomTable = ui::kPaneIdBase + 0x21, kPaneLeagueCard = ui::kPaneIdBase + 0x22,
			  kPaneMastery = ui::kPaneIdBase + 0x23, kPaneTourneyAccount = ui::kPaneIdBase + 0x30;
constexpr int kPaneClanNews = ui::kPaneIdBase + 0x62, kPaneClanPieces = ui::kPaneIdBase + 0x64, kPaneClanSide = ui::kPaneIdBase + 0x65, kPaneClanText = ui::kPaneIdBase + 0x66,
			  kPaneClanErrands = ui::kPaneIdBase + 0x67, kPaneClanHistory = ui::kPaneIdBase + 0x68, kPaneClanWar = ui::kPaneIdBase + 0x69,
			  kPaneClanWarNews = ui::kPaneIdBase + 0x6a, kPaneClanLevels = ui::kPaneIdBase + 0x6b;
// The page of the rooms in the frame just painted: the arrows' selection moves it.
extern int g_roomsPageOut;
// The pages of a table at the foot of its card, which is the one given.
void PaintPages(Painter &p, const State &st, PagedTable table, const TablePages &rows, int x, int y, int w, int h);

inline const COLORREF &kSpecial = pal::text;

struct SiteChoice {
	unsigned bit;
	const char *label;
};

const SiteChoice kSiteChoices[] = {{kSiteRuins, "Ruins"}, {kSiteCaves, "Caves"}, {kSiteItems, "Item holders"},
	{kSiteStrongholds, "Strongholds (large maps)"}};

struct Preset {
	const char *name;
	unsigned sites, rules;
	bool game;
	// The game's keys of the choices (game.loc.xml), shown in the player's language by PresetChoice.
	const char *gold, *pop;
	bool fog, explored, bonuses;
	// Set when the preset is picked but not compared by MatchPreset: the game disables it in a room without teams, where it stays off.
	bool sharedControl;
};

const Preset kPresets[] = {
	{"Classic", 0, 0, false, "", "", false, false, false, false},
	{"Competitive", 0, kRuleLockDiplomacy, true, "5000@gold", "Normal@population", true, false, false, true},
	{"Various", 0, 0, true, "10000@gold", "High@population", false, true, true, true},
};

// A choice of a preset as the room's list shows it in this player's language.
std::string PresetChoice(const char *key);

const int kPresetCount = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));

typedef std::function<std::string(int id, const char *published)> OptionGetter;

int MatchPreset(unsigned sites, unsigned rules, const OptionGetter &get);
OptionGetter HostOptionGetter(const GameRoomSnapshot &g);
struct StartBlock {
	std::string label, toast;
};

StartBlock StartBlocker(const State &st, const GameRoomSnapshot &g);
bool SaveMapPicking(const State &st);
struct SlotChoice {
	std::string label;
	int type;
	int aiItem;
};

std::string SlotLabel(const GameRoomSlot &s);
std::vector<SlotChoice> SlotChoices(const GameRoomSnapshot &g, const GameRoomSlot &s, int &sel);
std::string SavePlayersText(const std::vector<MpSavePlayer> &players);
std::vector<SaveEntry> ListSaves();
ProfileSummary ProfileSummaryFor(const std::string &profile);
ModRuleset ProfileRulesetFor(const std::string &profile);
const std::vector<RulesetChoice> &MountedRulesets();
bool SkirmishRoom(const State &st);
// The host of an online room that is open: the Rules row is there too, for the changes that need no restart.
bool OpenRoomHost(const State &st);
// A Rules entry that cannot be mounted in place from the rules the game holds (shown with its reason in the open room).
bool RulesetNeedsRestart(const State &st, const ModRuleset &ruleset);
// The sentence that says why changing to this ruleset restarts the game (the files that keep it), with a space in front, for the dialog that asks; empty if it is not about files.
std::string RulesetRestartWhy(const ModRuleset &ruleset);
// A guest whose key differs from the room's switches to the room's rules if that needs no restart; false if it cannot.
bool AdoptRoomRules(const OnlineLobby &room);
void RoomFollowRules(const GameRoomSnapshot &snap);
const std::vector<RulesetChoice> &RulesetChoicesShown(const State &st);
ModRuleset RulesetShown(const State &st);
// The civilization sets a new room starts with for this Rules entry (see CivSetsDefault).
std::vector<std::string> DefaultCivSets(const ModRuleset &choice);
std::string RulesetLabel(const std::vector<RulesetChoice> &choices, const ModRuleset &ruleset);
void ChooseRuleset(int item);
void ChooseRulesetInRoom(const ModRuleset &picked);
void Predict(int kind, int index, int value);
bool SeatTakeable(const GameRoomSlot &s);
bool BonusesDisabled(const GameRoomSnapshot &g);
void ApplySeatDisplay(GameRoomSnapshot &g);
int RaceIdToCombo(int id);
void ApplySaveLook(GameRoomSnapshot &g);
bool RaceEditable(const GameRoomSnapshot &g, const GameRoomSlot &s, bool load);
bool LocalReady(const GameRoomSnapshot &g);
std::string RoomConfigKey(const OnlineLobby &l);
bool SlotFrozen(const GameRoomSnapshot &g, const GameRoomSlot &s);
bool RoomActionFrozen(const GameRoomSnapshot &g, int action, int arg);
void RedirectReplacedRaces(GameRoomSnapshot &g);
// The slots whose civilization the room's sets do not allow (they go back to Random); a guest resets and tells its own.
std::vector<int> DisallowedRaceSlots(const GameRoomSnapshot &g);
void ResetDisallowedRaces(GameRoomSnapshot &g);
void ApplyPredicted(GameRoomSnapshot &g, std::vector<State::Predicted> &list);
typedef unsigned(__fastcall *GameMenuMsg_t)(void *dlg, void *edx, int *msg);

extern GameMenuMsg_t g_origGameMenuMsg;
struct UserQuitState {
	DWORD tick = 0;
	int id = 0;
};
extern UserQuitState g_userQuit;
unsigned __fastcall HookGameMenuMsg(void *dlg, void *edx, int *msg);
void LeaveGameRoom();
// The game thread, as the menus close for a game of the player's own with their room kept behind them: the room is left, as a ranked
// search is stopped.
void LeaveRoomForGame();
bool SlotChangeBlocked(int slot, int newType);
void AbortJoin();
void DoAction(int action, int arg);
void PaintField(Painter &p, const State &st, int x, int y, int w, int h, const std::string &text, const std::string &placeholder,
	bool focused, int action, bool secret = false, int buttonsW = 0);
bool PaintAvatar(Painter &p, int x, int y, int size, uint64_t id);
std::string SaveSlotNameFromOptions(const std::string &opts, int i);
uint64_t MemberIdByName(const State &st, const std::string &name, bool skipMe = false);
// The argument of kProfile says where the player was clicked.
const int kProfileLobbySlot = 0, kProfileLobbyName = 0x1000, kProfileRoomSlot = 0x2000;
uint64_t PlayerOfProfile(int arg);
void ProfileHotspot(ui::Painter &p, const State &st, int x, int y, int w, int h, const std::string &name, int arg);
// A player's name drawn at (x, y) in a box w wide: a click on it opens their Steam profile, and it is underlined under the pointer.
// Only a person's account (not a staging test player's).
// Smooth lines with round ends, for the small icons: each is x0, y0, x1, y1 in a box `size` wide whose corner is (x, y).
struct Stroke {
	float x0, y0, x1, y1;
};
void PaintStrokes(Painter &p, int x, int y, int size, const std::vector<Stroke> &strokes, float width, COLORREF c);
void SteamProfileHotspot(ui::Painter &p, int x, int y, int w, int h, const std::string &name, uint64_t id, int mx, int my);
// The voice chat's loudspeaker after the name of a player of the room: while they talk, always once muted, and with the pointer `over` their
// row or card; a click mutes them. VoiceMarkRoom is the width it takes now, 0 while it is not shown.
const int kVoiceMarkW = 34;
int VoiceMarkRoom(const State &st, uint64_t who, bool over);
// In the room, with nothing open over it nor another field in use, Tab talks when it is the voice chat's key: it does not go through the
// buttons.
bool TabTalks(const State &st);
void PaintVoiceMark(ui::Painter &p, const State &st, int x, int cy, uint64_t who);
// The ranked search's ring: a faint track and an arc turning round it, centred on (cx, cy).
void PaintSearchRing(Painter &p, float cx, float cy, float radius, float width, COLORREF c, DWORD tick);
void PaintHeader(Painter &p, const State &st);
void PaintPassPrompt(Painter &p, const State &st);
void PaintList(Painter &p, const State &st);
void PaintRanked(Painter &p, const State &st);
void PaintCreate(Painter &p, const State &st);
// The first visit to Ranked or Tournaments of a player who is not linked offers to link the account (see LeagueOfferLinkNow).
void OfferLink();
// The offer is on screen: over Ranked or Tournaments, outside a room, while the account is still not linked.
bool LinkOfferShown(const State &st);
void PaintLinkOffer(Painter &p, const State &st);
std::map<std::string, std::string> PublishedOptions(const State &st);
std::string RoomOptionText(const State &st, int id, const char *published);
// The league's id of the room's random map type ("coastal"): the one behind the host's choice, else the one its text names; empty
// when neither says.
std::string RoomRandomMapType(const State &st);
// Whether the list of map types of the room is open, the type of one of its items (empty when it is not a random map) and the item under the mouse.
const GameRoomOption *OpenMapTypes(const State &st);
std::string MapTypeOfItem(const GameRoomOption &o, int item);
int HoveredMapType(const Painter &p, const State &st);
std::string RoomMapLabel(const State &st);
void PaintGameTab(Painter &p, const State &st, int x, int y, int w, int h);
// What an option of a match does, by its name in English; "" for one it does not know.
const char *RoomOptionHelp(const char *label);
void PaintMapThumb(Painter &p, const State &st, int x, int y, int size, bool markers);
std::string RoomNotice(const State &st, COLORREF &color);

const int kRoomTeams = kTeamCount;
COLORREF TeamColor(int team);

// What the room screen asks of the room that the game does not do yet; mpui_room_link.cpp keeps them together.
void SetTeamTo(int slot, int team);
int CountdownLeftMs();
void RenameRoom(const std::string &name);
void StartRoomCountdown();
bool IsReadyUltimatumRoom(const State &st);
bool CanRequestRoomReady(const State &st);
void RequestRoomReady(const State &st);
int RoomReadyUltimatumLeftMs(const State &st);
void TickRoomReadyUltimatum();
extern ListGeom g_syncGeomOut;
void PaintSyncConfirm(Painter &p, const State &st);
void PaintSyncProgress(Painter &p, const State &st);
void PaintScenarioPicker(Painter &p, const State &st);
void PaintRejoin(Painter &p, const State &st);
void PaintRecover(Painter &p, const State &st);
void PaintSearch(Painter &p, const State &st);
COLORREF PlayerColor(const GameRoomSnapshot &g, int index);
bool RaceSeparator(const std::vector<std::string> &names);
int RaceRealIndex(const std::vector<std::string> &names, int shown);
// A slot's civilization is two dropdowns, Mod and Civilization, when the room offers more than one mod: RoomPicks says which (none: the
// Civilization dropdown alone lists everything, as before). SlotMod is the mod the slot is on, -1 for Any.
CivPicks RoomPicks(const GameRoomSlot &s);
int SlotMod(const CivPicks &picks, const GameRoomSlot &s);
// The dropdown item the slot takes when the player picks row `arg` of its Civilization or Mod dropdown.
int RacePickedItem(const GameRoomSlot &s, int arg);
int ModPickedItem(const GameRoomSlot &s, int arg);
std::vector<std::string> DropItems(const State &st, int &sel);
int ClampDropScroll(int scroll, int count);
extern RECT g_dropAnchor;
void Combo(Painter &p, const State &st, int x, int y, int w, int h, const std::string &text, int kind, int index, bool enabled);
void PaintDropList(Painter &p, const State &st);
void PaintChatLog(Painter &p, const State &st, int x, int y, int w, int h);
// The panel of emojis and gestures is open over a room that shows its chat.
bool EmojiPanelShown(const State &st);
// Where the chat's field and its buttons were painted in this frame, in design units.
struct ChatRow {
	int x = 0, y = 0, w = 0, h = 0, fieldW = 0, sendW = 0;
};
void EmojiPanelUnder(Painter &p, const ChatRow &row);
void PaintRoomEmojiPanel(Painter &p, const State &st);
// The longest line of the room's chat, in bytes.
const size_t kRoomChatBytes = 200;
// Those the room's chat can be written to: everyone, the player's allies when there are any, and each of the others.
struct ChatRecipient {
	int scope = 0;
	uint64_t id = 0;
	std::string name;
	COLORREF ink = ui::pal::text;
};
std::vector<ChatRecipient> ChatRecipients(const State &st);
// The place in that list of who is chosen, or -1 once they are gone.
int ChatRecipientChosen(const State &st, const std::vector<ChatRecipient> &all);
// The members of the room with the player's team, without the player.
std::vector<uint64_t> RoomAllies(const State &st);
// The player's colour in the room (0xRRGGBB).
uint32_t OwnChatColor(const State &st);
void PaintScreen(Painter &p, const State &st);
std::string &FocusedText();
int FieldOfAction(int action);
int ActionOfField(int field);
void FocusField(int field);
void TabStep(bool back);
void FieldKey(UINT msg, WPARAM wp);
void PaintPickCombo(Painter &p, const State &st, int x, int y, int w, int h, const std::string &text);
// The scenarios of the room's selector: the mod's own list, read in the background (the game's selector reads them only when one is
// chosen). PickView's indexes and pickSel are positions in it.
std::vector<CupScenario> PickScenarios();

// What the room's selector and the cup's map chooser share (mpui_scenarios.cpp). A seat's colour on the map: the room's player in it, or
// the map's own when it is empty.
typedef std::function<COLORREF(const MapPlayer &)> ScenarioSeat;
constexpr int kScenarioRowH = 56;
std::string ScenarioOriginLine(const CupScenario &s);
std::string ScenarioSizeLine(const std::string &path);
// The picture of a scenario, with the human starts when asked; an empty path draws a random map's dots.
// A map's picture still being read: a shimmering square with the red loading circle in its middle.
void PaintScenarioThumb(Painter &p, const std::string &path, int x, int y, int size, bool starts, const ScenarioSeat &seat = ScenarioSeat());
// rows (indexes into list) that match the search, in the order chosen: 0 name, 1 players, 2 size.
std::vector<int> ScenarioOrder(const std::vector<CupScenario> &list, const std::vector<int> &rows, const std::string &search, int sort);
// The search field and the order menu over the list; both screens keep them in pickSearch and pickSort.
void PaintScenarioToolbar(Painter &p, const State &st, int x, int y, int w, int h);
void PaintScenarioRow(Painter &p, const CupScenario &s, int x, int y, int w, int h, bool on, bool hot, const std::string &tag, COLORREF tagInk, bool warn,
	COLORREF tagBack = RGB(40, 80, 44));
// A seat's player name after its civilization, empty for none.
typedef std::function<std::string(const MapPlayer &)> ScenarioSeatName;
// Each seat of a scenario with its colour and civilization, in columns, down to bottom; the y under the last line.
int PaintScenarioPlayers(Painter &p, const ::MapPreviewData &d, int x, int y, int w, int bottom, int columns, const ScenarioSeat &seat,
	const ScenarioSeatName &who = ScenarioSeatName());
// The chosen scenario: its picture with the starts, its lines (and the extra ones), each seat's civilization, a note and its own text.
void PaintScenarioCard(Painter &p, const CupScenario &s, int x, int y, int w, int h, const std::vector<std::string> &extra, const std::string &note, COLORREF noteInk,
	const ScenarioSeat &seat);
std::vector<int> PickView(const State &st);
bool PickInUse(const State &st, int index);
void PickMove(WPARAM key);
int PickRowsShown();
void OpenMpMenu(bool checkRecover);
// Locked. After OpenMpMenu from the main menu: the section its Multiplayer submenu asked for (MpUiOpenSection), or the rooms.
void ApplyOpenSection();

// The ranked tab (mpui_ranked.cpp, mpui_paint_ranked.cpp, mpui_paint_result.cpp).
void RankedAction(int arg);
// Under g_lock at the start of every frame of the screen: reads the queue and opens the result when one comes.
void RankedFrame();
// Every frame on the game thread, under g_lock, open screen or not: calls the player when a match is found, makes or joins the room of a
// ranked match, fixes its options and keeps strangers out.
void RankedGameThreadTick();
// A ranked game just ended and its result has not opened yet: the main menu stays hidden meanwhile.
bool RankedReturnPending();
// The player left the room of their ranked match by hand: it is not made or joined again by itself.
void RankedRoomLeftByUser();
// The room is the Steam room of a ranked match: its options, slots and seats are the server's.
bool RankedRoomLocked(const State &st);
// A ranked game of the list of rooms.
bool RankedLobby(const OnlineLobby &g);
// Whether the room gives its players the colours of their teams: the host's choice, which the guests read from the room; never in the
// room of a saved game, whose colours are the save's.
bool TeamColorsOn(const State &st, const GameRoomSnapshot &g);
// A slot's own colour (0xRRGGBB), 0 when it has the game's: the host's or an offline room's table, the room's for a guest.
uint32_t CustomColorOf(const State &st, const GameRoomSnapshot &g, int slot);
// What a slot looks like: its own colour, else the game's.
COLORREF SlotColor(const State &st, const GameRoomSnapshot &g, int slot);
// The host takes the guests' colours and publishes them; every PC hands the room's colours to the match that starts next.
void CustomColorsStep(State &st, const GameRoomSnapshot &g);
// Takes the wheel's colour for the slot of the colour menu, when no other player's is too close; false otherwise.
bool UseCustomColor(State &st, int slot, uint32_t rgb);
// A colour of the twelve for a slot: its own colour goes.
void ClearCustomColor(State &st, int slot);
// While it is on, sets this PC's slots to the colours of their teams, one try every half second.
void TeamColorsStep(State &st, const GameRoomSnapshot &g);
bool RankedRoomAction(int action, int arg);
// The hub (linked account) and the full leaderboard; false when the account is not linked and the tab shows the link card.
bool PaintRankedTab(Painter &p, const State &st);
// The pill of the search in the header, between `left` and `right`: shorter where the room is short.
void PaintRankedPill(Painter &p, const State &st, int right, int left);
// The summary's coins, one for each civilization, and the window of one with the way up of its levels (mpui_paint_mastery.cpp).
void PaintMasteryGrid(Painter &p, const State &st, const LeagueMeView &me, int x, int y, int w, int h);
void PaintMasteryDialog(Painter &p, const State &st);
// "Report a problem" with a ranked game: the dialog over the tab, its text field, and sending it.
void PaintRankedDispute(Painter &p, const State &st);
// The season is played with other content: switching to the profile that has it, or which one to activate.
void PaintRankedContent(Painter &p, const State &st);
std::string &RankedFieldText();
void RankedFieldEnter();
// The result screen over the whole lobby, with its own header.
void PaintRankedResult(Painter &p, const State &st);
// "How it works" (mpui_paint_guide.cpp), and its ladder of the ranks, `mine` lit, which the tab also shows before the account is linked.
void PaintRankedGuide(Painter &p, const State &st);
void PaintRankLadder(Painter &p, const State &st, int x, int y, int w, int h, const LeagueRanked &rk);
// The full leaderboard's filters, the card of the player picked and the season's ceremony (mpui_ranked_seasons.cpp): the arguments from
// kRkArgEnd, the page with the filters, the season's menu, and the ceremony, which opens once over Multiplayer after a season closes.
void RankedSeasonAction(int arg);
void RankedBoardAsk(int offset, bool aroundMe);
// The page of the history before the one shown, or the next.
void RankedHistoryTurn(int page);
int RankedBoardRowsFor(const State &st);
int RankedBoardRows();
std::vector<std::string> RankedSeasonItems(const State &st, int &sel);
void RankedSeasonPick(int index);
void RankedSeasonsFrame();
void PaintCeremony(Painter &p, const State &st);
// A small mark for the header of a ranked room; returns how wide it came out.
int PaintRankedMark(Painter &p, const State &st, int x, int y, int h);
// The 2v2 (mpui_ranked_team.cpp): the queue's name ("1 vs 1", "2 vs 2", translated), the duo in the rank card (the two
// players side by side, or the place of the one to invite), its dialog to invite a friend, what their buttons do, and the duo's notices in any menu.
std::string RankedQueueLabel(const std::string &queue);
void PaintRankedDuo(Painter &p, const State &st, const LeagueDuoView &duo, int x, int y, int w, int h);
void PaintRankedInvite(Painter &p, const State &st);
void RankedTeamAction(int arg);
void RankedTeamGameThreadTick();
// The match found of a 2v2: both teams with their four players, who accepted, and how even it is.
void PaintSearchTeam(Painter &p, const State &st);
// A ranked room starts only with all the players of the match, and a 2v2's with each in the side of the ticket.
StartBlock RankedStartBlocker(const State &st, const GameRoomSnapshot &g);
// After Accept, the panel of the match found stays up while its room is made or entered and waits under it (as a cup's match page): the
// player chooses their civilization and colour there, is made ready, and sees the start. Off once the game starts, outside the Ranked tab,
// and for a match whose panel the player put away (RankedScreen::panelOff).
bool RankedPanelOpen(const State &st);
// The room of the ranked match is under its panel: its own screen is not shown.
bool RankedRoomHidden(const State &st);
// A ranked room whose match is over or called off: it is only being left, and nothing of it is shown meanwhile.
bool RankedRoomLeaving(const State &st);
// The room of a battle between two clans says so in its "mode", as those of the 2v2 do.
constexpr const char *kClanWarRoomMode = "Clan war";
bool ClanWarLobby(const OnlineLobby &g);
// The player pressed Ready (or Not ready) on the room's own screen: the ranked panel keeps it as theirs.
void RankedReadyPressed();
// The bottom of the panel while the match's room is made and played from it: the civilization and colour, Ready, Cancel match and the room's
// own screen; `by` is its top, about 120 high.
void PaintRankedPanelFoot(Painter &p, const State &st, int dx, int dw, int by);
// A player of the match as the room has them: 2 ready, 1 in the room, 0 not in it yet.
int RankedRoomStateOf(const State &st, uint64_t id);
extern std::atomic<bool> g_menuRefresh;
extern std::atomic<HWND> g_wakeWnd;
void RunMenuRefresh(void *dlg);

}

using namespace mpui_impl;

void __fastcall HookLobbyUpdate(void *self);
struct HostAfterGameState {
	std::string savePath;
	DWORD time = 0;
};
extern HostAfterGameState g_hostAfter;
void StepSaveMap(const GameRoomSnapshot &snap);
std::vector<RoomSetup> ReadRoomSetups();
// The typed name without the spaces around it.
std::string SetupName(const std::string &typed);
// The saved setup the host's room has now, or -1.
int MatchRoomSetup(const State &st);
// Under that name: one already saved with it is replaced.
void SaveRoomSetup(State &st, const std::string &name);
void DeleteRoomSetup(State &st, const std::string &name);
void StartRoomSetup(State &st, const RoomSetup &s);
void StepRoomSetup(State &st, const GameRoomSnapshot &g);
std::string EncodeHostSetup(const State &st);
bool DecodeHostSetup(const std::string &text, RoomSetup &setup);
bool CanTransferHost(const State &st);
bool StepHostRoom(State &st, bool active);
bool HostRoomReconnecting(const State &st);
uint32_t RoomOwnerAddress(const State &st);
bool HostReconnectMayStart(const State &st);
bool RetryHostRoomConnection(State &st);
void CancelHostRoomReconnect(State &st);
void PaintHostChoices(Painter &p, const State &st);
void ChooseHost(State &st, int row);
void PaintSetupPrompt(Painter &p, const State &st);
void PaintSetupLoad(Painter &p, const State &st);
extern std::vector<uint32_t> g_bg;
bool MainMenuOnTop();
void WakeGameThread();
