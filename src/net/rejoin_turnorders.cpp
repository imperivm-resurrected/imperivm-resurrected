// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "net/turnqueue.h"
#include "net/rejoin_internal.h"
#include "addr/engine.h"
#include "addr/net.h"
#include "addr/state.h"
#include "game/gamelayout.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

namespace rejoin_impl {
namespace {
constexpr unsigned kHeader = 9, kTrailer = 2;
using Checksum = uint16_t(__cdecl *)(const char *, unsigned);
using Free = void(__cdecl *)(void *);
using AddCommand = void(__fastcall *)(void *pump, void *edx, int *command);
using FileCtor = void *(__fastcall *)(void *, void *, const char *, unsigned);
using Attach = void(__fastcall *)(void *, void *, void *, int);
using Position = unsigned(__fastcall *)(void *);
using Codec = int(__fastcall *)(void *, void *, void *, void **);
ThisOnly_t g_executeQueued = nullptr;

void __fastcall FlushTurnOrders(void *pump)
{
	bool handled = false;
	GuardTurnFlush(pump, handled);
	if (!handled) g_executeQueued(pump);
}

template <class T> T Load(const char *data)
{
	T value;
	memcpy(&value, data, sizeof value);
	return value;
}

// The native reader allocates vectors and strings from lengths in the stream.
// Bound those reads and check the seat before the registry sees any bytes.
// Every record starts with a 16-bit class id and a player byte.
unsigned CommandBytes(const char *p, unsigned left, unsigned seat)
{
	if (left < 3 || static_cast<unsigned char>(p[2]) != seat) return 0;
	const unsigned id = Load<uint16_t>(p);
	switch (id) {
	case 0: // UI
	case 1: // default
	case 9: // use item
	case 15: { // multiple UI
		if (left < 4) return 0;
		const unsigned flags = static_cast<unsigned char>(p[3]);
		const unsigned extra = (flags & 4 ? 2 : 0) + (flags & 8 ? 2 : 0) + (flags & 16 ? 2 : 0);
		const unsigned suffix = id == 1 ? 0 : id == 15 ? 3 : 2;
		return 4 + extra + suffix;
	}
	case 5:
	case 6:
		return left >= 5 ? 5 + 2 * Load<uint16_t>(p + 3) : 0;
	case 13: // unit name after player and position
	case 14: // message
	case 16: { // chat with trailing position and recipient mask
		const unsigned prefix = id == 13 ? 15 : 3;
		const unsigned fixed = prefix + 4 + (id == 16 ? 10 : 0);
		if (left < fixed) return 0;
		const unsigned text = Load<uint32_t>(p + prefix);
		return text <= left - fixed ? fixed + text : 0;
	}
	default: {
		// Fixed-size records in this build's CCmdRegistry. Index 11 is unregistered.
		static constexpr unsigned sizes[] = {0, 0, 9, 7, 3, 0, 0, 8, 4, 0, 17, 0, 3, 0, 0, 0, 0, 19, 11, 3, 7, 7, 10};
		return id < sizeof sizes / sizeof sizes[0] ? sizes[id] : 0;
	}
	}
}

bool Valid(const turns::Input &input)
{
	const std::string &packet = input.packet;
	if (input.seat >= turns::kSeats || !input.Valid() || packet.size() < kHeader + kTrailer) return false;
	const unsigned end = static_cast<unsigned>(packet.size()) - kTrailer;
	if (Load<uint16_t>(packet.data() + end) != reinterpret_cast<Checksum>(addr::kTickPacketChecksum)(packet.data(), end)) return false;
	unsigned pos = kHeader;
	for (unsigned i = 0; i < input.commands; ++i) {
		const unsigned bytes = CommandBytes(packet.data() + pos, end - pos, input.seat);
		if (!bytes || bytes > end - pos) return false;
		pos += bytes;
	}
	return pos == end;
}

void Release(void *cmd)
{
	reinterpret_cast<ThisInt_t>(Vt(cmd)[2])(cmd, nullptr, 1);
}

bool Capture(char *t, unsigned seat, bool pause, turns::Input &input)
{
	auto game = static_cast<char *>(Game());
	if (!t || !game || seat >= turns::kSeats || Field<unsigned>(t, 0x4c) != seat ||
		layout::LocalPlayer(game) != layout::PlayerAt(game, seat) || Field<int>(t, 0x54) < 0) return false;
	auto pump = Field<char *>(t, 0x28);
	if (!pump) return false;
	auto list = pump + 0xf4 + seat * 12;
	const unsigned count = Field<unsigned>(list, 8);
	input.seat = seat;
	input.commands = 0;
	input.packet.clear();
	if (!count && !pause) return true;

	const auto head = Field<char *>(list, 4);
	if (!head) return false;
	auto node = Field<char *>(head, 0);
	void *originals[turns::kMaxCommands];
	char *nodes[turns::kMaxCommands];
	unsigned total = 0;
	for (; total < count; ++total) {
		if (!node || node == head) return false;
		auto cmd = Field<void *>(node, 8);
		if (!cmd || Field<void *>(cmd, 4) != layout::LocalPlayer(game)) return false;
		if (total < turns::kMaxCommands) {
			originals[total] = cmd;
			nodes[total] = node;
		}
		node = Field<char *>(node, 0);
	}
	if (node != head) return false;
	char *last = Field<char *>(head, 4);

	// BuildLocalTick reads the local list but caches the packet in a three-turn
	// ring. Give it a private ring so the last native packet stays intact.
	const auto build = [&]() {
		alignas(8) char scratch[0x400] = {};
		memcpy(scratch, t, 0xa4);
		*reinterpret_cast<int *>(scratch + 0x68) = pause;
		reinterpret_cast<ThisOnly_t>(addr::kBuildLocalTick)(scratch);
		auto record = Record(scratch, seat, Field<int>(scratch, 0x54));
		const auto bytes = Field<unsigned>(record, 0x10);
		auto packet = Field<char *>(record, 0x14);
		input.packet.clear();
		if (!packet) return false;
		if (bytes <= turns::kMaxPacket) input.packet.assign(packet, bytes);
		reinterpret_cast<Free>(addr::kGameFree)(packet);
		return Valid(input);
	};
	// More orders than fit in a turn's packet, from a big army or after a wait: the first ones go now, in a list cut short meanwhile, and the
	// rest stay for the next.
	const auto link = [](char *from, char *to) {
		*reinterpret_cast<char **>(from) = to;
		*reinterpret_cast<char **>(to + 4) = from;
	};
	unsigned take = count < turns::kMaxCommands ? count : turns::kMaxCommands;
	for (;; take /= 2) {
		char *rest = take && take < count ? Field<char *>(nodes[take - 1], 0) : nullptr;
		if (rest) {
			link(nodes[take - 1], head);
			*reinterpret_cast<unsigned *>(list + 8) = take;
		}
		input.commands = take;
		const bool ok = build();
		if (ok && take) reinterpret_cast<ThisOnly_t>(addr::kClearCommandList)(list);
		if (rest) {
			link(ok ? head : nodes[take - 1], rest);
			link(last, head);
			*reinterpret_cast<unsigned *>(list + 8) = ok ? count - take : count;
		}
		if (ok) break;
		if (take <= 1) return false;
	}
	for (unsigned i = 0; i < take; ++i) Release(originals[i]);
	return true;
}

std::string MessageText(const void *cmd)
{
	const char *s = static_cast<const char *>(cmd) + 0xc;
	const unsigned size = Field<unsigned>(s, 0x14);
	const char *text = Field<unsigned>(s, 0x18) < 0x10 ? s + 4 : Field<const char *>(s, 4);
	return text && size < 256 ? std::string(text, size) : std::string();
}

struct Staged {
	void *objects[turns::kSeats * turns::kMaxCommands];
	unsigned count = 0, transferred = 0;
};

bool ReadCommands(void *registry, void *file, char *stream, const turns::Input &input, Staged &out)
{
	const auto read = reinterpret_cast<Codec>(Vt(registry)[11]);
	const auto position = reinterpret_cast<Position>(Vt(file)[9]);
	auto owner = layout::PlayerAt(static_cast<char *>(Game()), input.seat);
	const unsigned length = static_cast<unsigned>(input.packet.size()) - kHeader - kTrailer;
	unsigned pos = 0;
	for (unsigned i = 0; i < input.commands; ++i) {
		const char *p = input.packet.data() + kHeader + pos;
		const unsigned bytes = CommandBytes(p, length - pos, input.seat);
		if (!bytes || bytes > length - pos || position(file) != pos) return false;
		void *cmd = nullptr;
		const int err = read(registry, nullptr, stream, &cmd);
		if (!cmd) return false;
		out.objects[out.count++] = cmd;
		pos += bytes;
		const unsigned id = Load<uint16_t>(p);
		if (err || position(file) != pos || Field<unsigned>(cmd, 8) != id || Field<void *>(cmd, 4) != owner) return false;
		if ((id == 0 || id == 15) && !Field<void *>(cmd, 0x20)) return false;
	}
	return pos == length;
}

bool DecodeInput(void *registry, const turns::Input &input, Staged &out)
{
	alignas(8) char stream[0x60] = {};
	const unsigned length = static_cast<unsigned>(input.packet.size()) - kHeader - kTrailer;
	void *storage = reinterpret_cast<OperatorNew_t>(addr::kOperatorNew)(0x24);
	if (!storage) return false;
	void *file = reinterpret_cast<FileCtor>(addr::kTickMemoryFileCtor)(storage, nullptr, input.packet.data() + kHeader, length);
	if (!file) {
		reinterpret_cast<Free>(addr::kGameFree)(storage);
		return false;
	}
	reinterpret_cast<ThisInt_t>(addr::kStreamLoadCtor)(stream, nullptr, 1);
	reinterpret_cast<Attach>(addr::kTickStreamAttach)(stream, nullptr, file, 1);
	bool ok = false;
	__try {
		ok = ReadCommands(registry, file, stream, input, out);
	}
	__finally {
		reinterpret_cast<ThisOnly_t>(addr::kTickStreamClose)(stream);
		reinterpret_cast<ThisOnly_t>(addr::kTickStreamDtor)(stream);
	}
	return ok;
}

bool Apply(char *t, const turns::Frame &frame, Staged &out, turns::DropWait::Order &order)
{
	if (!t || !Game() || frame.inputs.size() > turns::kSeats) return false;
	auto pump = Field<char *>(t, 0x28);
	auto registry = *reinterpret_cast<void **>(addr::kCmdRegistry);
	if (!pump || !registry) return false;
	unsigned floor = 0;
	for (const auto &in : frame.inputs) {
		if (in.seat < floor || !Valid(in)) return false;
		floor = in.seat + 1;
	}
	for (const auto &in : frame.inputs) {
		if (in.commands && !DecodeInput(registry, in, out)) return false;
	}
	for (unsigned i = 0; i < out.count; ++i) order = (std::max)(order, TurnOrderKind(out.objects[i]));
	// The engine owns an object as soon as it enters AddCommand. A rejected
	// record above leaves the live execution queue completely untouched.
	while (out.transferred < out.count) {
		auto cmd = static_cast<int *>(out.objects[out.transferred++]);
		reinterpret_cast<AddCommand>(addr::kAddCommand)(pump, nullptr, cmd);
	}
	return true;
}
}

turns::DropWait::Order TurnOrderKind(const void *cmd)
{
	using Order = turns::DropWait::Order;
	const uintptr_t slot = Field<uintptr_t>(cmd, 0) + 0x10;
	if (slot == addr::kCmdMessageExecSlot) return MessageText(cmd).compare(0, strlen(kMagicPrefix), kMagicPrefix) == 0 ? Order::Back : Order::Runs;
	const uintptr_t execute = *reinterpret_cast<const uintptr_t *>(slot);
	return execute == addr::kWantsToQuitExecute || execute == addr::kSurrenderExecute || execute == addr::kChatMessageExecute ? Order::Runs : Order::None;
}

bool InstallTurnOrders()
{
	return HookAt(addr::kCmdPumpExecuteQueued, reinterpret_cast<void *>(&FlushTurnOrders), reinterpret_cast<void **>(&g_executeQueued));
}

bool CaptureTurnOrders(char *t, unsigned seat, bool pause, turns::Input &input)
{
	__try {
		return Capture(t, seat, pause, input);
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool JoinTurnOrders(turns::Input &first, const turns::Input &second)
{
	const unsigned body = static_cast<unsigned>(second.packet.size());
	if (!Valid(first) || !Valid(second) || first.seat != second.seat || (first.Pauses() && second.Pauses()) ||
		first.commands + second.commands > turns::kMaxCommands || first.packet.size() + body - kHeader - kTrailer > turns::kMaxPacket) return false;
	std::string packet = first.packet.substr(0, first.packet.size() - kTrailer);
	packet.append(second.packet, kHeader, body - kHeader - kTrailer);
	packet[6] = static_cast<char>(packet[6] | (second.packet[6] & 1));
	const uint16_t sum = reinterpret_cast<Checksum>(addr::kTickPacketChecksum)(packet.data(), static_cast<unsigned>(packet.size()));
	packet.append(reinterpret_cast<const char *>(&sum), sizeof sum);
	first.packet.swap(packet);
	first.commands += second.commands;
	return true;
}

bool ApplyTurnOrders(char *t, const turns::Frame &frame, turns::DropWait::Order &order)
{
	Staged staged;
	__try {
		__try {
			return Apply(t, frame, staged, order);
		}
		__finally {
			while (staged.transferred < staged.count) Release(staged.objects[staged.transferred++]);
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}
}
