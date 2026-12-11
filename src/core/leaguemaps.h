// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// The maps of the league (imperivm-league, src/maps.ts) by the ids the game itself goes by. A random map type is its template file,
// data/RandomMap/<id>.rm.xml (lower case, spaces as underscores: "mountain_passes"), and a size is the map-size of the template's
// limits, the order of the room's size list: "small", "medium", "large". The room's lists show the game's translated names; the
// ids behind their items are read from the game (game/gameroom.cpp), and their text only serves when those can't be read.

// The id of a template file: "data/RandomMap/MOUNTAIN PASSES.RM.XML" -> "mountain_passes". Empty when it is not a template file.
std::string LeagueMapIdOfTemplate(const std::string &path);
// The id of the item at `index` of the room's size list (0 small, 1 medium, 2 large); empty past them.
std::string LeagueMapSizeIdAt(int index);
// Whether the text of an item of the room's map type or size list ("Mapa aleatorio: Montañoso", "Pequeño") names the id, in the
// game's English, Spanish or Italian. Accents and case are ignored; an id it does not know matches by its words.
bool LeagueMapTextMatches(const std::string &item, const std::string &id);
// The random map type a room's text names ("Random map: Continente Torneo"): a content's type by its name first, then the game's; empty
// when none.
std::string LeagueMapTypeOfText(const std::string &text);
// The item of a room list that is `id`: the one whose id behind it (`keys`, one per item, empty where unknown) is `id`, else the
// one whose text names it; items marked in `disabled` are never chosen. -1 when neither finds it; `byText` says the text was used.
int LeagueMapItemFor(const std::vector<std::string> &keys, const std::vector<std::string> &items, const std::vector<char> &disabled,
	const std::string &id, bool &byText);
// The English name of a map type or size ("Mountainous", "Normal"), the key of its translation; null for an id it doesn't know.
const char *LeagueMapName(const std::string &id);
// The random map types in the order of the room's list, and the sizes each lets two players in on, as the server's list
// (src/maps.ts): small only on "continent", "island" and "randommap".
// The active content's own types come after the game's (LeagueMapSetContentSource), each with the sizes its template opens.
std::vector<std::string> LeagueMapTypes();
std::vector<std::string> LeagueMapSizesOf(const std::string &type);

// A random map type the active content adds to the game's: a mod's data/RandomMap template, by its id, with the sizes its limits
// let two players and four players in on.
struct LeagueContentMapType {
	std::string id;
	std::vector<std::string> sizes, sizes4;
	// The mod it comes with: its GameBanana id and the file installed (0 when not from GameBanana).
	uint64_t gbId = 0, gbFile = 0;
	// Its name as its template gives it, and the mod's Spanish and Italian for it (empty without).
	std::string nameEn, nameEs, nameIt;
	// The folder of its shape's bitmap, and what each of its colours (0xRRGGBB) means ("sea", "land", "mountain"...).
	std::string bitmapDir;
	std::vector<std::pair<uint32_t, std::string>> codes;
};
// Who reads them (game/randommaps.cpp), asked once: the content changes only with a restart.
void LeagueMapSetContentSource(std::vector<LeagueContentMapType> (*source)());
// The sizes a type of the content lets four players in on; false for a type it does not add.
bool LeagueMapContentSizes4(const std::string &type, std::vector<std::string> &out);
// Every type the content adds, and one of them by its id (false for one it does not add).
std::vector<LeagueContentMapType> LeagueMapContentTypes();
bool LeagueMapContentType(const std::string &type, LeagueContentMapType &out);
// A type and a size the league accepts for a tournament round.
bool LeagueMapValid(const std::string &type, const std::string &size);
