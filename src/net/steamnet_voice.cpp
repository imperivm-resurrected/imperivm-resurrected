// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include "net/voice.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "addr/state.h"
#include "addr/world.h"
#include "core/config.h"
#include "core/guard.h"
#include "core/leagueseats.h"
#include "core/log.h"
#include "core/uiport.h"
#include "game/controls.h"
#include "game/gamelayout.h"
#include "hooks/displaymode.h"
#include "hooks/dmshim.h"
#include "hooks/gamestate.h"
#include "hooks/microphone.h"
#include "net/rejoin.h"
#include "net/spectator.h"
#include "net/steamnet_internal.h"
#include "net/voicecodec.h"
#include "net/voicelogic.h"
#include "net/voicemix.h"

using namespace steamnet_impl;

namespace {
constexpr int kSeats = layout::kPlayerCount;
// Longer than the second the game thread may take between two ticks in the background.
constexpr DWORD kFreshMs = 3000, kWakeMs = 500;
constexpr DWORD kPeopleMs = 100, kPollMs = 40;
// Said before the microphone was loud enough, and sent when it is: the start of the first word.
constexpr DWORD kPrerollMs = 200;
// What fits in a packet.
constexpr size_t kMaxSamples = (voice::kMaxVoice - voice::kCodecHead) * 2;
constexpr DWORD kTestMs = 500, kMicShownMs = 2500;
// From here on it is a voice and not the noise of the room, for its level.
constexpr int kVoiceLoudness = 20;
enum Mode { kModeOff, kModeKey, kModeOpen };

struct SeatFacts {
	voice::Seat seat;
	int number = 0;
	std::string name;
	uint32_t rgb = 0;
};

// What the game thread says for the Steam thread to go by.
struct Facts {
	DWORD at = 0;
	voice::Place place;
	int local = -1;
	std::array<SeatFacts, kSeats> seats;
	unsigned short keys[2] = {};
	bool writing = false;
	std::string microphone;
};

// Whom the player talks to and hears.
struct Person {
	uint64_t id = 0;
	int seat = -1;
	std::string name;
	uint32_t rgb = 0;
	// How loud they are now, 0 to 100; -1 while it is not known.
	int level = -1;
};

struct Shown {
	bool available = false;
	voice::Scope scope = voice::Scope::None;
	bool talking = false;
	// The microphone always on, turned off by its key until the game closes, and when that last changed.
	bool micOff = false;
	DWORD micAt = 0;
	Person me;
	std::vector<Person> people, speaking;
};

std::mutex g_mx;
Facts g_facts;
Shown g_shown;
std::set<uint64_t> g_muted;
std::string g_testMicrophone;
std::atomic<DWORD> g_testAt{0};
std::atomic<bool> g_testGate{false};
std::atomic<int> g_testLoudness{-1};

struct RawSeat {
	bool human;
	int state;
	unsigned enemies, color;
	uint32_t address;
	char name[64];
};

struct RawGame {
	bool game, map, replay;
	int local;
	RawSeat seats[kSeats];
};

bool ReadGame(RawGame &out)
{
	__try {
		const char *game = *reinterpret_cast<const char *const *>(addr::kGame);
		out.game = game != nullptr;
		if (!game) return true;
		out.map = *reinterpret_cast<const void *const *>(addr::kMap) != nullptr;
		out.replay = reinterpret_cast<int(__cdecl *)()>(addr::kIsDemoPlayback)() != 0;
		const char *local = layout::LocalPlayer(game);
		out.local = local ? Field<int>(local, layout::kPlayerId) : -1;
		const char *settings = *reinterpret_cast<const char *const *>(addr::kGameSettings);
		for (int i = 0; i < kSeats; i++) {
			const char *p = layout::PlayerAt(game, i);
			RawSeat &s = out.seats[i];
			const char *name = layout::StringChars(p + layout::kPlayerName);
			const size_t n = std::min<size_t>(layout::StringSize(p + layout::kPlayerName), sizeof(s.name) - 1);
			if (name && n) memcpy(s.name, name, n);
			s.state = Field<int>(p, layout::kPlayerState);
			s.human = s.name[0] && Field<int>(p, layout::kPlayerControl) == 0 && (s.state != 0 || Field<int>(p, layout::kPlayerActive) != 0);
			s.enemies = Field<unsigned>(p, layout::kPlayerEnemies);
			s.color = Field<unsigned>(p, layout::kPlayerColor);
			// The addresses of the players in the room, one for each.
			s.address = settings ? Field<uint32_t>(settings, 0xdc8 + 4 * i) : 0;
		}
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

// All of this is the Steam thread's.
struct Peer {
	voice::Order order;
	voice::Rate rate;
	int slot = -1;
	DWORD heardAt = 0;
	bool talking = false, greeted = false;
};

struct Recorded {
	DWORD at = 0;
	std::vector<int16_t> pcm;
};

struct Pump {
	bool started = false, off = false;
	Facts facts;
	voice::Scope scope = voice::Scope::None;
	uint64_t lobby = 0;
	std::vector<Person> people;
	DWORD peopleAt = 0;
	// Out of the room or the match the talk began in.
	bool moved = false;
	std::map<uint64_t, Peer> peers;
	voice::PushToTalk key;
	// The microphone on without the key: always, or to try it.
	bool open = false, testing = false, keyDown = true;
	voice::Gate gate;
	std::deque<Recorded> before;
	uint16_t talk = 0, seq = 0;
	DWORD polledAt = 0, sentAt = 0;
	voice::Adpcm codec;
	voice::Leveler level;
	// The microphone while it is on, for the log.
	DWORD micAt = 0;
	int micPeak = 0;
	size_t micSamples = 0;
	voice::Mixer *mixer = nullptr;
	bool streaming = false;
	DWORD streamAskedAt = 0;
	// What the microphone gave last, a packet of it and a voice that arrived.
	std::vector<int16_t> recorded, pcm;
	std::vector<uint8_t> packed;
	bool saidSend = false, saidDecode = false, saidNoSound = false, saidBad = false, saidFast = false;
	std::string saidTeam;
};
Pump g_pump;

void StreamRead(void *mixer, float *out, unsigned frames) { static_cast<voice::Mixer *>(mixer)->Read(out, frames); }

bool GameInFront()
{
	DWORD process = 0;
	GetWindowThreadProcessId(GetForegroundWindow(), &process);
	return process == GetCurrentProcessId() && !DisplaySteamOverlayOpen();
}

// The game thread's time may be a moment after this thread's.
bool Fresh(const Facts &f, DWORD now) { return f.at && static_cast<int>(now - f.at) < static_cast<int>(kFreshMs); }

bool KeyDown(const Facts &f)
{
	const auto held = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
	for (const unsigned short vk : f.keys) {
		if (!vk || !held(vk)) continue;
		// Alt + Tab and Win + Tab are Windows' and Shift + Tab the overlay's, unless the player was talking already.
		if (vk != VK_TAB || g_pump.keyDown || (!held(VK_MENU) && !held(VK_SHIFT) && !held(VK_LWIN) && !held(VK_RWIN))) return true;
	}
	return false;
}

void Start()
{
	Pump &g = g_pump;
	g.started = true;
	g.recorded.resize(kMaxSamples);
	g.pcm.resize(kMaxSamples);
	g.packed.resize(voice::CodecBytes(kMaxSamples));
	LogI("steam", "voice chat: available: %u Hz", kMicrophoneRate);
	std::lock_guard<std::mutex> lock(g_mx);
	g_shown.available = true;
}

void LogTeam(int mates, int unknown)
{
	Pump &g = g_pump;
	const std::string say = std::to_string(mates) + "/" + std::to_string(unknown);
	if (g.saidTeam == say) return;
	g.saidTeam = say;
	LogI("steam", "voice chat: match: %d players to talk to, %d more whose Steam account is not known", mates, unknown);
}

std::vector<Person> RoomPeople(const std::vector<OnlineMember> &members)
{
	std::vector<Person> out;
	for (const OnlineMember &m : members) {
		if (voice::Roommates(g_steam.me, m.id)) out.push_back({m.id, -1, m.name, 0});
	}
	return out;
}

// Only seats whose player is known for certain: a wrong guess would let an opponent hear the team.
std::vector<Person> TeamPeople(const Facts &f, const std::vector<OnlineMember> &members)
{
	std::vector<Person> out;
	std::vector<SeatMember> others;
	for (const OnlineMember &m : members) {
		if (m.id && m.id != g_steam.me) others.push_back({m.id, m.name, m.number});
	}
	std::vector<uint64_t> taken;
	std::array<uint64_t, kSeats> ids = {};
	for (const bool byNumber : {true, false}) {
		for (int i = 0; i < kSeats; i++) {
			const SeatFacts &s = f.seats[i];
			if (i == f.local || !s.seat.human || ids[i] || (byNumber && !s.number)) continue;
			ids[i] = PickSeatSteamId(byNumber ? s.number : 0, byNumber ? std::string() : s.name, others, g_steam.me, taken, {});
			if (ids[i]) taken.push_back(ids[i]);
		}
	}
	int unknown = 0;
	for (int i = 0; i < kSeats; i++) {
		const auto &together = GetConfig().voiceEnemies ? voice::Players : voice::Teammates;
		if (!together(f.seats[f.local].seat, f.local, f.seats[i].seat, i)) continue;
		if (ids[i]) out.push_back({ids[i], i, f.seats[i].name, f.seats[i].rgb});
		else unknown++;
	}
	LogTeam(static_cast<int>(out.size()), unknown);
	return out;
}

void DropPeer(uint64_t id)
{
	const auto it = g_pump.peers.find(id);
	if (it == g_pump.peers.end()) return;
	if (it->second.slot >= 0) g_pump.mixer->Speaker(it->second.slot).Drop();
	g_pump.peers.erase(it);
}

// Where the player is and who hears them, from the last the game thread said and the room as Steam has it now.
void ReadPeople(DWORD now)
{
	Pump &g = g_pump;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		if (g_facts.at != g.facts.at) g.facts = g_facts;
	}
	std::vector<OnlineMember> members;
	voice::Place place = g.facts.place;
	{
		std::lock_guard<std::mutex> lock(g_lock);
		place.lobby = g_lobby != 0 && g_room.id == g_lobby;
		place.roomPlaying = g_room.info.playing;
		place.broadcast = g_room.info.spectate;
		if (place.lobby) members = g_room.members;
	}
	place.fresh = Fresh(g.facts, now);
	// In the menus the game thread does nothing while the mouse is still.
	if (place.lobby && static_cast<int>(now - g.facts.at) > static_cast<int>(kWakeMs)) UiWakeGameThread();
	const voice::Scope scope = GetConfig().voiceMode == kModeOff ? voice::Scope::None : voice::ScopeOf(place);
	std::vector<Person> people;
	Person me = {g_steam.me, -1, std::string(), 0};
	if (scope == voice::Scope::Room) {
		people = RoomPeople(members);
		for (const OnlineMember &m : members) {
			if (m.id == g_steam.me) me.name = m.name;
		}
	}
	else if (scope == voice::Scope::Match && g.facts.local >= 0 && g.facts.local < kSeats) {
		people = TeamPeople(g.facts, members);
		me.seat = g.facts.local;
		me.name = g.facts.seats[me.seat].name;
		me.rgb = g.facts.seats[me.seat].rgb;
	}
	people.erase(std::remove_if(people.begin(), people.end(), [](const Person &p) { return !InLobby(g_lobby, p.id); }), people.end());
	if (people.size() > voice::Mixer::kSpeakers) people.resize(voice::Mixer::kSpeakers);
	if (scope != voice::Scope::Match) g.saidTeam.clear();
	// What was said in the room is not heard in the match, nor the other way round.
	const bool moved = scope != g.scope || g_lobby != g.lobby;
	std::vector<uint64_t> gone;
	for (const auto &peer : g.peers) {
		if (moved || std::none_of(people.begin(), people.end(), [&](const Person &p) { return p.id == peer.first; })) gone.push_back(peer.first);
	}
	for (const uint64_t id : gone) DropPeer(id);
	g.scope = scope;
	g.lobby = g_lobby;
	g.moved = moved;
	g.people = std::move(people);
	g.peopleAt = now;
	std::lock_guard<std::mutex> lock(g_mx);
	g_shown.scope = scope;
	me.level = g_shown.me.level;
	g_shown.me = std::move(me);
	g_shown.people = g.people;
}

void Send(const uint8_t *data, size_t size, bool end, DWORD now)
{
	Pump &g = g_pump;
	voice::Packet p;
	p.scope = g.scope;
	p.end = end;
	p.talk = g.talk;
	p.seq = g.seq++;
	p.data = data;
	p.size = size;
	uint8_t out[voice::kMaxPacket];
	const size_t n = voice::Build(p, out, sizeof(out));
	if (!n) return;
	g.sentAt = now;
	for (const Person &to : g.people) {
		const SteamNetworkingIdentity who = Identity(to.id);
		const EResult r = S.SteamAPI_ISteamNetworkingMessages_SendMessageToUser(g_steam.msgs, who, out, static_cast<uint32>(n), k_nSteamNetworkingSend_UnreliableNoDelay,
			kVoiceChannel);
		if (r != k_EResultOK && !g.saidSend) {
			g.saidSend = true;
			LogW("steam", "voice chat: a packet to %llu could not be sent (%d)", to.id, r);
		}
	}
}

// What the microphone has recorded since the last time, in g_pump.recorded; how many samples.
size_t Fetch()
{
	Pump &g = g_pump;
	const size_t n = MicrophoneRead(g.recorded.data(), g.recorded.size());
	g.micSamples += n;
	g.micPeak = std::max(g.micPeak, voice::Loudness(g.recorded.data(), n));
	return n;
}

void MicBegins(DWORD now)
{
	Pump &g = g_pump;
	g.micAt = now;
	g.micPeak = 0;
	g.micSamples = 0;
}

void MicEnds(const char *why, DWORD now)
{
	const Pump &g = g_pump;
	const DWORD on = now - g.micAt, recorded = static_cast<DWORD>(g.micSamples * 1000 / kMicrophoneRate);
	char what[160];
	sprintf_s(what, "voice chat: %s: microphone on for %u ms, %u ms recorded, loudest %d of 100", why, on, recorded, g.micPeak);
	if (on > 1000 && recorded < on / 2) LogW("steam", "%s", what);
	else if (g.testing) LogI("steam", "%s", what);
	else LogD("steam", "%s", what);
}

void SendVoice(int16_t *pcm, size_t n, DWORD now)
{
	Pump &g = g_pump;
	g.level.Apply(pcm, n, voice::Loudness(pcm, n) >= kVoiceLoudness);
	{
		std::lock_guard<std::mutex> lock(g_mx);
		g_shown.me.level = voice::FallingLevel(g_shown.me.level, voice::Loudness(pcm, n), static_cast<uint32_t>(n * 1000 / kMicrophoneRate));
	}
	voice::EncodeVoice(g.codec, pcm, n, g.packed.data());
	Send(g.packed.data(), voice::CodecBytes(n), false, now);
}

void SetTalking(bool on)
{
	if (S.SteamAPI_ISteamFriends_SetInGameVoiceSpeaking) S.SteamAPI_ISteamFriends_SetInGameVoiceSpeaking(g_steam.friends, g_steam.me, on);
	std::lock_guard<std::mutex> lock(g_mx);
	g_shown.talking = on;
	g_shown.me.level = 0;
}

// Whether there is where to play it. The sound may come up after the first voice.
bool Streaming(DWORD now)
{
	Pump &g = g_pump;
	if (g.streaming) return true;
	if (g.streamAskedAt && now - g.streamAskedAt < 1000) return false;
	g.streamAskedAt = now;
	if (!g.mixer) g.mixer = new voice::Mixer(kMicrophoneRate);
	g.streaming = SoundStreamStart(kMicrophoneRate, StreamRead, g.mixer);
	if (!g.streaming && !g.saidNoSound) {
		g.saidNoSound = true;
		LogW("steam", "voice chat: voices cannot be heard: the modern audio is not running");
	}
	return g.streaming;
}

bool MicOff()
{
	std::lock_guard<std::mutex> lock(g_mx);
	return g_shown.micOff;
}

void SetMicOff(bool off, DWORD now)
{
	std::lock_guard<std::mutex> lock(g_mx);
	g_shown.micOff = off;
	g_shown.micAt = now | 1;
}

std::string TestMicrophone()
{
	std::lock_guard<std::mutex> lock(g_mx);
	return g_testMicrophone;
}

void OpenMic(bool testing, DWORD now)
{
	Pump &g = g_pump;
	g.open = true;
	g.testing = testing;
	MicBegins(now);
	g.polledAt = now;
	g.gate.Close();
	g.before.clear();
	LogD("steam", "voice chat: microphone on%s", testing ? " to try it" : "");
}

void EndOpenTalk(DWORD now)
{
	Send(nullptr, 0, true, now);
	SetTalking(false);
}

void CloseMic(DWORD now)
{
	Pump &g = g_pump;
	MicrophoneSet(false);
	MicEnds(g.testing ? "test" : "always on", now);
	if (g.testing) {
		if (g.mixer) g.mixer->Speaker(voice::Mixer::kOwn).Drop();
		g_testLoudness = -1;
	}
	else if (g.gate.Open()) EndOpenTalk(now);
	g.open = g.testing = false;
	g.gate.Close();
	g.before.clear();
}

// Samples of a voice in g_pump.pcm; how many.
uint32_t Decode(const uint8_t *data, size_t size)
{
	Pump &g = g_pump;
	const size_t n = voice::DecodeVoice(data, size, g.pcm.data(), g.pcm.size());
	if (!n && !g.saidDecode) {
		g.saidDecode = true;
		LogW("steam", "voice chat: a voice is not understood (%u bytes)", static_cast<unsigned>(size));
	}
	return static_cast<uint32_t>(n);
}

// The microphone on without its key: what is loud enough goes to the others, or back to the player who tries it.
void RecordOpen(DWORD now)
{
	Pump &g = g_pump;
	if (now - g.polledAt < kPollMs) return;
	g.polledAt = now;
	const size_t got = Fetch();
	int16_t *pcm = g.recorded.data();
	const int loudness = voice::Loudness(pcm, got);
	const bool was = g.gate.Open(), open = g.gate.Step(loudness, voice::Threshold(GetConfig().voiceSensitivity), now);
	if (g.testing) {
		// It falls slowly, as a meter does.
		g_testLoudness = std::max(loudness, g_testLoudness.load() - 4);
		if (got && (open || !g_testGate) && Streaming(now)) {
			g.level.Apply(pcm, got, loudness >= kVoiceLoudness);
			voice::Ring &own = g.mixer->Speaker(voice::Mixer::kOwn);
			own.SetEnded(false);
			own.Write(pcm, static_cast<uint32_t>(got));
		}
		return;
	}
	if (!open) {
		if (was) EndOpenTalk(now);
		if (got) g.before.push_back({now, {pcm, pcm + got}});
		while (!g.before.empty() && now - g.before.front().at > kPrerollMs) g.before.pop_front();
		return;
	}
	if (!was) {
		g.talk++;
		g.seq = 0;
		SetTalking(true);
		for (Recorded &r : g.before) SendVoice(r.pcm.data(), r.pcm.size(), now);
		g.before.clear();
	}
	if (got) SendVoice(pcm, got, now);
	else if (now - g.sentAt >= voice::kKeepAliveMs) Send(nullptr, 0, false, now);
}

void Talk(DWORD now)
{
	Pump &g = g_pump;
	// With nobody to hear it too: the player sees that the key and the microphone work.
	const bool company = g.scope != voice::Scope::None && !g.moved && Fresh(g.facts, now);
	g.moved = false;
	const DWORD testAt = g_testAt.load();
	const bool testing = testAt && static_cast<int>(now - testAt) < static_cast<int>(kTestMs);
	const int mode = GetConfig().voiceMode;
	const bool down = KeyDown(g.facts), pressed = down && !g.keyDown;
	g.keyDown = down;
	const voice::PushToTalk::Do key = g.key.Step(down, !g.facts.writing, mode == kModeKey && !testing && company && (!down || GameInFront()));
	if (key == voice::PushToTalk::Do::Nothing && !g.key.On()) {
		if (mode == kModeOpen && !testing && pressed && company && !g.facts.writing && GameInFront()) SetMicOff(!MicOff(), now);
		const bool open = (testing || (mode == kModeOpen && company && !MicOff())) && GameInFront();
		if (g.open && (!open || testing != g.testing)) CloseMic(now);
		if (open && !g.open) OpenMic(testing, now);
		if (g.open) {
			MicrophoneSet(true, testing ? TestMicrophone() : g.facts.microphone);
			RecordOpen(now);
			return;
		}
	}
	switch (key) {
	case voice::PushToTalk::Do::Start:
		MicrophoneSet(true, g.facts.microphone);
		MicBegins(now);
		g.talk++;
		g.seq = 0;
		g.polledAt = now;
		// It also opens the way to whoever has not been written to yet, before the first words.
		Send(nullptr, 0, false, now);
		SetTalking(true);
		break;
	case voice::PushToTalk::Do::Stop:
		MicrophoneSet(false);
		SetTalking(false);
		if (const size_t got = Fetch()) SendVoice(g.recorded.data(), got, now);
		MicEnds("talk", now);
		Send(nullptr, 0, true, now);
		break;
	case voice::PushToTalk::Do::Cancel:
		MicrophoneSet(false);
		SetTalking(false);
		Send(nullptr, 0, true, now);
		break;
	case voice::PushToTalk::Do::Nothing:
		if (!g.key.On() || now - g.polledAt < kPollMs) break;
		g.polledAt = now;
		if (const size_t got = Fetch()) SendVoice(g.recorded.data(), got, now);
		else if (now - g.sentAt >= voice::kKeepAliveMs) Send(nullptr, 0, false, now);
		break;
	}
}

int FreeSlot()
{
	for (int i = 0; i < voice::Mixer::kSpeakers; i++) {
		if (std::none_of(g_pump.peers.begin(), g_pump.peers.end(), [&](const auto &p) { return p.second.slot == i; })) return i;
	}
	return -1;
}

void Play(Peer &peer, const voice::Frame &frame)
{
	Pump &g = g_pump;
	const bool fresh = peer.slot < 0;
	if (fresh) peer.slot = FreeSlot();
	if (peer.slot < 0) return;
	voice::Ring &ring = g.mixer->Speaker(peer.slot);
	if (fresh || frame.first) ring.SetEnded(false);
	if (!frame.data.empty()) {
		const uint32_t samples = Decode(frame.data.data(), frame.data.size());
		ring.Write(g.pcm.data(), samples);
	}
	if (frame.end) ring.SetEnded(true);
}

void Take(uint64_t id, const void *data, size_t size, DWORD now)
{
	Pump &g = g_pump;
	const auto from = std::find_if(g.people.begin(), g.people.end(), [&](const Person &p) { return p.id == id; });
	if (from == g.people.end()) return;
	Peer &peer = g.peers[id];
	if (!peer.rate.Take(size, now)) {
		if (!g.saidFast) {
			g.saidFast = true;
			LogW("steam", "voice chat: %llu sends too much: left out", id);
		}
		return;
	}
	voice::Packet p;
	if (!voice::Parse(data, size, p)) {
		if (!g.saidBad) {
			g.saidBad = true;
			LogW("steam", "voice chat: a packet from %llu is not understood (%u bytes)", id, static_cast<unsigned>(size));
		}
		return;
	}
	if (p.scope != g.scope) return;
	if (!peer.greeted) {
		peer.greeted = true;
		LogI("steam", "voice chat: first packet from %s (%llu)", from->name.c_str(), id);
	}
	if (peer.order.Push(p, now) == voice::Order::Put::Taken) peer.heardAt = now;
}

void Receive(DWORD now)
{
	SteamNetworkingMessage_t *in[64];
	const int n = S.SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel(g_steam.msgs, kVoiceChannel, in, 64);
	for (int i = 0; i < n; i++) {
		if (!g_pump.off && g_pump.scope != voice::Scope::None && in[i]->m_cbSize > 0) {
			Guard("voice packet", [&] { Take(in[i]->m_identityPeer.GetSteamID64(), in[i]->m_pData, static_cast<size_t>(in[i]->m_cbSize), now); });
		}
		in[i]->Release();
	}
}

void ShowLevels()
{
	const Pump &g = g_pump;
	std::lock_guard<std::mutex> lock(g_mx);
	for (Person &p : g_shown.speaking) {
		const auto peer = g.peers.find(p.id);
		const bool heard = g.streaming && peer != g.peers.end() && peer->second.slot >= 0;
		p.level = heard ? g.mixer->Speaker(peer->second.slot).Level() : -1;
	}
}

void Hear(DWORD now)
{
	Pump &g = g_pump;
	if (g.mixer) g.mixer->SetVolume(GetConfig().voiceVolume / 100.0f);
	static bool shownAny = false;
	if (g.peers.empty() && !shownAny) return;
	std::set<uint64_t> muted;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		muted = g_muted;
	}
	const int volume = GetConfig().voiceVolume;
	bool changed = false;
	for (auto &[id, peer] : g.peers) {
		const bool heard = voice::Heard(volume, muted.count(id) != 0);
		bool talking = peer.talking && now - peer.heardAt < voice::kSpeakingMs;
		voice::Frame frame;
		while (peer.order.Pop(now, frame)) {
			talking = !frame.end;
			if (heard && Streaming(now)) Play(peer, frame);
		}
		if (!heard && peer.slot >= 0) {
			g.mixer->Speaker(peer.slot).Drop();
			peer.slot = -1;
		}
		changed = changed || talking != peer.talking;
		peer.talking = talking;
	}
	static DWORD shownAt = 0;
	if (!changed && now - shownAt < kPeopleMs) return ShowLevels();
	shownAt = now;
	std::vector<Person> speaking;
	for (const Person &p : g.people) {
		const auto peer = g.peers.find(p.id);
		if (peer != g.peers.end() && peer->second.talking && !muted.count(p.id)) speaking.push_back(p);
	}
	shownAny = !speaking.empty();
	{
		std::lock_guard<std::mutex> lock(g_mx);
		g_shown.speaking = std::move(speaking);
	}
	ShowLevels();
}

void Step()
{
	Pump &g = g_pump;
	const DWORD now = GetTickCount();
	if (!g.started) Start();
	if (g.off) {
		Receive(now);
		return;
	}
	if (now - g.peopleAt >= kPeopleMs || g_lobby != g.lobby) ReadPeople(now);
	Receive(now);
	Talk(now);
	Hear(now);
}
}

void steamnet_impl::VoicePump()
{
	if (Guard("voice", Step)) return;
	// It is not worth trying again in every pass, and the microphone must not stay on.
	if (g_pump.off) return;
	g_pump.off = true;
	LogE("steam", "voice chat: stopped after an error");
	MicrophoneSet(false);
	g_testLoudness = -1;
	std::lock_guard<std::mutex> lock(g_mx);
	g_shown = Shown();
}

void VoiceGameTick(const VoiceTyping &typing)
{
	static DWORD last = 0;
	if (GetTickCount() - last < 30) return;
	last = GetTickCount();
	Facts f;
	RawGame raw = {};
	const bool read = ReadGame(raw);
	f.place.game = raw.game;
	f.place.map = read && raw.map;
	f.place.replay = raw.replay;
	f.place.multiplayer = GameIsMultiplayer();
	f.place.watching = SpectatorWatching() || SpectatorViewing();
	f.place.reloading = RejoinReloading();
	if (raw.game && f.place.map && f.place.multiplayer) {
		f.local = raw.local;
		for (int i = 0; i < kSeats; i++) {
			const RawSeat &s = raw.seats[i];
			f.seats[i].seat = {s.human, s.state == layout::kStatePlaying, s.enemies};
			f.seats[i].number = RoomNumberOfAddress(s.address);
			f.seats[i].name = s.name;
			f.seats[i].rgb = Rgb555ToRgb(s.color);
		}
	}
	// In a match any field but the map's own keyboard is one to write in: the game's dialogs have theirs.
	const bool dialog = raw.game && !ControlsMapHasFocus();
	bool writes = false;
	for (int slot = 0; slot < 2; slot++) {
		f.keys[slot] = ControlsModKeyAt(kModKeyVoice, slot).vk;
		if (f.keys[slot] == VK_TAB) writes = writes || typing.tabs || dialog;
		else writes = writes || (f.keys[slot] && MapVirtualKeyA(f.keys[slot], MAPVK_VK_TO_CHAR) != 0);
	}
	f.writing = voice::Writing(typing.field || dialog, typing.text, writes);
	f.microphone = GetConfig().microphone;
	f.at = GetTickCount() | 1;
	std::lock_guard<std::mutex> lock(g_mx);
	g_facts = std::move(f);
}

bool VoiceSupported()
{
	std::lock_guard<std::mutex> lock(g_mx);
	return g_shown.available;
}

bool VoiceAvailable() { return GetConfig().voiceMode != kModeOff && VoiceSupported(); }

bool VoiceMicOpen() { return GetConfig().voiceMode == kModeOpen && VoiceSupported(); }

void VoiceTest(bool gate, const std::string &microphone)
{
	g_testGate = gate;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		g_testMicrophone = microphone;
	}
	g_testAt = GetTickCount() | 1;
}

int VoiceTestLoudness() { return g_testLoudness; }

bool VoiceMicrophoneFailed() { return MicrophoneFailed(); }

bool VoiceSpeaking(uint64_t id)
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (!id) return false;
	if (id == g_shown.me.id) return g_shown.talking;
	return std::any_of(g_shown.speaking.begin(), g_shown.speaking.end(), [&](const Person &p) { return p.id == id; });
}

int VoiceLevel(uint64_t id)
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (id && id == g_shown.me.id) return g_shown.me.level;
	for (const Person &p : g_shown.speaking) {
		if (p.id == id) return p.level;
	}
	return -1;
}

bool VoiceMuted(uint64_t id)
{
	const bool open = VoiceMicOpen();
	std::lock_guard<std::mutex> lock(g_mx);
	if (id && id == g_shown.me.id) return (open && g_shown.micOff) || (g_shown.talking && MicrophoneFailed());
	return g_muted.count(id) != 0;
}

void VoiceSetMuted(uint64_t id, bool muted)
{
	if (!id) return;
	std::lock_guard<std::mutex> lock(g_mx);
	if (id == g_shown.me.id) {
		g_shown.micOff = muted;
		g_shown.micAt = GetTickCount() | 1;
		return;
	}
	if (muted) g_muted.insert(id);
	else g_muted.erase(id);
}

namespace {
std::vector<VoiceSpeaker> Speakers(voice::Scope scope)
{
	std::vector<VoiceSpeaker> out;
	const bool open = VoiceMicOpen();
	std::lock_guard<std::mutex> lock(g_mx);
	if (g_shown.scope != scope) return out;
	const bool turned = open && g_shown.micAt && GetTickCount() - g_shown.micAt < kMicShownMs;
	if (g_shown.talking || turned) out.push_back({g_shown.me.name, g_shown.me.rgb, (open && g_shown.micOff) || MicrophoneFailed(), g_shown.people.empty(), g_shown.me.level});
	for (const Person &p : g_shown.speaking) out.push_back({p.name, p.rgb, false, false, p.level});
	return out;
}
}

std::vector<VoiceSpeaker> VoiceMatchSpeakers() { return Speakers(voice::Scope::Match); }

std::vector<VoiceSpeaker> VoiceRoomSpeakers() { return Speakers(voice::Scope::Room); }

uint64_t VoiceMatchPlayer(int player)
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (g_shown.scope != voice::Scope::Match) return 0;
	for (const Person &p : g_shown.people) {
		if (p.seat == player) return p.id;
	}
	return 0;
}
