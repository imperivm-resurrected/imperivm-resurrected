// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/syncdiag.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace {
const char *const kSyncCounterNames[8] = {"slots", "threads", "pathfinder", "exploration", "scriptstate", "netcmds", "extra", "ai"};
}

const char *SyncCounterName(int index)
{
	return index >= 0 && index < 8 ? kSyncCounterNames[index] : "?";
}

namespace {

const char kSyncHeader[] = "SYNC1";

std::vector<std::string> Split(const std::string &text, char sep)
{
	std::vector<std::string> out;
	size_t p = 0;
	for (;;) {
		const size_t e = text.find(sep, p);
		out.push_back(text.substr(p, e == std::string::npos ? std::string::npos : e - p));
		if (e == std::string::npos) break;
		p = e + 1;
	}
	return out;
}

std::vector<std::pair<std::string, std::string>> SignatureParts(const std::string &signature)
{
	std::vector<std::pair<std::string, std::string>> out;
	if (signature.empty()) return out;
	for (const std::string &part : Split(signature, ',')) {
		const size_t eq = part.find('=');
		if (eq == std::string::npos) out.push_back({part, ""});
		else out.push_back({part.substr(0, eq), part.substr(eq + 1)});
	}
	return out;
}

std::string PartName(const std::string &key)
{
	if (key == "nt") return "network turns";
	if (key == "pf") return "Config.ini NewPF";
	if (key == "ai") return "Config.ini AIEnabled";
	if (key == "it") return "Config.ini InvalidTerrains";
	if (key == "cf") return "crash protection";
	if (key == "rj") return "rejoin patches";
	if (key == "nd") return "drop patches";
	return key;
}

}

uint32_t SyncSnapshot::Hash() const
{
	uint32_t h = 0;
	for (uint32_t c : counters) h ^= c;
	return h;
}

std::string SyncCounterDiff(const uint32_t a[8], const uint32_t b[8])
{
	std::string out;
	for (int i = 0; i < 8; i++) {
		if (a[i] == b[i]) continue;
		if (!out.empty()) out += ", ";
		out += kSyncCounterNames[i];
	}
	return out;
}

std::string SyncSnapshotDiff(const SyncSnapshot &a, const SyncSnapshot &b)
{
	std::string out = SyncCounterDiff(a.counters, b.counters);
	auto add = [&](bool differs, const char *what) {
		if (!differs) return;
		if (!out.empty()) out += ", ";
		out += what;
	};
	add(a.turn != b.turn, "turn size");
	add(a.mask != b.mask, "players");
	add(a.speed != b.speed, "speed");
	add(a.clock != b.clock, "clock");
	return out;
}

bool SyncFirstDifference(const std::vector<SyncSnapshot> &mine, const std::vector<SyncSnapshot> &theirs, int32_t &tick, std::string &what)
{
	bool found = false;
	for (const SyncSnapshot &t : theirs) {
		const SyncSnapshot *m = SyncFind(mine, t.tick);
		if (!m || (found && t.tick >= tick)) continue;
		const std::string diff = SyncSnapshotDiff(*m, t);
		if (diff.empty()) continue;
		found = true;
		tick = t.tick;
		what = diff;
	}
	return found;
}

std::string SyncSnapshotLine(const SyncSnapshot &s)
{
	char line[200];
	sprintf_s(line, "%d %08x %08x %08x %08x %08x %08x %08x %08x %u %u %02x %u %u %08x", s.tick, s.counters[0], s.counters[1], s.counters[2], s.counters[3],
		s.counters[4], s.counters[5], s.counters[6], s.counters[7], s.turn, s.delay, s.mask, s.speed, s.clock, s.seed);
	return line;
}

bool SyncSnapshotParse(const std::string &line, SyncSnapshot &out)
{
	SyncSnapshot s;
	const int n = sscanf_s(line.c_str(), "%d %x %x %x %x %x %x %x %x %u %u %x %u %u %x", &s.tick, &s.counters[0], &s.counters[1], &s.counters[2], &s.counters[3],
		&s.counters[4], &s.counters[5], &s.counters[6], &s.counters[7], &s.turn, &s.delay, &s.mask, &s.speed, &s.clock, &s.seed);
	if (n != 14 && n != 15) return false;
	out = s;
	return true;
}

std::string SyncEncode(bool reply, int32_t desyncTick, const std::vector<SyncSnapshot> &snapshots)
{
	std::string out = std::string(kSyncHeader) + " " + (reply ? "1" : "0") + " " + std::to_string(desyncTick) + "\n";
	for (const SyncSnapshot &s : snapshots) out += SyncSnapshotLine(s) + "\n";
	return out;
}

bool SyncDecode(const std::string &text, bool &reply, int32_t &desyncTick, std::vector<SyncSnapshot> &snapshots)
{
	snapshots.clear();
	const std::vector<std::string> lines = Split(text, '\n');
	char head[8] = {};
	int r = 0, tick = 0;
	if (lines.empty() || sscanf_s(lines[0].c_str(), "%7s %d %d", head, static_cast<unsigned>(sizeof(head)), &r, &tick) != 3) return false;
	if (std::string(head) != kSyncHeader || (r != 0 && r != 1)) return false;
	for (size_t i = 1; i < lines.size(); i++) {
		if (lines[i].empty()) continue;
		SyncSnapshot s;
		if (!SyncSnapshotParse(lines[i], s)) return false;
		snapshots.push_back(s);
	}
	reply = r == 1;
	desyncTick = tick;
	return true;
}

const SyncSnapshot *SyncFind(const std::vector<SyncSnapshot> &snapshots, int32_t tick)
{
	for (const SyncSnapshot &s : snapshots) {
		if (s.tick == tick) return &s;
	}
	return nullptr;
}

const SyncSnapshot *SyncFindHash(const std::vector<SyncSnapshot> &snapshots, uint32_t hash)
{
	for (const SyncSnapshot &s : snapshots) {
		if (s.Hash() == hash) return &s;
	}
	return nullptr;
}

std::string SyncOpLine(const SyncOp &op)
{
	char line[120];
	sprintf_s(line, "%d %c %u %08x %u %u %08x %08x", op.tick, op.kind, op.handle, op.vt, op.x, op.y, op.from, op.hash);
	return line;
}

namespace {
const char kPieceMagic[4] = {'S', 'Y', 'N', '2'};
constexpr size_t kPieceHead = sizeof(kPieceMagic) + 8 + 4 + 2 + 2;
constexpr size_t kOpBytes = 27, kSnapshotBytes = 15 * 4;
constexpr size_t kMaxPieces = 256;
constexpr size_t kMaxDossier = 12 + kSyncMaxSnapshots * kSnapshotBytes + kSyncMaxOps * kOpBytes;

void Put(std::string &out, uint64_t v, unsigned size)
{
	for (unsigned i = 0; i < size; ++i) out += static_cast<char>(v >> (8 * i));
}

struct Bytes {
	const std::string &data;
	size_t at = 0;

	bool Has(size_t n) const { return data.size() - at >= n; }
	uint64_t Take(unsigned size)
	{
		uint64_t v = 0;
		for (unsigned i = 0; i < size; ++i) v |= static_cast<uint64_t>(static_cast<unsigned char>(data[at++])) << (8 * i);
		return v;
	}
	uint32_t Word() { return static_cast<uint32_t>(Take(4)); }
};

bool SamePlace(const SyncOp &a, const SyncOp &b)
{
	return a.tick == b.tick && a.kind == b.kind && a.handle == b.handle && a.vt == b.vt && a.x == b.x && a.y == b.y;
}
}

std::vector<std::string> SyncDossierEncode(const SyncDossier &d, size_t size)
{
	std::string all;
	const size_t snapshots = (std::min)(d.snapshots.size(), kSyncMaxSnapshots), ops = (std::min)(d.ops.size(), kSyncMaxOps);
	Put(all, snapshots, 4);
	for (size_t i = d.snapshots.size() - snapshots; i < d.snapshots.size(); ++i) {
		const SyncSnapshot &s = d.snapshots[i];
		Put(all, static_cast<uint32_t>(s.tick), 4);
		for (const uint32_t c : s.counters) Put(all, c, 4);
		for (const uint32_t v : {s.turn, s.delay, s.mask, s.speed, s.clock, s.seed}) Put(all, v, 4);
	}
	Put(all, d.opsTotal, 4);
	Put(all, ops, 4);
	for (size_t i = 0; i < ops; ++i) {
		const SyncOp &op = d.ops[i];
		Put(all, static_cast<uint32_t>(op.tick), 4);
		Put(all, op.handle, 2);
		Put(all, static_cast<unsigned char>(op.kind), 1);
		for (const uint32_t v : {op.vt, op.x, op.y, op.from, op.hash}) Put(all, v, 4);
	}
	std::vector<std::string> out;
	if (size <= kPieceHead) return out;
	const size_t each = size - kPieceHead, count = (all.size() + each - 1) / each;
	if (count > kMaxPieces) return out;
	for (size_t i = 0; i < count; ++i) {
		std::string piece(kPieceMagic, sizeof(kPieceMagic));
		Put(piece, d.match, 8);
		Put(piece, static_cast<uint32_t>(d.tick), 4);
		Put(piece, i, 2);
		Put(piece, count, 2);
		out.push_back(piece + all.substr(i * each, each));
	}
	return out;
}

uint64_t SyncDossierReader::Match(const std::string &piece)
{
	if (piece.size() <= kPieceHead || memcmp(piece.data(), kPieceMagic, sizeof(kPieceMagic)) != 0) return 0;
	Bytes in{piece, sizeof(kPieceMagic)};
	return in.Take(8);
}

bool SyncDossierReader::Add(const std::string &piece, SyncDossier &out)
{
	const uint64_t match = Match(piece);
	if (!match) return false;
	Bytes head{piece, sizeof(kPieceMagic) + 8};
	const int32_t tick = static_cast<int32_t>(head.Word());
	const size_t index = static_cast<size_t>(head.Take(2)), count = static_cast<size_t>(head.Take(2));
	if (tick < 0 || !count || count > kMaxPieces || index >= count) return false;
	if (match != match_ || tick != tick_ || pieces_.size() != count) {
		match_ = match;
		tick_ = tick;
		pieces_.assign(count, std::string());
	}
	pieces_[index] = piece.substr(kPieceHead);
	size_t total = 0;
	for (const std::string &p : pieces_) total += p.size();
	if (total > kMaxDossier) {
		pieces_.clear();
		return false;
	}
	std::string all;
	for (const std::string &p : pieces_) {
		if (p.empty()) return false;
		all += p;
	}
	pieces_.clear();
	SyncDossier d;
	d.match = match;
	d.tick = tick;
	Bytes in{all};
	if (!in.Has(4)) return false;
	const size_t snapshots = in.Word();
	if (snapshots > kSyncMaxSnapshots || !in.Has(snapshots * kSnapshotBytes + 8)) return false;
	for (size_t i = 0; i < snapshots; ++i) {
		SyncSnapshot s;
		s.tick = static_cast<int32_t>(in.Word());
		for (uint32_t &c : s.counters) c = in.Word();
		for (uint32_t *v : {&s.turn, &s.delay, &s.mask, &s.speed, &s.clock, &s.seed}) *v = in.Word();
		d.snapshots.push_back(s);
	}
	d.opsTotal = in.Word();
	const size_t ops = in.Word();
	if (ops > kSyncMaxOps || ops > d.opsTotal || all.size() - in.at != ops * kOpBytes) return false;
	for (size_t i = 0; i < ops; ++i) {
		SyncOp op;
		op.tick = static_cast<int32_t>(in.Word());
		op.handle = static_cast<uint16_t>(in.Take(2));
		op.kind = static_cast<char>(in.Take(1));
		// It goes to a text file.
		if (op.kind < 'A' || op.kind > 'Z') return false;
		for (uint32_t *v : {&op.vt, &op.x, &op.y, &op.from, &op.hash}) *v = in.Word();
		d.ops.push_back(op);
	}
	out = std::move(d);
	return true;
}

bool SyncFirstOpDifference(const SyncDossier &a, const SyncDossier &b, size_t &mine, size_t &theirs)
{
	mine = theirs = kSyncNoOp;
	// Two computers may have stopped on different turns: only the ones both sent count.
	const int32_t from = (std::max)(a.tick, b.tick) - 1, to = (std::min)(a.tick, b.tick);
	const auto next = [&](const SyncDossier &d, size_t i) {
		while (i < d.ops.size() && (d.ops[i].tick < from || d.ops[i].tick > to)) ++i;
		return i;
	};
	size_t i = next(a, 0), j = next(b, 0);
	while (i < a.ops.size() && j < b.ops.size() && SamePlace(a.ops[i], b.ops[j])) {
		i = next(a, i + 1);
		j = next(b, j + 1);
	}
	const bool endA = i >= a.ops.size(), endB = j >= b.ops.size();
	// Past what was sent, nothing is known.
	if ((endA && endB) || (endA && a.opsTotal > a.ops.size()) || (endB && b.opsTotal > b.ops.size())) return false;
	if (!endA) mine = i;
	if (!endB) theirs = j;
	return true;
}

std::string SyncCaseText(const std::string &head, const std::vector<SyncCasePlayer> &players)
{
	std::string out = head;
	const auto op = [](const SyncDossier &d, size_t i) { return i == kSyncNoOp ? std::string("(nothing more)") : SyncOpLine(d.ops[i]); };
	const auto told = [](const SyncCasePlayer &p) { return !p.data.snapshots.empty() || p.data.opsTotal; };
	out += "\n[DIFFERENCES]\n";
	for (size_t i = 1; i < players.size(); ++i) {
		const SyncDossier &a = players[0].data, &b = players[i].data;
		out += players[i].name + ":\n";
		if (!told(players[0]) || !told(players[i])) {
			out += "  not known: one of the two has not told its data\n";
			continue;
		}
		int32_t tick = 0;
		std::string what;
		out += SyncFirstDifference(a.snapshots, b.snapshots, tick, what) ? "  first fingerprint that differs: tick " + std::to_string(tick) + ", " + what + "\n" :
			"  the fingerprints are the same on every tick both have\n";
		const SyncSnapshot *seed = nullptr;
		for (const SyncSnapshot &s : b.snapshots) {
			const SyncSnapshot *m = SyncFind(a.snapshots, s.tick);
			if (m && m->seed != s.seed && (!seed || s.tick < seed->tick)) seed = &s;
		}
		out += seed ? "  first random seed that differs: tick " + std::to_string(seed->tick) + "\n" : "  the random seeds are the same on every tick both have\n";
		size_t mine = 0, theirs = 0;
		if (SyncFirstOpDifference(a, b, mine, theirs)) out += "  first operation that differs:\n    mine   " + op(a, mine) + "\n    theirs " + op(b, theirs) + "\n";
		else out += "  no operation that differs in what both sent\n";
	}
	out += "\n# operations: tick kind handle class x y caller fingerprint-after; M moved, R removed (x y = position); S start, C reschedule, P stop, D delete, T time of a timer (x = its id, y = the time)\n";
	for (const SyncCasePlayer &p : players) {
		const SyncDossier &d = p.data;
		out += "\n[PLAYER " + p.name + "] tick " + std::to_string(d.tick) + ", " + std::to_string(d.ops.size()) + " of " + std::to_string(d.opsTotal) + " operations\n";
		if (!told(p)) {
			out += "(nothing yet)\n";
			continue;
		}
		out += "# tick slots threads pathfinder exploration scriptstate netcmds extra ai turn delay players speed clock seed\n";
		for (const SyncSnapshot &s : d.snapshots) out += SyncSnapshotLine(s) + "\n";
		out += "# operations\n";
		for (const SyncOp &o : d.ops) out += SyncOpLine(o) + "\n";
	}
	return out;
}

std::string SimSignatureText(const SimInputs &in)
{
	std::string nt = "off";
	if (in.turnsForced) {
		nt = std::to_string(in.minTick) + "." + std::to_string(in.maxTick) + "." + std::to_string(in.tickPercent) + "." + std::to_string(in.lambda);
	}
	return "nt=" + nt + ",pf=" + std::to_string(in.newPf) + ",ai=" + std::to_string(in.aiEnabled) + ",it=" + std::to_string(in.invalidTerrains) +
		",cf=" + std::to_string(in.crashFixSites) + ",rj=" + (in.rejoinHooks ? "1" : "0") + ",nd=" + (in.dropHooks ? "1" : "0");
}

std::string SimSignatureDiff(const std::string &mine, const std::string &theirs)
{
	const auto a = SignatureParts(mine), b = SignatureParts(theirs);
	std::string out;
	auto add = [&](const std::string &text) { out += (out.empty() ? "" : "; ") + text; };
	for (const auto &p : a) {
		const std::string *other = nullptr;
		for (const auto &q : b) {
			if (q.first == p.first) other = &q.second;
		}
		if (!other) add(PartName(p.first) + " " + p.second + " vs none");
		else if (*other != p.second) add(PartName(p.first) + " " + p.second + " vs " + *other);
	}
	for (const auto &q : b) {
		bool known = false;
		for (const auto &p : a) known = known || p.first == q.first;
		if (!known) add(PartName(q.first) + " none vs " + q.second);
	}
	return out;
}

std::string RulesLevelWithSim(const std::string &rulesLevel, const std::string &signature)
{
	return signature.empty() ? rulesLevel : rulesLevel + "+" + signature;
}

void SplitRulesLevel(const std::string &irlvl, std::string &rulesLevel, std::string &signature)
{
	const size_t plus = irlvl.find('+');
	rulesLevel = irlvl.substr(0, plus);
	signature = plus == std::string::npos ? std::string() : irlvl.substr(plus + 1);
}
