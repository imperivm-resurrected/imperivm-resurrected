// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "mods/modclash.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

#include "mods/menuart.h"
#include "mods/modrules.h"
#include "mods/rootrules.h"

namespace {

struct Owner {
	size_t mod;
	bool loose;
	uint64_t hash;
};

struct Shared {
	std::string key;
	std::string path;
	int kind = kClashCosmetic;
	std::vector<Owner> owners;
	size_t fallback = 0;
};

// The menu skin and the main menu screen are the themes' now (docs/plans/skins-after-ui-redesign.md): a pack's copy is never what the player sees, so two
// packs that both carry one are not sharing anything. The same rules as the root files and the menu patches use (mods/rootrules.h, mods/menuart.h).
bool DeadMenuPath(const std::string &path)
{
	return mods_impl::RootIsMenuSkin(mods_impl::RootGamePath(path)) || IsMenuShellFile(path);
}

std::string Folded(const std::string &s)
{
	std::string out = s;
	for (char &c : out) {
		if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
	}
	return out;
}

bool Names(const std::vector<std::string> &list, const std::string &id)
{
	if (id.empty()) return false;
	const std::string want = Folded(id);
	for (const std::string &x : list) {
		if (Folded(x) == want) return true;
	}
	return false;
}

bool Declared(const ClashMod &a, const ClashMod &b)
{
	return Names(a.declares, b.id) || Names(b.declares, a.id);
}

std::pair<size_t, size_t> Key(size_t a, size_t b)
{
	return a < b ? std::make_pair(a, b) : std::make_pair(b, a);
}

std::vector<size_t> ModsWithId(const std::vector<ClashMod> &ordered, const std::string &id)
{
	std::vector<size_t> out;
	if (id.empty()) return out;
	const std::string want = Folded(id);
	for (size_t i = 0; i < ordered.size(); i++) {
		if (Folded(ordered[i].id) == want) out.push_back(i);
	}
	return out;
}

bool SameValue(const PatchedValue &a, const PatchedValue &b)
{
	return a.removed == b.removed && (a.removed || a.value == b.value);
}

std::vector<ValueClash> ValueClashes(const std::vector<ClashMod> &ordered)
{
	typedef std::pair<std::string, std::string> ValueKey;
	std::map<ValueKey, std::vector<std::pair<size_t, const PatchedValue *>>> setters;
	for (size_t i = 0; i < ordered.size(); i++) {
		std::map<ValueKey, const PatchedValue *> last;
		for (const PatchedValue &v : ordered[i].values) {
			if (!DeadMenuPath(v.file)) last[{v.file, v.key}] = &v;
		}
		for (const auto &kv : last) setters[kv.first].push_back({i, kv.second});
	}
	std::map<std::pair<size_t, size_t>, ValueClash> lost;
	for (const auto &kv : setters) {
		const size_t used = kv.second[0].first;
		const PatchedValue &kept = *kv.second[0].second;
		for (size_t k = 1; k < kv.second.size(); k++) {
			const size_t other = kv.second[k].first;
			if (SameValue(kept, *kv.second[k].second) || Declared(ordered[used], ordered[other])) continue;
			lost[{used, other}].values.push_back(kept);
		}
	}
	std::vector<ValueClash> out;
	for (auto &kv : lost) {
		kv.second.used = ordered[kv.first.first].folder;
		kv.second.lost = ordered[kv.first.second].folder;
		out.push_back(std::move(kv.second));
	}
	return out;
}

}

int ClashKindOf(const std::string &path)
{
	if (mods_impl::IsGameplayPath(path)) return kClashGameplay;
	if (mods_impl::IsContentPath(path)) return kClashContent;
	return kClashCosmetic;
}

std::vector<RulesetShared> RulesetCompare(const std::vector<RulesetClashMod> &rulesets)
{
	std::vector<ClashMod> mods;
	for (const RulesetClashMod &r : rulesets) {
		ClashMod m;
		m.folder = r.pack + "\n" + r.layer;
		m.paths = r.paths;
		m.loose = r.loose;
		m.values = r.values;
		mods.push_back(std::move(m));
	}
	const ClashReport report = ClashAnalyze(mods, {});
	auto indexOf = [&](const std::string &folder) {
		for (size_t i = 0; i < mods.size(); i++) {
			if (mods[i].folder == folder) return i;
		}
		return mods.size();
	};
	std::map<std::pair<size_t, size_t>, RulesetShared> found;
	auto entry = [&](const std::string &x, const std::string &y) -> RulesetShared * {
		const size_t a = indexOf(x), b = indexOf(y);
		if (a >= mods.size() || b >= mods.size() || rulesets[a].pack == rulesets[b].pack) return nullptr;
		RulesetShared &s = found[Key(a, b)];
		const size_t lo = std::min(a, b), hi = std::max(a, b);
		s.packA = rulesets[lo].pack;
		s.layerA = rulesets[lo].layer;
		s.packB = rulesets[hi].pack;
		s.layerB = rulesets[hi].layer;
		return &s;
	};
	for (const ClashPair &p : report.pairs) {
		if (p.gameplay == 0) continue;
		if (RulesetShared *s = entry(p.a, p.b)) s->files = p.gameplay;
	}
	for (const ValueClash &v : report.values) {
		if (RulesetShared *s = entry(v.used, v.lost)) s->values += static_cast<int>(v.values.size());
	}
	std::vector<RulesetShared> out;
	for (auto &kv : found) {
		if (kv.second.files || kv.second.values) out.push_back(kv.second);
	}
	return out;
}

ClashReport ClashAnalyze(const std::vector<ClashMod> &ordered, const std::vector<ClashChoice> &choices, const std::vector<ClashFileChoice> &fileChoices)
{
	const size_t n = ordered.size();
	// The key is the path the engine looks a file up by (lowercase, "/", the volume turned into its real folder: gameres/x.bmp is ui/x.bmp), so
	// two packs that spell it differently still share it. The spelling shown is the first owner's.
	std::map<std::string, std::vector<Owner>> owners;
	std::map<std::string, std::string> spelling;
	for (size_t i = 0; i < n; i++) {
		std::vector<std::string> loose = ordered[i].loose;
		std::sort(loose.begin(), loose.end());
		std::vector<std::string> paths = ordered[i].paths;
		std::sort(paths.begin(), paths.end());
		paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
		for (const std::string &p : paths) {
			const std::string key = mods_impl::RootGamePath(p);
			if (DeadMenuPath(key)) continue;
			const bool isLoose = std::binary_search(loose.begin(), loose.end(), p);
			const auto known = ordered[i].hash.find(p);
			const uint64_t hash = known == ordered[i].hash.end() ? 0 : known->second;
			std::vector<Owner> &list = owners[key];
			spelling.emplace(key, p);
			if (!list.empty() && list.back().mod == i) {
				list.back().loose = list.back().loose || isLoose;
				if (list.back().hash != hash) list.back().hash = 0;
			}
			else list.push_back({i, isLoose, hash});
		}
	}
	std::vector<Shared> shared;
	std::map<std::pair<size_t, size_t>, ClashPair> pairs;
	for (auto &o : owners) {
		if (o.second.size() < 2) continue;
		Shared s;
		s.key = o.first;
		s.path = spelling[o.first];
		s.kind = ClashKindOf(o.first);
		s.owners = std::move(o.second);
		s.fallback = s.owners[0].mod;
		for (const Owner &w : s.owners) {
			if (w.loose) {
				s.fallback = w.mod;
				break;
			}
		}
		// The same bytes in two packs are one file: they make no pair, no winner and no problem. A path whose owners are all the same is not shown.
		const auto same = [](const Owner &x, const Owner &y) { return x.hash != 0 && x.hash == y.hash; };
		if (std::all_of(s.owners.begin(), s.owners.end(), [&](const Owner &w) { return same(w, s.owners[0]); })) continue;
		for (size_t x = 0; x < s.owners.size(); x++) {
			for (size_t y = x + 1; y < s.owners.size(); y++) {
				if (same(s.owners[x], s.owners[y])) continue;
				ClashPair &pr = pairs[Key(s.owners[x].mod, s.owners[y].mod)];
				pr.files++;
				if (s.kind == kClashGameplay) pr.gameplay++;
				if (s.kind == kClashContent) pr.content++;
				// Every pair that differs shares the gameplay file, not only the winner with each loser: two packs that both lost to a third still clash with each other.
				// Except two losers whose winner names both: that is a compatibility patch, and it is what serves the file.
				const size_t a = s.owners[x].mod, b = s.owners[y].mod;
				const bool patched = a != s.fallback && b != s.fallback && Declared(ordered[s.fallback], ordered[a]) && Declared(ordered[s.fallback], ordered[b]);
				if (s.kind == kClashGameplay && !patched && !Declared(ordered[a], ordered[b])) pr.problem = true;
			}
		}
		shared.push_back(std::move(s));
	}
	ClashReport out;
	std::map<std::pair<size_t, size_t>, size_t> pairAt;
	for (auto &kv : pairs) {
		pairAt[kv.first] = out.pairs.size();
		ClashPair &pr = kv.second;
		pr.a = ordered[kv.first.first].folder;
		pr.b = ordered[kv.first.second].folder;
		pr.declared = Declared(ordered[kv.first.first], ordered[kv.first.second]);
		pr.choosable = pr.gameplay == 0 && pr.content == 0;
		out.pairs.push_back(pr);
	}
	std::set<std::pair<size_t, size_t>> allowed;
	for (const ClashChoice &c : choices) {
		for (size_t u : ModsWithId(ordered, c.use)) {
			for (size_t v : ModsWithId(ordered, c.over)) {
				const auto it = pairs.find(Key(u, v));
				if (u != v && it != pairs.end() && it->second.choosable) allowed.insert({u, v});
			}
		}
	}
	std::map<std::string, std::string> fileUse;
	for (const ClashFileChoice &c : fileChoices) {
		if (!c.path.empty() && !c.use.empty()) fileUse[mods_impl::RootGamePath(c.path)] = Folded(c.use);
	}
	for (const Shared &s : shared) {
		size_t used = s.fallback;
		bool fileChosen = false;
		if (s.kind == kClashCosmetic) {
			for (size_t step = 0; step < s.owners.size(); step++) {
				size_t next = used;
				for (const Owner &w : s.owners) {
					if (w.mod != used && w.loose && allowed.count({w.mod, used})) {
						next = w.mod;
						break;
					}
				}
				if (next == used) break;
				used = next;
			}
			const auto chosen = fileUse.find(s.key);
			if (chosen != fileUse.end()) {
				for (const Owner &w : s.owners) {
					if (w.loose && Folded(ordered[w.mod].id) == chosen->second) {
						used = w.mod;
						fileChosen = true;
						break;
					}
				}
			}
		}
		for (size_t x = 0; x < s.owners.size(); x++) {
			for (size_t y = x + 1; y < s.owners.size(); y++) {
				const Owner &ox = s.owners[x], &oy = s.owners[y];
				if (ox.hash != 0 && ox.hash == oy.hash) continue;
				if (used != ox.mod && used != oy.mod) continue;
				const auto key = Key(ox.mod, oy.mod);
				ClashPair &pr = out.pairs[pairAt[key]];
				(used == key.first ? pr.aWins : pr.bWins)++;
			}
		}
		ClashFile f;
		f.path = s.path;
		f.kind = s.kind;
		f.fileChosen = fileChosen;
		for (const Owner &w : s.owners) {
			f.folders.push_back(ordered[w.mod].folder);
			f.loose.push_back(w.loose);
		}
		f.fallback = ordered[s.fallback].folder;
		f.used = ordered[used].folder;
		out.files.push_back(std::move(f));
	}
	out.values = ValueClashes(ordered);
	return out;
}
