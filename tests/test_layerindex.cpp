// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <algorithm>
#include <set>

#include "mods/layerindex.h"
#include "mods/vfsstats.h"

// The reference: a folder on disk as Windows reads it. A name is split at "/" and "\", "." and ".." and empty parts are resolved, and every part is compared
// without regard to case, like a case-insensitive file system. Written apart from the index so that the two do not share a mistake.
namespace {
std::string Lower(std::string s)
{
	for (char &c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	return s;
}

std::vector<std::string> Parts(const std::string &path)
{
	std::vector<std::string> out;
	std::string cur;
	for (size_t i = 0; i <= path.size(); i++) {
		if (i == path.size() || path[i] == '/' || path[i] == '\\') {
			if (cur == "..") {
				if (!out.empty()) out.pop_back();
			}
			else if (!cur.empty() && cur != ".") {
				out.push_back(Lower(cur));
			}
			cur.clear();
		}
		else {
			cur += path[i];
		}
	}
	return out;
}

struct Disk {
	std::set<std::vector<std::string>> files, folders;
	explicit Disk(const std::vector<std::string> &list)
	{
		for (const std::string &f : list) {
			std::vector<std::string> p = Parts(f);
			files.insert(p);
			while (p.size() > 1) {
				p.pop_back();
				folders.insert(p);
			}
		}
	}
	bool Opens(const std::string &asked) const { return files.count(Parts(asked)) != 0; }
	bool Exists(const std::string &asked) const { return Opens(asked) || folders.count(Parts(asked)) != 0; }
};

// What a pack of the synthetic tree has: root files, a ruleset folder, language folders, pak files, deep folders.
std::vector<std::string> Pack(int n)
{
	const std::string id = "Pack" + std::to_string(n);
	std::vector<std::string> files = {
		"mod.json", "Packs/" + id + ".pak", "Local/english/tips.xml", "Local/Spanish/Voices/hello.wav", "Patches/Data/Items.xml",
		"Data/Classes/Hero" + std::to_string(n) + ".sc.xml", "Data/Classes/Shared.sc.xml", "UI/Icons/Shared.bmp", "ui/menu/Button.bmp",
		"Units/" + id + "/Walk.rle", "rulesets/blue/Data/Classes/Shared.sc.xml", "Rulesets/Blue/Local/english/help.xml"};
	for (int i = 0; i < 40; i++) files.push_back("Gameres/Icons/Icon" + std::to_string(n * 100 + i) + ".bmp");
	return files;
}

const char *const kAsked[] = {
	"Data/Classes/Shared.sc.xml", "data\\classes\\shared.sc.xml", "DATA/CLASSES/SHARED.SC.XML", "/data/classes/shared.sc.xml", "ui/icons/shared.bmp",
	"gameres/icons/shared.bmp", "UI/Icons/Shared.bmp", "Units/Pack1/Walk.rle", "units\\pack2\\walk.rle", "units/pack9/walk.rle", "local/spanish/voices/hello.wav",
	"Local\\ENGLISH\\tips.xml", "currentlang/tips.xml", "rulesets/blue/data/classes/shared.sc.xml", "data/classes/missing.sc.xml", "data/classes", "Data\\Classes\\",
	"data", "", "/", "data//classes/shared.sc.xml", "data/./classes/shared.sc.xml", "data/classes/../classes/shared.sc.xml", "data/other/../classes/shared.sc.xml",
	"data/classes/shared.sc.xml.", "data/classes/shared.sc.xml ", "data/classes /shared.sc.xml", "data/classes/shared.sc.xm~1", "DATA~1/classes/shared.sc.xml",
	"data/classes/shared.sc.xml:stream", "nul", "con", "data/cl*/shared.sc.xml", "data/classes/sh?red.sc.xml", "packs/pack1.pak", "mods/pack1/data/classes/shared.sc.xml",
	"mod.json", "MOD.JSON", "Patches/data/items.xml", "gameres/icons/icon104.bmp", "ui/icons/icon104.bmp", "Gameres/Icons/Icon9999.bmp", "na\xc3\xafve/x.bmp"};

static void WhenTheIndexSaysNoTheDiskHasNothingAndWhenYesItHasIt()
{
	std::vector<std::string> files;
	for (int n = 1; n <= 3; n++) {
		for (const std::string &f : Pack(n)) files.push_back(f);
	}
	const Disk disk(files);
	const LayerFileIndex index(files);
	int no = 0, yes = 0, unknown = 0;
	for (const char *asked : kAsked) {
		const LayerHas has = index.Has(asked);
		if (has == LayerHas::kNo) {
			no++;
			// the one thing the index must never do: say a name is not there when the disk opens it
			Check(!disk.Opens(asked), std::string("index says no but the disk opens ") + test::Show(asked));
			Check(!disk.Exists(asked), std::string("index says no but the disk has ") + test::Show(asked));
		}
		else if (has == LayerHas::kYes) {
			yes++;
			Check(disk.Exists(asked), std::string("index says yes but the disk has no ") + test::Show(asked));
		}
		else {
			unknown++;
		}
	}
	// the names that are plainly there or plainly not are decided: the index is not answering "unknown" to everything
	CHECK(yes >= 10);
	CHECK(no >= 4);
	CHECK(unknown >= 10);
}

static void EveryFileOfTheTreeIsFoundUnderAnyCaseAndSeparator()
{
	std::vector<std::string> files;
	for (int n = 1; n <= 19; n++) {
		for (const std::string &f : Pack(n)) files.push_back(f);
	}
	const LayerFileIndex index(files);
	for (const std::string &f : files) {
		std::string back = f, upper = f;
		std::replace(back.begin(), back.end(), '/', '\\');
		for (char &c : upper) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
		CHECK(index.Has(f) == LayerHas::kYes);
		CHECK(index.Has(back) == LayerHas::kYes);
		CHECK(index.Has(upper) == LayerHas::kYes);
		CHECK(index.Has("/" + f) == LayerHas::kYes);
	}
	CHECK(index.Has("data/classes/hero20.sc.xml") == LayerHas::kNo);
	CHECK(index.Has("data/classes/hero1.sc.xml") == LayerHas::kYes);
}

static void ANameThatIsAFolderIsNotRefused()
{
	const LayerFileIndex index({"Data/Classes/A.sc.xml"});
	CHECK(index.Has("data") == LayerHas::kYes);
	CHECK(index.Has("DATA\\classes") == LayerHas::kYes);
	CHECK(index.Has("data/classes/a.sc.xml") == LayerHas::kYes);
	CHECK(index.Has("data/classes/a.sc") == LayerHas::kNo);
}

static void NamesWindowsCouldResolveAnotherWayGoToTheDisk()
{
	const LayerFileIndex index({"data/a.bmp", "data/b~1.bmp"});
	for (const char *odd : {"data/../data/a.bmp", "data//a.bmp", "data/./a.bmp", "data/a.bmp.", "data/a.bmp ", "data/a~1.bmp", "data/b~1.bmp", "data/a.bmp::$DATA",
			 "nul", "NUL.txt", "data/con", "data/com1.bmp", "data/lpt9", "data/a*.bmp", "data/a.bm?", "data/\xc3\xa9.bmp", "", "///"}) {
		Check(index.Has(odd) == LayerHas::kUnknown, std::string("not unknown: ") + test::Show(odd));
	}
	// names that only look like devices
	CHECK(index.Has("data/console.bmp") == LayerHas::kNo);
	CHECK(index.Has("data/com10") == LayerHas::kNo);
}

static void AnEmptyLayerRefusesEverythingPlain()
{
	const LayerFileIndex index({});
	CHECK(index.Has("data/a.bmp") == LayerHas::kNo);
	CHECK_EQ(index.Size(), size_t(0));
}

static void TheGrowthOfAsksWithPacksStopsAtTheIndex()
{
	// 1, 5, 13 and 19 packs: the disk is asked once per pack per open without the index, and only by the pack that has the file with it
	const char *const opened[] = {"data/classes/shared.sc.xml", "ui/icons/shared.bmp", "data/classes/not-in-any-pack.sc.xml", "sound/fx/horse1.wav", "units/pack1/walk.rle"};
	for (int packs : {1, 5, 13, 19}) {
		std::vector<LayerFileIndex> layers;
		for (int n = 1; n <= packs; n++) layers.emplace_back(Pack(n));
		int disk = 0, indexed = 0;
		for (const char *name : opened) {
			for (const LayerFileIndex &layer : layers) (layer.Has(name) == LayerHas::kNo ? indexed : disk)++;
		}
		CHECK_EQ(disk + indexed, packs * 5);
		// the asks that still go to the disk are the layers that have the file (the shared ones, pack1's unit): at most one per pack per shared name
		CHECK(disk <= packs * 2 + 1);
		CHECK(indexed >= packs * 5 - (packs * 2 + 1));
	}
}

// The engine's walk: the layers newest first (a ruleset right above its package), the first that has the name serves it. Old: every layer asks the disk.
// New: a layer the index says lacks the name is not asked; kUnknown and kYes ask the disk, so the answer is the disk's whatever the index says.
struct Walk {
	std::vector<std::vector<std::string>> trees;
	std::vector<Disk> disks;
	std::vector<LayerFileIndex> indexes;
	mutable int diskAsks = 0;

	explicit Walk(const std::vector<std::vector<std::string>> &t) : trees(t)
	{
		for (const std::vector<std::string> &tree : trees) {
			disks.emplace_back(tree);
			indexes.emplace_back(tree);
		}
	}
	int Old(const std::string &name) const
	{
		for (size_t i = 0; i < disks.size(); i++) {
			if (disks[i].Opens(name)) return static_cast<int>(i);
		}
		return -1;
	}
	int Indexed(const std::string &name) const
	{
		for (size_t i = 0; i < disks.size(); i++) {
			if (indexes[i].Has(name) == LayerHas::kNo) continue;
			diskAsks++;
			if (disks[i].Opens(name)) return static_cast<int>(i);
		}
		return -1;
	}
};

static void TheLayerThatServesAFileIsTheSameWithTheIndexOrWithout()
{
	std::vector<std::vector<std::string>> trees;
	for (int n = 1; n <= 13; n++) trees.push_back(Pack(n));
	// a ruleset layer right above its package: its files are relative to its folder
	trees.insert(trees.begin() + 3, std::vector<std::string>{"Data/Classes/Shared.sc.xml", "Data/Classes/OnlyRuleset.sc.xml", "Local/english/help.xml"});
	const Walk walk(trees);
	int served = 0;
	for (const char *asked : kAsked) {
		CHECK_EQ(walk.Indexed(asked), walk.Old(asked));
		if (walk.Old(asked) >= 0) served++;
	}
	for (const char *asked : {"data/classes/onlyruleset.sc.xml", "DATA\\CLASSES\\ONLYRULESET.SC.XML", "local/english/help.xml", "data/classes/hero13.sc.xml", "data/classes/hero14.sc.xml"}) {
		CHECK_EQ(walk.Indexed(asked), walk.Old(asked));
	}
	CHECK(served > 8);
	CHECK_EQ(walk.Old("data/classes/shared.sc.xml"), 0);
	CHECK_EQ(walk.Old("data/classes/onlyruleset.sc.xml"), 3);
	// the whole point: a name no pack has asks no layer (the disk is asked 14 times without the index)
	walk.diskAsks = 0;
	CHECK_EQ(walk.Indexed("sound/fx/horse1.wav"), -1);
	CHECK_EQ(walk.diskAsks, 0);
	walk.diskAsks = 0;
	CHECK_EQ(walk.Indexed("units/pack13/walk.rle"), static_cast<int>(trees.size()) - 1);
	CHECK_EQ(walk.diskAsks, 1);
}

static void APackAddedOrRemovedBetweenLoadsIsAnotherIndex()
{
	std::vector<std::vector<std::string>> trees = {Pack(1), Pack(2), Pack(3)};
	Walk before(trees);
	CHECK_EQ(before.Indexed("units/pack4/walk.rle"), -1);
	// pack 4 is mounted in front (a hot switch adds it): its layer is indexed when it is mounted, the others keep theirs
	trees.insert(trees.begin(), Pack(4));
	const Walk after(trees);
	CHECK_EQ(after.Indexed("units/pack4/walk.rle"), 0);
	CHECK_EQ(after.Old("units/pack4/walk.rle"), 0);
	CHECK_EQ(after.Indexed("data/classes/hero4.sc.xml"), 0);
	CHECK_EQ(after.Indexed("data/classes/shared.sc.xml"), 0);
	// pack 1 is taken out: its own files are not served from anywhere
	trees.erase(trees.begin() + 1);
	const Walk removed(trees);
	CHECK_EQ(removed.Indexed("data/classes/hero1.sc.xml"), -1);
	CHECK_EQ(removed.Old("data/classes/hero1.sc.xml"), -1);
	// the known limit: a file added to a folder after its index was made is not seen until the layer is indexed again
	std::vector<std::string> grown = Pack(1);
	const LayerFileIndex stale(grown);
	grown.push_back("Data/Classes/Late.sc.xml");
	CHECK(stale.Has("data/classes/late.sc.xml") == LayerHas::kNo);
	CHECK(LayerFileIndex(grown).Has("data/classes/late.sc.xml") == LayerHas::kYes);
}

static void ThePhaseLineSaysWhereTheTimeWent()
{
	vfsstats::Take();
	vfsstats::Open(1500);
	vfsstats::Open(500);
	vfsstats::LayerIndexed();
	vfsstats::LayerIndexed();
	vfsstats::LayerIndexed();
	vfsstats::LayerDisk(true, 4000);
	vfsstats::LayerDisk(false, 6000);
	vfsstats::OverrideCheck(2000);
	vfsstats::Patch(8000);
	const vfsstats::Phase p = vfsstats::Take();
	CHECK_EQ(p.opens, 2ULL);
	CHECK_EQ(p.layerIndexed, 3ULL);
	CHECK_EQ(p.layerDisk, 2ULL);
	CHECK_EQ(p.layerHits, 1ULL);
	CHECK_EQ(vfsstats::Line("match load", p, 39000),
		"match load took 39000 ms: 2 opens in 2 ms; loose layers of the packs: 5 asked, 3 answered by the index, 2 went to the disk in 10 ms (1 had the file); "
		"check for replaced files: 1 in 2 ms; patches: 1 files in 8 ms");
	// Take starts again from zero
	CHECK_EQ(vfsstats::Take().opens, 0ULL);
	CHECK(vfsstats::IdleMs() < 5000);
}
}

int main()
{
	WhenTheIndexSaysNoTheDiskHasNothingAndWhenYesItHasIt();
	EveryFileOfTheTreeIsFoundUnderAnyCaseAndSeparator();
	ANameThatIsAFolderIsNotRefused();
	NamesWindowsCouldResolveAnotherWayGoToTheDisk();
	AnEmptyLayerRefusesEverythingPlain();
	TheGrowthOfAsksWithPacksStopsAtTheIndex();
	TheLayerThatServesAFileIsTheSameWithTheIndexOrWithout();
	APackAddedOrRemovedBetweenLoadsIsAnotherIndex();
	ThePhaseLineSaysWhereTheTimeWent();
	return test::Summary("layerindex");
}
