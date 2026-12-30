// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
//
// Offline test of [Mods] LoadNeeded on a body of maps: for every .bfhp (the game's adventures and scenarios, and those inside the packs) it reads the map the way
// the game does (src/mods/needscan.cpp, from the disk in pieces), plans which packs with civilizations it needs (src/mods/needplan.cpp) with the seats left out, and
// checks the plan against the real class ids of the packs: a class a map names that only a pack left out gives (by the id inside its .sc.xml, not by its file name)
// is a MISS. Nothing here runs the game.
//
//   g++ -std=c++17 -O2 -Isrc tools/need-corpus.cpp src/mods/needscan.cpp src/mods/needplan.cpp src/core/hpfs.cpp -o need-corpus
//   need-corpus <game data folder> <folder of the packs> [name only the maps of this one]
//
// The packs are the folders of the second argument that have a civs/ folder with the civilization declarations (mod.json style). Prints one line per map and a summary.
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <regex>
#include <set>
#include <sstream>

#include "core/hpfs.h"
#include "mods/needscan.h"

namespace fs = std::filesystem;

namespace {
std::string Lower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
	return s;
}

std::string Slurp(const fs::path &p)
{
	std::ifstream in(p, std::ios::binary);
	std::ostringstream out;
	out << in.rdbuf();
	return out.str();
}

fs::path ChildNamed(const fs::path &dir, const std::string &name)
{
	std::error_code ec;
	for (const fs::directory_entry &e : fs::directory_iterator(dir, ec)) {
		if (Lower(e.path().filename().string()) == name) return e.path();
	}
	return {};
}

struct ClassFile {
	std::string stem, id;
};

// data/classes/**/*.sc.xml of a folder: the file name without its extension, and the id inside.
std::vector<ClassFile> ClassFiles(const fs::path &root)
{
	std::vector<ClassFile> out;
	const fs::path data = ChildNamed(root, "data");
	const fs::path classes = data.empty() ? fs::path() : ChildNamed(data, "classes");
	if (classes.empty()) return out;
	const std::regex idRe("<class\\b[^>]*?\\bid\\s*=\\s*\"([^\"]*)\"", std::regex::icase);
	std::error_code ec;
	for (const fs::directory_entry &e : fs::recursive_directory_iterator(classes, ec)) {
		const std::string name = Lower(e.path().filename().string());
		if (!e.is_regular_file() || name.size() < 8 || name.compare(name.size() - 7, 7, ".sc.xml") != 0) continue;
		ClassFile f;
		f.stem = name.substr(0, name.size() - 7);
		f.id = f.stem;
		std::ifstream in(e.path(), std::ios::binary);
		std::string head(2000, '\0');
		in.read(&head[0], static_cast<std::streamsize>(head.size()));
		head.resize(static_cast<size_t>(in.gcount()));
		std::smatch m;
		if (std::regex_search(head, m, idRe)) f.id = Lower(m[1].str());
		out.push_back(f);
	}
	return out;
}

struct Pack {
	std::string folder;
	NeedPack plan;
	std::set<std::string> ids;
	std::vector<ClassFile> files;
};

bool ScanFile(const fs::path &path, NeedMapFacts &out)
{
	std::ifstream in(path, std::ios::binary);
	if (!in) return false;
	const uint64_t size = fs::file_size(path);
	const HpfsReader reader = [&](uint64_t at, void *dst, size_t n) {
		in.clear();
		in.seekg(static_cast<std::streamoff>(at));
		in.read(static_cast<char *>(dst), static_cast<std::streamsize>(n));
		return static_cast<size_t>(in.gcount()) == n;
	};
	HpfsFile map;
	return map.OpenReader(reader, size) && NeedScanMap(map, out);
}
}

int main(int argc, char **argv)
{
	if (argc < 3) {
		std::fprintf(stderr, "need-corpus <game data folder> <folder of the packs> [only this pack's maps]\n");
		return 2;
	}
	const fs::path game = argv[1], packsDir = argv[2];
	const std::string only = argc > 3 ? Lower(argv[3]) : "";
	std::set<std::string> gameStems;
	for (const ClassFile &c : ClassFiles(game)) gameStems.insert(c.stem);
	std::vector<Pack> packs;
	std::map<int, std::string> civOwner;
	for (const fs::directory_entry &d : fs::directory_iterator(packsDir)) {
		const fs::path civs = ChildNamed(d.path(), "civs");
		if (!d.is_directory() || civs.empty()) continue;
		Pack p;
		p.folder = d.path().filename().string();
		p.plan.folder = p.folder;
		for (const fs::directory_entry &c : fs::directory_iterator(civs)) {
			std::smatch m;
			const std::string json = Slurp(c.path());
			// A civilization with no index of its own gets one when the game starts: any number from 1000 stands for it here.
			const bool declared = std::regex_search(json, m, std::regex("\"index\"\\s*:\\s*(\\d+)"));
			p.plan.civs.push_back(declared ? std::stoi(m[1].str()) : 1000 + static_cast<int>(civOwner.size()));
			civOwner[p.plan.civs.back()] = p.folder;
		}
		for (const ClassFile &c : ClassFiles(d.path())) {
			if (gameStems.count(c.stem)) continue;
			p.plan.classes.insert(c.stem);
			p.ids.insert(c.id);
			p.files.push_back(c);
		}
		packs.push_back(std::move(p));
	}
	std::sort(packs.begin(), packs.end(), [](const Pack &a, const Pack &b) { return a.folder < b.folder; });
	std::vector<NeedPack> plans;
	for (const Pack &p : packs) plans.push_back(p.plan);
	std::printf("%zu packs with civilizations, %zu class files of the game\n", packs.size(), gameStems.size());

	std::vector<std::pair<std::string, fs::path>> maps;
	std::error_code ec;
	for (const fs::directory_entry &e : fs::recursive_directory_iterator(game, ec)) {
		if (e.is_regular_file() && Lower(e.path().extension().string()) == ".bfhp") maps.push_back({"game", e.path()});
	}
	for (const Pack &p : packs) {
		if (!only.empty() && Lower(p.folder) != only) continue;
		for (const fs::directory_entry &e : fs::recursive_directory_iterator(packsDir / p.folder, ec)) {
			if (e.is_regular_file() && Lower(e.path().extension().string()) == ".bfhp") maps.push_back({p.folder, e.path()});
		}
	}
	std::map<std::string, std::map<size_t, unsigned>> histogram;
	unsigned misses = 0, unreadable = 0, scanned = 0;
	double slowest = 0, total = 0;
	std::string slowestName;
	for (const auto &[owner, path] : maps) {
		if (owner == "game" && !only.empty()) continue;
		NeedMapFacts facts;
		const auto t0 = std::chrono::steady_clock::now();
		const bool ok = ScanFile(path, facts);
		const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
		if (!ok) {
			unreadable++;
			std::printf("UNREADABLE %s (the game would read every pack)\n", path.filename().string().c_str());
			continue;
		}
		scanned++;
		total += ms;
		if (ms > slowest) {
			slowest = ms;
			slowestName = path.filename().string() + " (" + std::to_string(fs::file_size(path) >> 20) + " MB)";
		}
		// A map in a pack keeps that pack (mods_need.cpp: "it has the map").
		std::vector<NeedPack> forMap = plans;
		for (NeedPack &p : forMap) {
			if (p.folder == owner) p.keepWhy = "it has the map";
		}
		const std::vector<NeedVerdict> v = NeedPlanChecked(forMap, facts.civs, facts.facts, [&](size_t pack, const std::string &name) {
			std::vector<std::string> ids;
			for (const ClassFile &c : packs[pack].files) {
				if (c.stem == name) ids.push_back(c.id);
			}
			return ids;
		});
		size_t loaded = 0;
		std::string line;
		for (size_t i = 0; i < packs.size(); i++) {
			if (!v[i].load) continue;
			loaded++;
			line += (line.empty() ? "" : "; ") + packs[i].folder + " [" + v[i].why + "]";
		}
		const std::string lowerPath = Lower(path.generic_string());
		histogram[lowerPath.find("/conquests/") != std::string::npos ? "conquests" : lowerPath.find("/adventures/") != std::string::npos ? "adventures" : "scenarios"][loaded]++;
		// The ground truth: a class that the map names (or builds the start of) by its real id, in a pack that is left out.
		for (size_t i = 0; i < packs.size(); i++) {
			if (v[i].load) continue;
			for (const std::string &id : packs[i].ids) {
				bool named = facts.facts.names.count(id) != 0;
				for (const std::string &prefix : facts.facts.prefixes) named = named || id.compare(0, prefix.size(), prefix) == 0;
				if (named && !gameStems.count(id)) {
					misses++;
					std::printf("MISS %s names \"%s\" of the pack %s, which the plan leaves out\n", path.filename().string().c_str(), id.c_str(), packs[i].folder.c_str());
				}
			}
		}
		std::printf("%-8s %-44s %4.0f ms  %zu pack(s)%s%s\n", owner.substr(0, 8).c_str(), path.filename().string().substr(0, 44).c_str(), ms, loaded, line.empty() ? "" : ": ", line.c_str());
	}
	std::printf("\nmaps read %u, unreadable %u, misses %u\n", scanned, unreadable, misses);
	std::printf("maps by the number of packs with civilizations that they need (of %zu):\n", packs.size());
	for (const auto &[kind, counts] : histogram) {
		std::printf("  %-10s", kind.c_str());
		for (const auto &[n, count] : counts) std::printf("  %zu packs: %u", n, count);
		std::printf("\n");
	}
	std::printf("read time: %.0f ms in all, slowest %.0f ms (%s)\n", total, slowest, slowestName.c_str());
	return misses ? 1 : 0;
}
