// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/lagvote.h"
#include <algorithm>
#include <charconv>
#include <string_view>
#include <utility>

namespace lagvote {
namespace {
class Fields {
public:
	explicit Fields(const std::string &s) : rest(s) {}
	bool Header(char &type, uint64_t match)
	{
		if (rest.size() < 3 || rest.size() > 512 || rest[1] != ' ') return false;
		type = rest[0];
		rest.remove_prefix(1);
		uint64_t value = 0;
		return Number(value) && match != 0 && value == match;
	}
	bool Number(uint64_t &value)
	{
		if (rest.size() < 2 || rest.front() != ' ') return false;
		const char *end = rest.data() + rest.size();
		const auto result = std::from_chars(rest.data() + 1, end, value);
		if (result.ec != std::errc{} || (result.ptr != end && *result.ptr != ' ')) return false;
		rest.remove_prefix(static_cast<size_t>(result.ptr - rest.data()));
		return true;
	}
	bool Done() const { return rest.empty(); }
private:
	std::string_view rest;
};

bool Member(const std::vector<uint64_t> &roster, uint64_t id)
{
	return std::binary_search(roster.begin(), roster.end(), id);
}
}

bool ValidRoster(const std::vector<uint64_t> &roster)
{
	return roster.size() >= 3 && roster.size() <= 8 && roster.front() != 0 && std::is_sorted(roster.begin(), roster.end()) &&
		std::adjacent_find(roster.begin(), roster.end()) == roster.end();
}

std::string Encode(uint64_t match, const Observation &r)
{
	return "G " + std::to_string(match) + " " + std::to_string(r.sample) + " " + std::to_string(static_cast<unsigned>(r.state)) + " " + std::to_string(r.target);
}

bool ReadObservation(const std::string &wire, uint64_t match, uint64_t from, Observation &out)
{
	Fields f(wire);
	char type = 0;
	Observation r;
	uint64_t state = 0;
	if (!f.Header(type, match) || type != 'G' || !from || !f.Number(r.sample) || !r.sample || !f.Number(state) ||
		state > static_cast<unsigned>(PingState::Ambiguous) || !f.Number(r.target) || !f.Done()) return false;
	r.from = from;
	r.state = static_cast<PingState>(state);
	const bool namesPlayer = r.state == PingState::High || r.state == PingState::Repeated;
	if (namesPlayer != (r.target != 0) || r.target == from) return false;
	out = r;
	return true;
}

std::string Encode(const Election &v)
{
	std::string out = std::string(1, static_cast<char>(v.phase)) + " " + std::to_string(v.match) + " " +
		std::to_string(v.id) + " " + std::to_string(v.target);
	for (uint64_t id : v.roster) out += " " + std::to_string(id);
	return out;
}

bool ReadElection(const std::string &wire, uint64_t match, Election &out)
{
	Fields f(wire);
	char type = 0;
	Election v;
	if (!f.Header(type, match) || !f.Number(v.id) || !v.id || !f.Number(v.target)) return false;
	v.phase = static_cast<Phase>(type);
	if (v.phase != Phase::Open && v.phase != Phase::Passed && v.phase != Phase::NoMajority && v.phase != Phase::Cancelled) return false;
	v.match = match;
	while (!f.Done()) {
		uint64_t id = 0;
		if (v.roster.size() >= 8 || !f.Number(id)) return false;
		v.roster.push_back(id);
	}
	if (!ValidRoster(v.roster) || !Member(v.roster, v.target)) return false;
	out = std::move(v);
	return true;
}

std::string Encode(const Action &a)
{
	return std::string(1, static_cast<char>(a.kind)) + " " + std::to_string(a.match) + " " + std::to_string(a.id) + " " + std::to_string(a.target);
}

bool ReadAction(const std::string &wire, uint64_t match, Action &out)
{
	Fields f(wire);
	char type = 0;
	Action a;
	if (!f.Header(type, match) || !f.Number(a.id) || !a.id || !f.Number(a.target) || !a.target || !f.Done()) return false;
	a.kind = static_cast<Act>(type);
	if (a.kind != Act::Propose && a.kind != Act::Yes && a.kind != Act::No) return false;
	a.match = match;
	out = a;
	return true;
}

uint64_t Candidate(const std::vector<uint64_t> &roster, uint64_t host, const std::vector<Observation> &reports)
{
	if (!ValidRoster(roster) || !Member(roster, host)) return 0;
	const auto primary = std::find_if(reports.begin(), reports.end(), [host](const Observation &r) { return r.from == host; });
	if (primary == reports.end() || primary->state != PingState::Repeated || primary->target == host || !Member(roster, primary->target)) return 0;
	bool agreed = false;
	for (const Observation &r : reports) {
		if (!Member(roster, r.from) || r.from == primary->target) continue;
		if (r.state == PingState::Ambiguous || (r.target && r.target != primary->target)) return 0;
		if (r.from != host && r.target == primary->target && r.state == PingState::Repeated) agreed = true;
	}
	return agreed ? primary->target : 0;
}

int Needed(const std::vector<uint64_t> &roster) { return roster.empty() ? 0 : static_cast<int>((roster.size() - 1) / 2 + 1); }

void Ballots::Record(const Election &v, uint64_t voter, const Action &a)
{
	if (v.phase == Phase::Open && a.match == v.match && a.id == v.id && a.target == v.target && voter != v.target && Member(v.roster, voter) &&
		(a.kind == Act::Yes || a.kind == Act::No)) cast.emplace(voter, a.kind == Act::Yes);
}

int Ballots::Yes() const
{
	return static_cast<int>(std::count_if(cast.begin(), cast.end(), [](const auto &b) { return b.second; }));
}

Phase Ballots::Result(const Election &v, bool stillEligible, uint64_t elapsedMs) const
{
	if (!stillEligible) return Phase::Cancelled;
	const int needed = Needed(v.roster);
	const int yes = Yes();
	if (yes >= needed) return Phase::Passed;
	const int remaining = static_cast<int>(v.roster.size() - 1 - cast.size());
	if (elapsedMs >= kVotingMs || yes + remaining < needed) return Phase::NoMajority;
	return Phase::Open;
}
}
