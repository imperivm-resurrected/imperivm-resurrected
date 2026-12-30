// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <winsock2.h>
#include <ws2tcpip.h>

#include "net/lanlink.h"
#include "net/turnwire.h"

#include <algorithm>
#include <cstring>

namespace {
constexpr char kHello[] = "IRLL\x01";
constexpr unsigned kHelloBytes = 5 + 1 + 8;
constexpr unsigned kMaxQueued = 4 * 1024 * 1024;
constexpr unsigned kMaxCallers = 16;
// A call nobody answers is made again, and a caller who does not say who they are is let go.
constexpr uint64_t kCallMs = 2000, kRedialMs = 300, kHigherCallsMs = 1500;

struct Line {
	SOCKET s = INVALID_SOCKET;
	uint32_t ip = 0;
	uint64_t since = 0;
	bool calling = false;
	std::string in, out;
};

void Hang(Line &l)
{
	if (l.s != INVALID_SOCKET) closesocket(l.s);
	l = Line{};
}

bool Ready(SOCKET s)
{
	u_long on = 1;
	BOOL now = TRUE;
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&now), sizeof now);
	return ioctlsocket(s, FIONBIO, &on) == 0;
}

void Pack(Line &l, const std::string &data)
{
	const uint32_t size = static_cast<uint32_t>(data.size());
	l.out.append(reinterpret_cast<const char *>(&size), sizeof size);
	l.out += data;
}

bool Flush(Line &l)
{
	unsigned done = 0;
	bool ok = true;
	while (done < l.out.size()) {
		const int n = send(l.s, l.out.data() + done, static_cast<int>(l.out.size()) - static_cast<int>(done), 0);
		if (n <= 0) {
			ok = WSAGetLastError() == WSAEWOULDBLOCK;
			break;
		}
		done += static_cast<unsigned>(n);
	}
	l.out.erase(0, done);
	return ok;
}

// What has arrived, up to a couple of the largest messages at a time. False once the other side closes.
bool Fill(Line &l)
{
	char buf[16384];
	while (l.in.size() < 2 * turns::kMaxWire) {
		const int n = recv(l.s, buf, sizeof buf, 0);
		if (n > 0) l.in.append(buf, static_cast<unsigned>(n));
		else return n < 0 && WSAGetLastError() == WSAEWOULDBLOCK;
	}
	return true;
}

// The next whole message; false with `ok` when it has not arrived yet.
bool Next(Line &l, unsigned &pos, std::string &data, bool &ok)
{
	uint32_t size = 0;
	ok = true;
	if (l.in.size() - pos < sizeof size) return false;
	memcpy(&size, l.in.data() + pos, sizeof size);
	if (!size || size > turns::kMaxWire) {
		ok = false;
		return false;
	}
	if (l.in.size() - pos - sizeof size < size) return false;
	data.assign(l.in, pos + sizeof size, size);
	pos += sizeof size + size;
	return true;
}
}

struct LanLink::State {
	// `proven`: a message has come from there, so the other side has the line too. Until then a line that breaks may be a call that the other
	// side gave up while one of the two was stopped: it is made again, with all that was said (`waiting`).
	unsigned local = 0, mask = 0, connected = 0, proven = 0, lost = 0;
	std::array<Peer, turns::kSeats> peers{};
	std::array<Line, turns::kSeats> lines;
	std::array<uint64_t, turns::kSeats> redial{};
	std::array<std::vector<std::string>, turns::kSeats> waiting;
	uint64_t since = 0;
	std::vector<Line> callers;
	std::vector<std::pair<unsigned, std::string>> inbox;
	SOCKET listener = INVALID_SOCKET;
	std::string hello;
	uint64_t key = 0;

	std::string Hello(unsigned seat) const
	{
		std::string h(kHello, 5);
		h.push_back(static_cast<char>(seat));
		h.append(reinterpret_cast<const char *>(&key), sizeof key);
		return h;
	}
	bool Lower(unsigned seat) const { return seat < local; }
	void Connect(unsigned seat)
	{
		connected |= 1u << seat;
		for (const auto &data : waiting[seat]) Pack(lines[seat], data);
	}
	void Broken(unsigned seat)
	{
		const unsigned bit = 1u << seat;
		Hang(lines[seat]);
		lost |= connected & proven & bit;
		connected &= ~bit;
	}
	void Call(unsigned seat, uint64_t now)
	{
		redial[seat] = now + kRedialMs;
		Line l;
		l.s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (l.s == INVALID_SOCKET) return;
		sockaddr_in a = {};
		a.sin_family = AF_INET;
		a.sin_port = htons(peers[seat].port);
		a.sin_addr.s_addr = peers[seat].ip;
		l.since = now;
		l.calling = true;
		if (!Ready(l.s) || (connect(l.s, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 && WSAGetLastError() != WSAEWOULDBLOCK)) {
			Hang(l);
			return;
		}
		lines[seat] = std::move(l);
	}
	// Whether the call was answered; hangs up when it failed.
	bool Answered(Line &l, uint64_t now)
	{
		fd_set writable, failed;
		FD_ZERO(&writable);
		FD_ZERO(&failed);
		FD_SET(l.s, &writable);
		FD_SET(l.s, &failed);
		timeval none = {};
		if (select(0, nullptr, &writable, &failed, &none) < 0 || FD_ISSET(l.s, &failed) || (!FD_ISSET(l.s, &writable) && now - l.since > kCallMs)) {
			Hang(l);
			return false;
		}
		return FD_ISSET(l.s, &writable) != 0;
	}
	void Accept(uint64_t now)
	{
		while (listener != INVALID_SOCKET) {
			sockaddr_in from = {};
			int size = sizeof from;
			Line l;
			l.s = accept(listener, reinterpret_cast<sockaddr *>(&from), &size);
			if (l.s == INVALID_SOCKET) return;
			l.ip = from.sin_addr.s_addr;
			l.since = now;
			if (callers.size() >= kMaxCallers || !Ready(l.s)) Hang(l);
			else callers.push_back(std::move(l));
		}
	}
	// A caller says who they are: a seat of the same match, from its address. Of two calls that cross, the lower seat's is the good one, once
	// it has said hello on it.
	void Greet(uint64_t now)
	{
		for (auto it = callers.begin(); it != callers.end();) {
			Line &l = *it;
			const bool open = Fill(l);
			unsigned pos = 0;
			std::string data;
			bool ok;
			if (!Next(l, pos, data, ok)) {
				if (ok && open && now - l.since <= kCallMs) {
					++it;
					continue;
				}
			} else if (open && data.size() == kHelloBytes) {
				const unsigned seat = static_cast<unsigned char>(data[5]);
				const bool mine = seat < turns::kSeats && !Lower(seat) && lines[seat].s != INVALID_SOCKET && !lines[seat].calling;
				if (seat < turns::kSeats && !mine && (mask & (1u << seat)) && !(lost & (1u << seat)) && peers[seat].ip == l.ip && data == Hello(seat)) {
					l.in.erase(0, pos);
					Hang(lines[seat]);
					Pack(l, hello);
					lines[seat] = std::move(l);
					Connect(seat);
					it = callers.erase(it);
					continue;
				}
			}
			Hang(l);
			it = callers.erase(it);
		}
	}
	// False when the line is no longer good.
	bool Read(unsigned seat)
	{
		Line &l = lines[seat];
		const unsigned bit = 1u << seat;
		const bool open = Fill(l);
		unsigned pos = 0;
		std::string data;
		bool ok;
		while (Next(l, pos, data, ok)) {
			if (connected & bit) {
				inbox.emplace_back(seat, std::move(data));
				proven |= bit;
				waiting[seat].clear();
			}
			else if (data == Hello(seat)) Connect(seat);
			else return false;
		}
		l.in.erase(0, pos);
		return ok && open;
	}
};

LanLink::LanLink() = default;
LanLink::~LanLink() { Close(); }

bool LanLink::Active() const { return s_ != nullptr; }
bool LanLink::Listening() const { return s_ && s_->listener != INVALID_SOCKET; }
unsigned LanLink::Connected() const { return s_ ? s_->connected : 0; }
unsigned LanLink::Lost() const { return s_ ? s_->lost : 0; }

bool LanLink::Start(unsigned local, unsigned mask, const std::array<Peer, turns::kSeats> &peers, uint16_t port, uint64_t key)
{
	Close();
	WSADATA data;
	if (local >= turns::kSeats || WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
	auto s = std::make_unique<State>();
	s->local = local;
	s->mask = mask & ~(1u << local);
	s->peers = peers;
	s->key = key;
	s->hello = s->Hello(local);
	s->listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	sockaddr_in a = {};
	a.sin_family = AF_INET;
	a.sin_port = htons(port);
	a.sin_addr.s_addr = htonl(INADDR_ANY);
	if (s->listener == INVALID_SOCKET || !Ready(s->listener) || bind(s->listener, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 ||
		listen(s->listener, turns::kSeats) != 0) {
		if (s->listener != INVALID_SOCKET) closesocket(s->listener);
		s->listener = INVALID_SOCKET;
	}
	s_ = std::move(s);
	return true;
}

void LanLink::Poll(uint64_t now)
{
	if (!s_) return;
	State &s = *s_;
	if (!s.since) s.since = now;
	s.Accept(now);
	s.Greet(now);
	for (unsigned i = 0; i < turns::kSeats; ++i) {
		const unsigned bit = 1u << i;
		if (!(s.mask & bit) || (s.lost & bit)) continue;
		Line &l = s.lines[i];
		if (l.s == INVALID_SOCKET) {
			if ((!s.Lower(i) || now - s.since >= kHigherCallsMs) && now >= s.redial[i]) s.Call(i, now);
			continue;
		}
		if (l.calling) {
			if (!s.Answered(l, now)) continue;
			l.calling = false;
			l.since = now;
			Pack(l, s.hello);
		}
		const bool good = s.Read(i) && Flush(l) && (s.connected & bit || now - l.since <= kCallMs);
		if (good) continue;
		s.Broken(i);
		s.redial[i] = now + kRedialMs;
	}
}

void LanLink::Send(unsigned seat, const std::string &data)
{
	if (!s_ || seat >= turns::kSeats || data.empty() || data.size() > turns::kMaxWire || !(s_->mask & ~s_->lost & (1u << seat))) return;
	const unsigned bit = 1u << seat;
	if (!(s_->proven & bit)) {
		// No more than what is said before the first turn.
		if (s_->waiting[seat].size() < turns::kWindow) s_->waiting[seat].push_back(data);
		// Not all could be said again: from here on, a line that breaks is lost.
		else if (s_->connected & bit) s_->proven |= bit;
	}
	if (!(s_->connected & bit)) return;
	Line &l = s_->lines[seat];
	Pack(l, data);
	if (Flush(l) && l.out.size() <= kMaxQueued) return;
	s_->Broken(seat);
}

std::vector<std::pair<unsigned, std::string>> LanLink::Take()
{
	std::vector<std::pair<unsigned, std::string>> out;
	if (s_) out.swap(s_->inbox);
	return out;
}

void LanLink::Close()
{
	if (!s_) return;
	for (Line &l : s_->lines) {
		if (l.s == INVALID_SOCKET) continue;
		if (!l.calling) {
			// Something left unread would make Windows cut the line at once, with what was sent still on its way.
			Flush(l);
			shutdown(l.s, SD_SEND);
			Fill(l);
		}
		Hang(l);
	}
	for (Line &l : s_->callers) Hang(l);
	if (s_->listener != INVALID_SOCKET) closesocket(s_->listener);
	s_.reset();
	WSACleanup();
}
