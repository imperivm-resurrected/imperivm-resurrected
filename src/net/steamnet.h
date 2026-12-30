// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <map>
#include <memory>
#include <vector>

#include "core/friendorder.h"
#include "net/roomcontent.h"

struct OnlineMod {
	std::string id, name, version;
	bool gameplay = true;
	int kind = 2;
	uint64_t bytes = 0;
	bool redistributable = false;
	uint64_t gbId = 0;
	uint64_t gbFile = 0;
	std::string copyKey;
	// The ruleset of this package the room mounts: its id, its name for the player and the start of its gameplay hash. Empty if none.
	std::string layer, layerName, layerKey;
};

struct OnlineSlot {
	int type = 0;
	std::string name;
	// 1 to 4; 0 without a team, or when the host's version does not tell it.
	int team = 0;
	// Defeated in the match under way.
	bool out = false;
};

// The ids the room list gives the rooms of the local network: no Steam lobby has them.
constexpr uint64_t kLanLobbyIdBase = 0x4C414E0000000000ull;

struct OnlineLobby {
	uint64_t id = 0;
	// A room of the game's own local network (lanbeacon.h), without Steam: its host's IPv4 (network order). Its id is kLanLobbyIdBase + it.
	bool lan = false;
	uint32_t lanIp = 0;
	bool kickedMe = false;
	std::string name, host, map, mode;
	std::string gameplayKey;
	// Start of the gameplay hash alone (the key also covers the civilization table). Empty in rooms of older versions.
	std::string contentKey;
	std::string scenModId, scenModVersion, scenModName;
	bool scenSimple = false;
	bool scenShareable = false;
	uint64_t scenGbId = 0;
	uint64_t scenMapSize = 0;
	int players = 0, maxPlayers = 0;
	bool password = false;
	std::string passwordHash;
	int visibility = 0;
	bool hosting = false;
	bool playing = false;
	std::string cams;
	uint64_t owner = 0;
	bool friendHost = false;
	// A Steam friend who is in the room and is not its host (the room was found through them): their name.
	std::string friendIn;
	std::string optionsText;
	unsigned rules = 0;
	std::string civSets;
	// The id of the package that is the room's ruleset when it has no ruleset of its own (see DecodeModList); empty otherwise.
	std::string rulesetPackage;
	std::string saveName;
	std::vector<std::string> playerNames;
	// SteamIDs in the order of playerNames; empty in rooms made with versions before 1.0.3.
	std::vector<uint64_t> playerIds;
	std::vector<OnlineSlot> slots;
	std::vector<int> saveColors;
	// The host gives every player the colour of their team ("tcol").
	bool teamColors = false;
	// The colours the players picked outside the game's twelve, per slot (0xRRGGBB, 0 for none): "pcolors".
	std::vector<uint32_t> customColors;
	std::vector<int> saveRaces;
	std::vector<OnlineMod> mods;
	int optionalMods = 0;
	int myNumber = 0;
	bool modsRequiredOnly = false;
	std::string version, rulesLevel;
	// The SHA-256 of the host's mod DLL ("irbuild"); empty for a room of a build from before the check.
	std::string build;
	bool spectate = false;
	uint64_t specLobby = 0;
	bool specOnly = false;
	int spectators = 0;
	int watching = 0;
	int specDelay = 0;
	// Unix seconds at the start of the match ("t0"). Hosts with the Steam server clock use it.
	long long started = 0;
	// When the host started the game, in milliseconds since 1970 ("t0ms"): the same for every player, for the league's report.
	long long startedMs = 0;
	// "irm": what a ranked or tournament room is for the league server, "ranked:<id>" or "tournament:<id>".
	std::string leagueTag;
	// The same for the list of rooms only, where a ranked game shows through its spectators' room ("irs"): that room has no "irm", which
	// would have those who watch taken for its players.
	std::string listTag;
	// "drop" = "ai": the game is under the league's drop rules (the AI plays for whoever drops while they come back). The spectators'
	// room copies it, so a broadcast replays the drops as the game ran them.
	bool dropAi = false;
};

// Wall time since this match started, or -1 when the room has no known game clock.
long long NetLobbyElapsedMs(const OnlineLobby &lobby);

struct OnlineMember {
	uint64_t id = 0;
	std::string name;
	int number = 0;
	std::string route;
	bool owner = false;
	bool me = false;
	int receiving = -1;
	uint64_t receivingBytes = 0;
	bool typing = false;
};

struct OnlineChatLine {
	uint64_t id = 0;
	std::string who, text;
	int minute = 0;
	// GetTickCount when it arrived.
	uint32_t at = 0;
	bool system = false;
	// A system line saying that a patron joined. Join lines also carry the id and name of who joined.
	bool patron = false;
	// Who it is for (ChatScope of game/chatlog.h), and in the player's own private lines, the name of who it went to.
	int scope = 0;
	std::string to;
};

struct OnlineHostTransfer {
	uint64_t from = 0, to = 0;
	std::string key, setup;
	bool oldHostClosed = false, retry = false;
};

struct OnlineRoom {
	OnlineHostTransfer transfer;
	uint64_t id = 0;
	uint64_t readyUltimatumUntil = 0;
	unsigned readyUltimatumSeq = 0;
	int bannedPresent = 0;
	OnlineLobby info;
	std::vector<OnlineMember> members;
	std::vector<OnlineMember> restarting;
	std::vector<OnlineChatLine> chat;
	uint32_t chatSerial = 0;
	bool owner = false;
	bool contentSync = false;
};

struct OnlineCreateSettings {
	std::string name, map, mode, password, civSets;
	int maxPlayers = 4;
	// 0 public, 1 friends only, 2 unlisted: entered by its id only (a ranked match's room), never shown in the list of rooms.
	int visibility = 0;
	bool spectators = true;
	int specDelay = 30;
	// A ranked or tournament room: its "irm" data for the league ("ranked:<id>" or "tournament:<id>"), and who may watch it: -1 the
	// room's own visibility, 0 everyone, so the game of a private room still shows in the list for spectators.
	std::string leagueTag;
	int specVisibility = -1;
};

void StartSteamOnline();
bool SteamOnlineReady();
// Steam says that this computer has no connection to it (it takes a while to notice).
bool SteamDisconnected();
std::string SteamOnlineStatus();
std::string SteamOnlinePlayerName();
std::vector<std::string> SteamSeenNames();
uint64_t SteamOwnId();

struct OnlineAvatar {
	int width = 0, height = 0;
	// The large picture (184 px); the medium one (64 px) stands in while Steam is still bringing it.
	bool large = false;
	std::vector<uint32_t> bgra;
};
// The one of an animated avatar changes as it moves: asked for again at every paint, never kept.
std::shared_ptr<const OnlineAvatar> SteamAvatar(uint64_t id);

void SteamRefreshLobbies();
bool SteamLobbiesLoading();
void SteamRequestLobbyData(uint64_t id);
unsigned SteamLobbyDataSerial(uint64_t id);
uint64_t SteamTakeResync();
std::vector<OnlineLobby> SteamLobbies();

struct OnlineModDownload {
	bool active = false, done = false, failed = false;
	std::string error;
	uint64_t got = 0, total = 0;
	std::map<std::string, std::string> installed;
};
void SteamRequestMods(const std::vector<OnlineMod> &mods);
OnlineModDownload SteamModDownload();
void SteamSetRejoin(uint64_t lobby);
void SteamResetModDownload();

struct OnlineMapStatus {
	int state = 0;
	bool ready = false;
	bool needsPack = false;
	std::string name, error, packName;
	uint64_t got = 0, total = 0;
};
void SteamPublishScenario(const std::string &path);
OnlineMapStatus SteamMapStatus();
void SteamPublishSave(const std::string &file, const std::string &name);
OnlineMapStatus SteamSaveStatus();

void SteamCreateLobby(const OnlineCreateSettings &s);
void SteamJoinLobby(uint64_t id, const std::string &password, bool forContentSync = false);
bool SteamPasswordMatches(const OnlineLobby &lobby, const std::string &password);
void SteamLeaveLobby(uint32_t onlyIfMembership = 0);
uint32_t SteamMembership();
OnlineRoom SteamCurrentRoom();
// The name of the current Steam room, without copying the whole room; empty outside one.
std::string SteamCurrentRoomName();
// The owner renames its Steam room (lobby data "name", mirrored to the spectator room). False when it owns none.
bool SteamRenameRoom(const std::string &name);
// The chat line for a patron who joined, once their lookup has finished. Dropped if the room has changed since.
void SteamAddPatronJoined(uint64_t room, uint64_t id, const std::string &name);
// Why this game cannot play in a room of another version, rules level or build of the mod (the SHA-256 of its DLL); empty when it can.
// A room that announces no build is judged by its version alone.
std::string SteamVersionMismatch(const std::string &roomVersion, const std::string &roomRulesLevel = std::string(), const std::string &roomBuild = std::string());
std::vector<std::string> SteamMissingScenario();
std::string SteamScenarioModName();
void SteamReportDownloadProgress(uint64_t got, uint64_t total);
void SteamSendChat(const std::string &text);
// Only to those members of the room, straight to each of them; `scope` is kChatAllies or kChatPrivate, `toName` who a private one is for.
void SteamSendChatTo(const std::vector<uint64_t> &to, int scope, const std::string &toName, const std::string &text);
// Tells the others in the Steam room that this player started or stopped writing in its chat.
void SteamSendTyping(bool on);
void SteamInviteFriends();
// The players whose invitation needs no answer: the others of the player's ranked match, whose room this computer enters by itself. Their
// invitation is neither told nor sounded. Empty to stop.
void SteamQuietInvitesFrom(const std::vector<uint64_t> &players);
// In the Steam overlay, or in the Steam client when the overlay is off.
void SteamOpenProfile(uint64_t id);
// The Steam chat with a player, in the overlay or in the Steam client when the overlay is off.
void SteamOpenChat(uint64_t id);
// The player's Steam friends (at most 500), as last read: the first call, and any a minute later, read them again in the background.
std::vector<uint64_t> SteamFriendIds();
// A Steam friend with their name, whether they are playing this game now, and what Steam shows of them.
struct SteamFriendInfo {
	uint64_t id = 0;
	std::string name;
	bool inGame = false;
	FriendPresence presence = FriendPresence::Offline;
};
// The same friends with their names, as last read, in the order of FriendListBefore: a call 10 s after the last read reads them again in the
// background, so a list on screen follows who comes into the game.
std::vector<SteamFriendInfo> SteamFriendsInfo();
// A web page in the Steam overlay's browser, on its own over the game until the player closes it; in the default browser when
// the overlay is off or Steam is not running. Only http and https addresses.
void SteamOpenWebPage(const std::string &url);
void SteamSetHosting(bool hosting);
void SteamOfferHost(uint64_t room, uint64_t player, const std::string &setup);
void SteamRetryHostTransfer(uint64_t room, const std::string &key);
void SteamHostRoomClosed(uint64_t room, const std::string &key);
void SteamFinishHostTransfer(uint64_t room, const std::string &key);
void SteamSetPlaying(bool playing);
void SteamPublishWatchers(int count);
int SteamRoomWatchers();
void SteamKick(uint64_t member);
struct NetPeerStat {
	uint64_t id = 0;
	std::string name;
	int number = 0;
	bool connected = false;
	bool relay = false;
	int ping = -1;
	float quality = -1;
	float inKBs = 0, outKBs = 0, inPkts = 0, outPkts = 0;
};
std::vector<NetPeerStat> SteamNetStats();
void SteamRequestSeat(int slot);
bool SteamTakeSeatRequest(uint64_t &member, int &slot);
void SteamSendSwap(uint64_t to, const std::string &text);
void SteamSetMemberLimit(int n);
bool SteamTakeSwap(uint64_t &from, std::string &text);
bool SteamTakeKicked();
bool SteamTakeJoinRefused();
bool SteamTakeWrongPassword();
bool SteamTakeCreateFailed();
// The local player's camera to the room's other members, with its zoom in thousandths (0: the game's own view) and the match's clock: for
// the saved games and for the spectators.
void SteamBroadcastCamera(int player, int x, int y, int zoom, uint32_t clock);
uint64_t SteamPovRoom(uint64_t &host);
void SteamSendPlayerPov(uint64_t host, uint64_t match, const std::string &wire);
void SteamPublishOptions(const std::string &text);
void SteamPublishRules(unsigned rules);
void SteamPublishCivSets(const std::string &value);
void SteamPublishSlots(const std::string &text);
// The host, during the match: the lines of the slots whose player is defeated, from 0 and with commas.
void SteamPublishDefeated(const std::string &lines);
void SteamPublishSaveColors(const std::string &text);
void SteamPublishTeamColors(bool on);
// A guest asks the host for its own colour in a slot (0 goes back to the game's); the host publishes them all.
void SteamRequestColor(int slot, uint32_t rgb);
bool SteamTakeColorRequest(int &slot, uint32_t &rgb);
// The host: every slot's own colour, as "rrggbb" per slot separated by commas (empty for none).
void SteamPublishCustomColors(const std::string &text);
// The host sends the start countdown (ms >= 0) or its cancellation (ms < 0) to the other members of its Steam room. False when
// this PC is not the owner of a Steam room.
bool SteamSendRoomCountdown(unsigned seq, int ms);
// The owner publishes a 30-second ready deadline, or clears it with a negative duration.
bool SteamSendReadyUltimatum(uint64_t room, unsigned seq, int ms);
// The owner's publication succeeded for this request. A failed publication must never cause a kick.
bool SteamReadyUltimatumPublished(uint64_t room, unsigned seq);
// Milliseconds left on the published clock, 0 for the owner at expiry, -1 when no warning is showing.
int SteamReadyUltimatumLeftMs(uint64_t room);
std::string SteamTakeNotice();
std::string SteamOwnGameplayKey();
// The host's room says again what content it needs (the "mods" line, the key and the hash key), after its rules were switched in place.
void SteamRepublishContent();
RoomContent SteamRoomContent(const OnlineLobby &lobby, const std::string &ownKey, bool strictMap = false, bool watching = false);
void SteamLeaveForContent(bool strictMap = false);

void SteamRejoinSend(uint64_t peer, uint8_t type, const std::string &data);
void SteamRejoinAllow(uint64_t peer);
void SteamRejoinJoin(uint64_t lobby);
int SteamRejoinJoinFailed();
void SteamRejoinJoinEnd();
uint64_t SteamRejoinLobby();
int SteamLobbyNumberOf(uint64_t id);

void SteamSetSpectators(bool allow, int delaySeconds);
bool SteamSpectatorsOpen(int &delaySeconds);
long long SteamGameStartedAt();
// The host's start of the game being played, in milliseconds since 1970: this computer's own when it hosts, the room's otherwise.
// 0 until the room says it.
long long SteamGameStartedAtMs();
std::vector<uint64_t> SteamSpectatorIds();
void SteamSpectatorSend(uint64_t peer, uint8_t type, const std::string &data);
void SteamResetStaleSession(uint64_t peer);
// Enters the Steam lobby of the current room again: a connection that was cut may have taken this computer out of it without saying so.
void SteamRenewRoom();
void SpectatorOnSteamMessage(uint64_t peer, uint8_t type, const std::string &data);
