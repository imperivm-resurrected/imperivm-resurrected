// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
//
// Offline model of what one open of a game file costs when 1..19 packs have a loose layer (see src/mods/layerindex.h), with and without the index.
// A synthetic tree of N packs x 4000 files is made on disk; each "open" walks the layers newest first as the engine does and asks each one for the name.
// A layer is asked the way Wine asks a case-insensitive name: try the exact spelling, and when that fails scan the folder that should hold it for a
// spelling that differs only in case. The counts (calls to the disk per open) do not depend on the machine; the times are relative.
//
//   g++ -std=c++17 -O2 -Isrc tools/bench-loose-layers.cpp src/mods/layerindex.cpp -o bench && ./bench [directory] [plain]
//   ./bench real <the game's mods folder> [plain]
// With "plain" a layer is asked with the exact spelling only (what a case-sensitive native file system costs); without it, the Wine way above.
// With "real" the packs are the folders of that mods folder (read only, in the order of the maintainer's profile "Themes" when they exist) and the names asked are
// theirs: 30% a file some pack has, 70% a name in the same folders that no pack has (what most opens of the game are for a layer).
#include <dirent.h>
#include <fcntl.h>
#include <strings.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include "mods/layerindex.h"

namespace fs = std::filesystem;

namespace {
struct Counts {
	unsigned long long opens = 0, dirScans = 0, entriesRead = 0;
};
Counts g_counts;
bool g_plain = false;

// The disk's side of one layer: the file in the pack's folder, in the way Wine looks for it. Each part of the name is tried with its exact spelling first (one
// call); if the folder has no such entry, the folder is read for a spelling that differs only in case (an open, and a read per entry until it is found, or all of
// them when there is none).
bool DiskHas(const std::string &root, const std::string &rel)
{
	std::string dir = root;
	size_t at = 0;
	while (at <= rel.size()) {
		size_t end = rel.find('/', at);
		if (end == std::string::npos) end = rel.size();
		const std::string part = rel.substr(at, end - at);
		g_counts.opens++;
		if (access((dir + "/" + part).c_str(), F_OK) == 0) {
			dir += "/" + part;
		}
		else {
			if (g_plain) return false;
			DIR *d = opendir(dir.c_str());
			if (!d) return false;
			g_counts.dirScans++;
			std::string found;
			while (const dirent *e = readdir(d)) {
				g_counts.entriesRead++;
				if (strcasecmp(e->d_name, part.c_str()) == 0) {
					found = e->d_name;
					break;
				}
			}
			closedir(d);
			if (found.empty()) return false;
			dir += "/" + found;
		}
		if (end == rel.size()) return true;
		at = end + 1;
	}
	return true;
}

struct Pack {
	std::string root;
	std::vector<std::string> files; // as on disk (mixed case)
};

std::string Lower(std::string s)
{
	for (char &c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	return s;
}

// 4000 files like the packs of the log: classes, icons, units, scripts, a few languages.
std::vector<std::string> PackFiles(int n, std::mt19937 &rng)
{
	std::vector<std::string> files;
	auto add = [&](const std::string &folder, const char *stem, int count, const char *ext) {
		for (int i = 0; i < count; i++) {
			// a third of the names are shared with the other packs (the same icon or class overridden), the rest are the pack's own
			const bool shared = rng() % 3 == 0;
			files.push_back(folder + "/" + stem + (shared ? std::to_string(rng() % 400) : std::to_string(n * 10000 + i)) + ext);
		}
	};
	add("Data/Classes", "Class", 500, ".sc.xml");
	add("Data/SubAI", "Script", 400, ".vs");
	add("UI/Icons", "Icon", 1500, ".bmp");
	add("Units/Pack" + std::to_string(n), "Walk", 1200, ".rle");
	add("Local/english/Voices", "Voice", 400, ".wav");
	return files;
}
}

int main(int argc, char **argv)
{
	const bool real = argc > 2 && std::string(argv[1]) == "real";
	const fs::path base = fs::path(real ? "/nonexistent" : argc > 1 ? argv[1] : "/tmp") / ("loadperf-bench-" + std::to_string(getpid()));
	g_plain = (argc > 2 && std::string(argv[2]) == "plain") || (argc > 4 && std::string(argv[4]) == "plain");
	std::mt19937 rng(42);
	std::vector<Pack> packs;
	const int kMaxPacks = 19;
	if (real) {
		static const char *const kOrder[] = {"asvrmod-vii-civs", "caesar-mod-civs", "cgwar", "community-mod-civs", "greek-civilization-mod", "greek-mod-1-8", "greek-mod-2-3",
			"greek-mod-2-5-3", "greek-mod-2-6-1", "imperivm-legacy", "mci", "mediterranevm-3-6", "mediterranevm-alpha", "clash-a", "clash-b", "clash-c", "clash-d", "piel de toro"};
		for (const char *name : kOrder) {
			const fs::path root = fs::path(argv[2]) / name;
			if (!fs::is_directory(root)) continue;
			Pack pack;
			pack.root = root.string();
			for (const fs::directory_entry &e : fs::recursive_directory_iterator(root)) {
				if (e.is_regular_file()) pack.files.push_back(fs::relative(e.path(), root).generic_string());
			}
			packs.push_back(std::move(pack));
		}
	}
	for (int n = 0; !real && n < kMaxPacks; n++) {
		Pack pack;
		pack.root = (base / ("pack" + std::to_string(n))).string();
		pack.files = PackFiles(n, rng);
		for (const std::string &f : pack.files) {
			const fs::path p = fs::path(pack.root) / f;
			fs::create_directories(p.parent_path());
			if (FILE *file = std::fopen(p.string().c_str(), "wb")) std::fclose(file);
		}
		packs.push_back(std::move(pack));
	}
	// The names the engine opens: 70% only the game has (no pack does), 30% that some packs have; asked in lowercase.
	std::vector<std::string> asked;
	for (int i = 0; i < 20000; i++) {
		if (rng() % 10 < 7) {
			if (real) {
				// a name next to a real one, so the folder is there and the file is not
				const Pack &pack = packs[rng() % packs.size()];
				std::string name = Lower(pack.files[rng() % pack.files.size()]);
				const size_t dot = name.rfind('.');
				asked.push_back(name.insert(dot == std::string::npos || dot < name.rfind('/') ? name.size() : dot, "_game"));
				continue;
			}
			// in folders the packs have too (so a layer has the folder, and lacks the file)
			static const char *const kFolders[] = {"data/classes/game", "data/subai/game", "ui/icons/game", "local/english/voices/game"};
			asked.push_back(std::string(kFolders[rng() % 4]) + std::to_string(rng() % 5000) + ".dat");
		}
		else {
			const Pack &pack = packs[rng() % packs.size()];
			asked.push_back(Lower(pack.files[rng() % pack.files.size()]));
		}
	}
	size_t total = 0;
	for (const Pack &pack : packs) total += pack.files.size();
	std::printf("%zu packs, %zu files (%zu per pack), %zu opens per row; times are for this machine (native Linux, page cache warm), counts are what matters\n", packs.size(),
		total, total / packs.size(), asked.size());
	std::printf("%6s | %-34s | %-34s | %s\n", "packs", "disk only: calls/open (open+scan+read)  us/open", "with index: calls/open  us/open", "speed-up");
	for (int layers : {1, 5, 13, 19}) {
		if (layers > static_cast<int>(packs.size())) layers = static_cast<int>(packs.size());
		std::vector<LayerFileIndex> indexes;
		for (int i = 0; i < layers; i++) indexes.emplace_back(packs[i].files);
		auto run = [&](bool useIndex, double &us, Counts &c) {
			g_counts = Counts();
			unsigned long long served = 0;
			const auto t0 = std::chrono::steady_clock::now();
			for (const std::string &name : asked) {
				for (int i = layers - 1; i >= 0; i--) {
					if (useIndex && indexes[i].Has(name) == LayerHas::kNo) continue;
					if (DiskHas(packs[i].root, name)) {
						served++;
						break;
					}
				}
			}
			us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / static_cast<double>(asked.size());
			c = g_counts;
			return served;
		};
		double oldUs = 0, newUs = 0;
		Counts oldC, newC;
		const unsigned long long a = run(false, oldUs, oldC), b = run(true, newUs, newC);
		if (a != b) {
			std::printf("MISMATCH: %llu served without the index, %llu with it\n", a, b);
			return 1;
		}
		const double n = static_cast<double>(asked.size());
		std::printf("%6d | %6.1f (%5.1f +%5.1f +%7.1f)     %7.1f | %6.2f                       %7.2f | x%.1f\n", layers, (oldC.opens + oldC.dirScans + oldC.entriesRead) / n,
			oldC.opens / n, oldC.dirScans / n, oldC.entriesRead / n, oldUs, (newC.opens + newC.dirScans + newC.entriesRead) / n, newUs, oldUs / newUs);
	}
	if (!real) fs::remove_all(base);
	return 0;
}
