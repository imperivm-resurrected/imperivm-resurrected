// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"
#include "net/voicecodec.h"
#include "net/voicelogic.h"
#include "net/voicemix.h"

#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace voice;

namespace {
// One byte of voice says which packet it was.
Packet P(uint16_t talk, uint16_t seq, const uint8_t &byte, bool end = false)
{
	Packet p;
	p.scope = Scope::Room;
	p.talk = talk;
	p.seq = seq;
	p.data = &byte;
	p.size = 1;
	p.end = end;
	return p;
}

std::string Drain(Order &o, uint32_t now)
{
	std::string out;
	Frame f;
	while (o.Pop(now, f)) out += static_cast<char>(f.data.empty() ? '_' : f.data[0]);
	return out;
}

void Give(Order &o, uint16_t talk, uint16_t seq, char what, uint32_t now, Order::Put want = Order::Put::Taken)
{
	const uint8_t b = static_cast<uint8_t>(what);
	CHECK(o.Push(P(talk, seq, b), now) == want);
}

void TestPackets()
{
	uint8_t buf[kMaxPacket + 1] = {};
	uint8_t voice[kMaxVoice + 1] = {7, 8, 9};
	Packet p, got;
	p.scope = Scope::Match;
	p.end = true;
	p.talk = 0xfffe;
	p.seq = 0x1234;
	p.data = voice;
	p.size = 3;
	const size_t n = Build(p, buf, sizeof(buf));
	CHECK_EQ(static_cast<unsigned>(n), 11u);
	CHECK(Parse(buf, n, got));
	CHECK(got.scope == Scope::Match && got.end && got.talk == 0xfffe && got.seq == 0x1234 && got.size == 3 && got.data[2] == 9);
	p.size = kMaxVoice;
	CHECK_EQ(static_cast<unsigned>(Build(p, buf, sizeof(buf))), static_cast<unsigned>(kMaxPacket));
	CHECK(Parse(buf, kMaxPacket, got));
	// Too big to send, to write, and to take.
	p.size = kMaxVoice + 1;
	CHECK_EQ(static_cast<unsigned>(Build(p, buf, sizeof(buf))), 0u);
	p.size = 3;
	CHECK_EQ(static_cast<unsigned>(Build(p, buf, 10)), 0u);
	CHECK(!Parse(buf, kMaxPacket + 1, got));
	Build(p, buf, sizeof(buf));
	for (size_t cut = 0; cut < kHeader; cut++) CHECK(!Parse(buf, cut, got));
	CHECK(!Parse(nullptr, 20, got));
	CHECK(Parse(buf, kHeader, got) && got.size == 0);
	for (const auto &[at, value] : std::vector<std::pair<int, int>>{{0, 0}, {1, 2}, {2, 0}, {2, 3}, {3, 2}, {3, 0x81}}) {
		uint8_t bad[11];
		memcpy(bad, buf, sizeof(bad));
		bad[at] = static_cast<uint8_t>(value);
		CHECK(!Parse(bad, sizeof(bad), got));
	}
}

void TestOrder()
{
	Order o;
	Give(o, 1, 0, 'a', 0);
	CHECK_EQ(Drain(o, 0), "a");
	// Out of order, and the same one twice before and after it is heard.
	Give(o, 1, 2, 'c', 10);
	Give(o, 1, 2, 'c', 10, Order::Put::Repeated);
	CHECK_EQ(Drain(o, 10), "");
	Give(o, 1, 1, 'b', 20);
	CHECK_EQ(Drain(o, 20), "bc");
	Give(o, 1, 2, 'c', 21, Order::Put::Late);
	// A lost one holds the rest for a while only, and then it is late.
	Give(o, 1, 4, 'e', 30);
	Give(o, 1, 5, 'f', 40);
	CHECK_EQ(Drain(o, 40), "");
	CHECK_EQ(Drain(o, 40 + Order::kGapMs - 1), "");
	CHECK_EQ(Drain(o, 40 + Order::kGapMs), "ef");
	Give(o, 1, 3, 'd', 101, Order::Put::Late);
	// Far ahead: what was missing is not waited for.
	Give(o, 1, 200, 'z', 110);
	CHECK_EQ(Drain(o, 110), "z");
	// Another talk, and a packet of the one before.
	Give(o, 2, 1, 'B', 120);
	Give(o, 1, 201, 'y', 121, Order::Put::Late);
	Give(o, 2, 0, 'A', 122);
	CHECK_EQ(Drain(o, 122), "AB");
	// The speaker starts the game again and counts from a lower number.
	Give(o, 1, 0, 'n', 122 + Order::kForgetMs);
	CHECK_EQ(Drain(o, 122 + Order::kForgetMs), "n");
}

void TestOrderWrap()
{
	Order o;
	Give(o, 0xffff, 0xfffe, 'a', 0);
	CHECK_EQ(Drain(o, 0), "a");
	Give(o, 0xffff, 0, 'c', 1);
	Give(o, 0xffff, 1, 'd', 1);
	CHECK_EQ(Drain(o, 1), "");
	Give(o, 0xffff, 0xffff, 'b', 2);
	CHECK_EQ(Drain(o, 2), "bcd");
	Give(o, 0xffff, 0xffff, 'b', 3, Order::Put::Late);
	// The talk's number goes round too.
	Give(o, 0, 0, 'e', 4);
	CHECK_EQ(Drain(o, 4), "e");
	Give(o, 0xffff, 2, 'x', 5, Order::Put::Late);
	// Many turns without a stop.
	Order lap;
	uint16_t seq = 0;
	bool ok = true;
	Frame f;
	for (int i = 0; i < 200000; i++, seq++) {
		const uint8_t b = static_cast<uint8_t>(i);
		ok = ok && lap.Push(P(5, seq, b), i) == Order::Put::Taken && lap.Pop(i, f) && f.data[0] == b && f.first == (i == 0);
	}
	CHECK(ok);
}

void TestRate()
{
	Rate r;
	unsigned taken = 0;
	for (int i = 0; i < 1000; i++) taken += r.Take(100, 5000);
	CHECK_EQ(taken, Rate::kPackets);
	CHECK(!r.Take(100, 5000));
	CHECK(r.Take(100, 5100));
	// A long wait saves no more than a second's worth.
	taken = 0;
	for (int i = 0; i < 1000; i++) taken += r.Take(100, 500000);
	CHECK_EQ(taken, Rate::kPackets);
	// By bytes.
	Rate big;
	taken = 0;
	for (int i = 0; i < 70; i++) taken += big.Take(kMaxPacket, 0);
	CHECK_EQ(taken, static_cast<unsigned>(Rate::kBytes / kMaxPacket));
	// A talk of 50 packets a second goes on for as long as it wants.
	Rate talk;
	bool all = true;
	for (uint32_t t = 0; t < 600000; t += 20) all = all && talk.Take(200, 0xffff0000u + t);
	CHECK(all);
}

Place InMatch()
{
	Place p;
	p.lobby = p.roomPlaying = p.fresh = p.game = p.map = p.multiplayer = true;
	return p;
}

void TestScope()
{
	Place room;
	room.lobby = room.fresh = true;
	CHECK(ScopeOf(room) == Scope::Room);
	CHECK(ScopeOf(InMatch()) == Scope::Match);
	CHECK(ScopeOf(Place()) == Scope::None);
	const auto without = [](Place p, bool Place::*what, bool value) {
		p.*what = value;
		return ScopeOf(p);
	};
	// The match has started and is still loading.
	CHECK(without(room, &Place::roomPlaying, true) == Scope::None);
	CHECK(without(room, &Place::fresh, false) == Scope::None);
	// A game of one's own with the room still open.
	CHECK(without(room, &Place::game, true) == Scope::None);
	CHECK(without(InMatch(), &Place::fresh, false) == Scope::None);
	CHECK(without(InMatch(), &Place::map, false) == Scope::None);
	CHECK(without(InMatch(), &Place::lobby, false) == Scope::None);
	CHECK(without(InMatch(), &Place::reloading, true) == Scope::None);
	CHECK(without(InMatch(), &Place::replay, true) == Scope::None);
	// Who watches a broadcast, in its room and in the match.
	CHECK(without(room, &Place::broadcast, true) == Scope::None);
	CHECK(without(InMatch(), &Place::broadcast, true) == Scope::None);
	CHECK(without(InMatch(), &Place::watching, true) == Scope::None);
}

std::string Heard(const std::vector<Seat> &seats, int who)
{
	std::string out;
	for (int i = 0; i < static_cast<int>(seats.size()); i++) {
		if (Teammates(seats[who], who, seats[i], i)) out += std::to_string(i);
	}
	return out;
}

void TestTeams()
{
	// 2v2: 0 and 1 against 2 and 3.
	std::vector<Seat> duo = {{true, true, 0b1100}, {true, true, 0b1100}, {true, true, 0b0011}, {true, true, 0b0011}};
	CHECK_EQ(Heard(duo, 0), "1");
	CHECK_EQ(Heard(duo, 1), "0");
	CHECK_EQ(Heard(duo, 3), "2");
	// Defeated: neither hears the partner still playing nor is heard, until both are out.
	duo[1].playing = false;
	CHECK_EQ(Heard(duo, 0), "");
	CHECK_EQ(Heard(duo, 1), "");
	duo[0].playing = false;
	CHECK_EQ(Heard(duo, 0), "1");
	// The computer in the seat of somebody who dropped.
	duo[0].playing = duo[1].playing = true;
	duo[1].human = false;
	CHECK_EQ(Heard(duo, 0), "");
	const std::vector<Seat> duel = {{true, true, 0b10}, {true, true, 0b01}};
	CHECK_EQ(Heard(duel, 0), "");
	const std::vector<Seat> all = {{true, true, 0b110}, {true, true, 0b101}, {true, true, 0b011}};
	for (int i = 0; i < 3; i++) CHECK_EQ(Heard(all, i), "");
	// An alliance made in the match, first on one side only.
	std::vector<Seat> made = all;
	made[0].enemies = 0b100;
	CHECK_EQ(Heard(made, 0) + Heard(made, 1), "");
	made[1].enemies = 0b100;
	CHECK_EQ(Heard(made, 0) + Heard(made, 1) + Heard(made, 2), "10");
	CHECK(!Teammates(duo[0], -1, duo[1], 1));
	CHECK(Roommates(7, 8) && Roommates(8, 7));
	CHECK(!Roommates(7, 7) && !Roommates(0, 7) && !Roommates(7, 0));
	CHECK(voice::Heard(100, false) && voice::Heard(1, false));
	CHECK(!voice::Heard(100, true) && !voice::Heard(0, false) && !voice::Heard(0, true));
	CHECK(!Teammates(duo[0], 0, duo[1], 32));
}

void TestKey()
{
	using Do = PushToTalk::Do;
	PushToTalk k;
	// Held since before the game was looking.
	CHECK(k.Step(true, true, true) == Do::Nothing);
	CHECK(k.Step(false, true, true) == Do::Nothing);
	CHECK(k.Step(true, true, true) == Do::Start);
	CHECK(k.Step(true, true, true) == Do::Nothing && k.On());
	CHECK(k.Step(false, true, true) == Do::Stop && !k.On());
	CHECK(k.Step(false, true, true) == Do::Nothing);
	// The window loses the focus, or the room is left; with the key still held it does not start again on coming back.
	CHECK(k.Step(true, true, true) == Do::Start);
	CHECK(k.Step(true, true, false) == Do::Cancel && !k.On());
	CHECK(k.Step(true, true, true) == Do::Nothing);
	k.Step(false, true, true);
	// Pressed with nobody to talk to, or while writing, and kept down.
	CHECK(k.Step(true, true, false) == Do::Nothing);
	CHECK(k.Step(true, true, true) == Do::Nothing);
	k.Step(false, true, true);
	CHECK(k.Step(true, false, true) == Do::Nothing);
	CHECK(k.Step(true, true, true) == Do::Nothing);
	k.Step(false, true, true);
	// Writing while talking does not cut it.
	CHECK(k.Step(true, true, true) == Do::Start);
	CHECK(k.Step(true, false, true) == Do::Nothing && k.On());
	CHECK(k.Step(false, false, true) == Do::Stop);
	// Let go and lost at once.
	CHECK(k.Step(true, true, true) == Do::Start);
	CHECK(k.Step(false, true, false) == Do::Cancel);

	CHECK(!Writing(false, true, true));
	CHECK(!Writing(true, false, false));
	CHECK(Writing(true, true, false));
	CHECK(Writing(true, false, true));
}

std::vector<int16_t> Tone(size_t n, float peak)
{
	std::vector<int16_t> pcm(n);
	for (size_t i = 0; i < n; i++) pcm[i] = static_cast<int16_t>(peak * std::sin(i * 2 * 3.14159265 * 300 / 16000));
	return pcm;
}

void TestCodec()
{
	const std::vector<int16_t> pcm = Tone(1600, 12000);
	Adpcm state;
	std::vector<int16_t> out(kMaxVoice * 2);
	double wrong = 0, whole = 0;
	for (size_t at = 0; at < pcm.size(); at += 320) {
		uint8_t packet[CodecBytes(320)];
		EncodeVoice(state, &pcm[at], 320, packet);
		// The second one is lost: those after it are heard the same.
		if (at == 320) continue;
		CHECK_EQ(static_cast<int>(DecodeVoice(packet, sizeof(packet), out.data(), out.size())), 320);
		for (size_t i = at ? 0 : 64; i < 320; i++) {
			const double d = out[i] - pcm[at + i];
			wrong += d * d;
			whole += static_cast<double>(pcm[at + i]) * pcm[at + i];
		}
	}
	CHECK(wrong < whole / 1000);

	uint8_t bad[8] = {0, 0, 89, 1, 1};
	CHECK_EQ(static_cast<int>(DecodeVoice(bad, 5, out.data(), out.size())), 0);
	bad[2] = 88;
	CHECK_EQ(static_cast<int>(DecodeVoice(bad, 5, out.data(), out.size())), 4);
	CHECK_EQ(static_cast<int>(DecodeVoice(bad, 5, out.data(), 3)), 0);
	CHECK_EQ(static_cast<int>(DecodeVoice(bad, 3, out.data(), out.size())), 0);
	// The loudest there can be does not go round.
	Adpcm loud;
	for (int i = 0; i < 200; i++) loud.Encode(i / 20 % 2 ? 32767 : -32768);
	CHECK(loud.value >= -32768 && loud.value <= 32767);
}

int PeakOf(const std::vector<int16_t> &pcm)
{
	int peak = 0;
	for (int16_t v : pcm) peak = std::max<int>(peak, std::abs(static_cast<int>(v)));
	return peak;
}

void TestLeveler()
{
	Leveler quiet;
	std::vector<int16_t> last;
	for (int i = 0; i < 150; i++) {
		last = Tone(640, 3000);
		quiet.Apply(last.data(), last.size(), true);
	}
	CHECK(PeakOf(last) > 17000 && PeakOf(last) < 21000);
	// A shout after it is not cut.
	last = Tone(640, 30000);
	quiet.Apply(last.data(), last.size(), true);
	CHECK(PeakOf(last) < 21000);
	// Noise is left as it is.
	Leveler noise;
	for (int i = 0; i < 150; i++) {
		last = Tone(640, 100);
		noise.Apply(last.data(), last.size(), false);
	}
	CHECK(PeakOf(last) <= 100);
}

const uint32_t kRate = 1000;

std::vector<float> Hear(Mixer &m, uint32_t n)
{
	std::vector<float> out(n, 9.0f);
	m.Read(out.data(), n);
	return out;
}

int Voiced(const std::vector<float> &v)
{
	int n = 0;
	for (float f : v) n += f != 0.0f;
	return n;
}

void Say(Mixer &m, int who, int16_t level, uint32_t n)
{
	const std::vector<int16_t> pcm(n, level);
	m.Speaker(who).Write(pcm.data(), n);
}

void TestMix()
{
	// A sample is a millisecond.
	const auto m = std::make_unique<Mixer>(kRate);
	CHECK_EQ(Voiced(Hear(*m, 20)), 0);
	// Nothing is heard until there is enough kept, and then all of it.
	Say(*m, 0, 8192, 60);
	CHECK_EQ(Voiced(Hear(*m, 10)), 0);
	Say(*m, 0, 8192, 40);
	std::vector<float> out = Hear(*m, 90);
	CHECK_EQ(Voiced(out), 90);
	CHECK(out[0] == 0.25f);
	// Underrun: what is left, silence, and enough kept again before going on.
	out = Hear(*m, 30);
	CHECK_EQ(Voiced(out), 10);
	CHECK(out[9] != 0.0f && out[10] == 0.0f && out[29] == 0.0f);
	Say(*m, 0, 8192, 30);
	CHECK_EQ(Voiced(Hear(*m, 10)), 0);
	Say(*m, 0, 8192, 60);
	CHECK_EQ(Voiced(Hear(*m, 90)), 90);
	// A word shorter than what is kept: at once if the talk has ended, and if not, after a while.
	m->Speaker(0).SetEnded(true);
	Say(*m, 0, 8192, 15);
	CHECK_EQ(Voiced(Hear(*m, 20)), 15);
	m->Speaker(0).SetEnded(false);
	Say(*m, 0, 8192, 15);
	int heard = 0;
	for (int i = 0; i < 12; i++) heard += Voiced(Hear(*m, 10));
	CHECK_EQ(heard, 15);
}

// The picture of who talks goes by what is being heard, not by what arrived.
void TestLevel()
{
	const auto m = std::make_unique<Mixer>(kRate);
	Say(*m, 0, 16384, 200);
	Say(*m, 1, 1024, 200);
	CHECK_EQ(m->Speaker(0).Level(), 0);
	Hear(*m, 40);
	const int loud = m->Speaker(0).Level(), low = m->Speaker(1).Level();
	CHECK(loud >= 88 && loud <= 91);
	CHECK(low >= 48 && low <= 51);
	CHECK_EQ(m->Speaker(2).Level(), 0);
	// It falls little by little once it stops.
	Hear(*m, 160);
	CHECK_EQ(m->Speaker(0).Level(), loud);
	Hear(*m, 100);
	CHECK(m->Speaker(0).Level() < loud && m->Speaker(0).Level() > 30);
	Hear(*m, 400);
	CHECK_EQ(m->Speaker(0).Level(), 0);
	CHECK_EQ(FallingLevel(-1, 0, 40), 0);
	CHECK_EQ(FallingLevel(50, 80, 40), 80);
}

void TestMixTwo()
{
	const auto m = std::make_unique<Mixer>(kRate);
	Say(*m, 0, 8192, 100);
	Say(*m, 7, 4096, 100);
	CHECK(Hear(*m, 50)[49] == 0.375f);
	m->SetVolume(0.5f);
	CHECK(Hear(*m, 10)[0] == 0.1875f);
	m->SetVolume(0.0f);
	CHECK_EQ(Voiced(Hear(*m, 40)), 0);
	// Everybody shouting, up and down.
	m->SetVolume(1.0f);
	for (int16_t level : {int16_t{32767}, int16_t{-32768}}) {
		for (int i = 0; i < Mixer::kSpeakers; i++) Say(*m, i, level, 100);
		bool in = true, loud = true;
		for (float f : Hear(*m, 100)) {
			in = in && f <= 1.0f && f >= -1.0f;
			loud = loud && std::fabs(f) > 0.95f && (f > 0) == (level > 0);
		}
		CHECK(in && loud);
	}
	// It bends without a step and without turning back.
	bool rising = true;
	for (int i = 1; i < 4000; i++) rising = rising && Limit(i / 1000.0f) >= Limit((i - 1) / 1000.0f) && Limit(i / 1000.0f) - Limit((i - 1) / 1000.0f) < 0.0011f;
	CHECK(rising);
	CHECK(Limit(0.5f) == 0.5f && Limit(-0.5f) == -0.5f);
}

void TestMixDelay()
{
	const auto m = std::make_unique<Mixer>(kRate);
	// A burst: the oldest is left out and the delay is the usual one again.
	Say(*m, 0, 100, 700);
	Say(*m, 0, 200, 100);
	const std::vector<float> out = Hear(*m, 10);
	CHECK(out[9] > 0.0f);
	int left = 0;
	for (int i = 0; i < 20; i++) left += Voiced(Hear(*m, 10));
	CHECK_EQ(left, static_cast<int>(kPrebufferMs));
	// Muted, or gone: what was kept is not heard, and what comes later is.
	Say(*m, 0, 100, 200);
	CHECK_EQ(Voiced(Hear(*m, 10)), 10);
	m->Speaker(0).Drop();
	CHECK_EQ(Voiced(Hear(*m, 10)), 0);
	Say(*m, 0, 100, 100);
	CHECK_EQ(Voiced(Hear(*m, 100)), 100);
	// More than fits, and many turns of the buffer.
	Say(*m, 0, 100, Ring::kSize * 2);
	CHECK_EQ(Voiced(Hear(*m, 10)), 10);
	m->Speaker(0).Drop();
	Hear(*m, 1);
	Say(*m, 0, 5000, 100);
	bool steady = true;
	for (uint32_t i = 0; i < Ring::kSize; i++) {
		Say(*m, 0, 5000, 10);
		steady = steady && Voiced(Hear(*m, 10)) == 10;
	}
	CHECK(steady);
}

void TestEverybody()
{
	const Seat a{true, true, 2}, enemy{true, true, 1}, lost{true, false, 1}, machine{false, true, 1};
	CHECK(!Teammates(a, 0, enemy, 1) && Players(a, 0, enemy, 1) && Players(enemy, 1, a, 0));
	// What the defeated see is not told to those who still play.
	CHECK(!Players(a, 0, lost, 1) && Players(lost, 0, lost, 1));
	CHECK(!Players(a, 0, machine, 1) && !Players(a, 0, a, 0) && !Players(a, -1, enemy, 1));
}

void TestGate()
{
	std::vector<int16_t> pcm(480, 0);
	CHECK(Loudness(pcm.data(), pcm.size()) == 0 && Loudness(pcm.data(), 0) == 0);
	std::fill(pcm.begin(), pcm.end(), int16_t{-32768});
	CHECK(Loudness(pcm.data(), pcm.size()) == 100);
	// 30 dB under it.
	std::fill(pcm.begin(), pcm.end(), int16_t{1036});
	CHECK(Loudness(pcm.data(), pcm.size()) >= 49 && Loudness(pcm.data(), pcm.size()) <= 50);
	CHECK(Threshold(65) == 35 && Threshold(0) == 100);
	// Silence never goes out, however sensitive it is.
	CHECK(Threshold(100) == 1);
	Gate g;
	CHECK(!g.Step(34, 35, 1000));
	CHECK(g.Step(35, 35, 1020));
	// A pause between words.
	CHECK(g.Step(0, 35, 1020 + Gate::kHangMs - 1));
	CHECK(!g.Step(0, 35, 1020 + Gate::kHangMs) && !g.Open());
	// Across the wrap of the clock.
	CHECK(g.Step(50, 35, 0xffffff00u) && g.Step(0, 35, 100) && !g.Step(0, 35, 0xffffff00u + Gate::kHangMs));
	g.Step(50, 35, 5000);
	g.Close();
	CHECK(!g.Step(0, 35, 5001));
}
}

int main()
{
	TestPackets();
	TestOrder();
	TestOrderWrap();
	TestRate();
	TestScope();
	TestTeams();
	TestKey();
	TestGate();
	TestEverybody();
	TestCodec();
	TestLeveler();
	TestMix();
	TestMixTwo();
	TestLevel();
	TestMixDelay();
	return test::Summary("voice");
}
