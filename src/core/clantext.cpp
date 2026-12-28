// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/clantext.h"

#include <algorithm>
#include <cstring>

namespace {

const char *const kClanPictures[kClanPictureCount] = {"standard", "claim", "medal", "cup", "scroll", "skull", "battle", "assault", "defence", "victory", "campaign", "together",
	"wolf", "eagle", "lion", "caesar", "augustus", "legionary", "praetorian", "gladiator", "scout", "hannibal", "noble", "numidian", "gaul", "axeman", "valkyrie", "anubis", "horus",
	"iberian", "viriathus", "briton", "highlander", "viking", "german", "arminius", "townhall", "arena", "temple", "gates"};

const char *const kHueNames[kClanHues] = {"", "gold", "red", "orange", "green", "blue", "purple", "clan"};

const char kHttps[] = "https://";
const size_t kHttpsSize = 8;

char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool HttpsAt(const std::string &s, size_t at)
{
	if (at + kHttpsSize > s.size()) return false;
	for (size_t i = 0; i < kHttpsSize; i++) {
		if (Lower(s[at + i]) != kHttps[i]) return false;
	}
	return true;
}

bool Blank(char c) { return c == ' ' || c == '\n'; }

// Where a link as it is ends: at the first blank, without what closes the sentence it is in.
size_t LinkEnd(const std::string &s, size_t from, size_t to)
{
	size_t end = from;
	while (end < to && !Blank(s[end]) && !std::strchr("<>\"*", s[end])) end++;
	int open = 0;
	for (size_t i = from; i < end; i++) open += s[i] == '(' ? 1 : s[i] == ')' ? -1 : 0;
	for (; end > from + kHttpsSize; end--) {
		// The marks of a look around it are not of the link either.
		if (end > from + kHttpsSize + 2 && (!s.compare(end - 2, 2, "__") || !s.compare(end - 2, 2, "~~"))) end--;
		else if (s[end - 1] == ')' && open < 0) open++;
		else if (!std::strchr(".,;:!?'", s[end - 1])) break;
	}
	return end;
}

// The marks of a look open only before a letter and close only after one, and only when their pair is on the line.
size_t PairOf(const std::string &s, size_t at, size_t to, const char *mark)
{
	const size_t n = std::strlen(mark);
	if (at + n >= to || Blank(s[at + n]) || s[at + n] == *mark) return std::string::npos;
	for (size_t i = at + n; i + n <= to; i++) {
		// What an address has in it closes nothing.
		if (*mark != '*' && HttpsAt(s, i)) i = std::max(i + 1, LinkEnd(s, i, to));
		if (i == at + n) continue;
		if (i + n > to) break;
		if (s.compare(i, n, mark) || Blank(s[i - 1])) continue;
		// "*a **b** c*": two together are the other mark.
		if (n == 1 && ((i + 1 < to && s[i + 1] == '*') || s[i - 1] == '*')) {
			while (i + 1 < to && s[i + 1] == '*') i++;
			continue;
		}
		return i;
	}
	return std::string::npos;
}

struct Look {
	bool bold = false, italic = false, under = false, struck = false;
	ClanHue hue = ClanHue::None;
};

// "{gold:" at a place: its colour and how long it is.
ClanHue HueAt(const std::string &s, size_t at, size_t &size)
{
	if (at >= s.size() || s[at] != '{') return ClanHue::None;
	for (int i = 1; i < kClanHues; i++) {
		const size_t n = std::strlen(kHueNames[i]);
		if (s.compare(at + 1, n, kHueNames[i]) || at + 1 + n >= s.size() || s[at + 1 + n] != ':') continue;
		size = n + 2;
		return static_cast<ClanHue>(i);
	}
	return ClanHue::None;
}

// Where what a colour opened before `from` is closed, those inside it aside.
size_t HueEnd(const std::string &s, size_t from, size_t to)
{
	int open = 1;
	for (size_t i = from; i < to; i++) {
		size_t size = 0;
		if (HueAt(s, i, size) != ClanHue::None) {
			open++;
			i += size - 1;
		}
		else if (s[i] == '}' && !--open) return i;
	}
	return std::string::npos;
}

void Put(const std::string &s, ClanTextLine &line, size_t from, size_t to, const Look &look, bool mark, const std::string &link)
{
	if (from >= to) return;
	ClanTextRun r;
	r.from = from;
	r.size = to - from;
	r.bold = look.bold;
	r.italic = look.italic;
	r.under = look.under;
	r.struck = look.struck;
	r.mark = mark;
	r.hue = look.hue;
	r.link = link;
	// The pictures each on their own.
	for (size_t i = from; i < to; i++) {
		const int picture = mark ? -1 : ClanPictureAt(s, i);
		if (picture < 0) continue;
		if (i > r.from) {
			r.size = i - r.from;
			line.runs.push_back(r);
		}
		ClanTextRun one = r;
		one.from = i;
		one.size = 3;
		one.picture = picture;
		line.runs.push_back(one);
		i += 2;
		r.from = i + 1;
		r.size = to - r.from;
	}
	if (r.size) line.runs.push_back(r);
}

void Inline(const std::string &s, size_t from, size_t to, ClanTextLine &line, Look look)
{
	size_t plain = from;
	const auto flush = [&](size_t at) {
		Put(s, line, plain, at, look, false, std::string());
	};
	for (size_t i = from; i < to;) {
		if (s[i] == '*') {
			const bool strong = i + 1 < to && s[i + 1] == '*' && !look.bold;
			const size_t n = strong ? 2 : 1;
			const size_t end = strong ? PairOf(s, i, to, "**") : look.italic ? std::string::npos : PairOf(s, i, to, "*");
			if (end != std::string::npos) {
				flush(i);
				Look in = look;
				(strong ? in.bold : in.italic) = true;
				Put(s, line, i, i + n, in, true, std::string());
				Inline(s, i + n, end, line, in);
				Put(s, line, end, end + n, in, true, std::string());
				i = plain = end + n;
				continue;
			}
			while (i < to && s[i] == '*') i++;
			continue;
		}
		if (i + 1 < to && s[i] == s[i + 1] && ((s[i] == '_' && !look.under) || (s[i] == '~' && !look.struck))) {
			const bool under = s[i] == '_';
			const size_t end = PairOf(s, i, to, under ? "__" : "~~");
			if (end != std::string::npos) {
				flush(i);
				Look in = look;
				(under ? in.under : in.struck) = true;
				Put(s, line, i, i + 2, in, true, std::string());
				Inline(s, i + 2, end, line, in);
				Put(s, line, end, end + 2, in, true, std::string());
				i = plain = end + 2;
				continue;
			}
		}
		size_t opened = 0;
		const ClanHue hue = HueAt(s, i, opened);
		if (hue != ClanHue::None) {
			const size_t end = HueEnd(s, i + opened, to);
			if (end != std::string::npos && end > i + opened) {
				flush(i);
				Look in = look;
				in.hue = hue;
				Put(s, line, i, i + opened, in, true, std::string());
				Inline(s, i + opened, end, line, in);
				Put(s, line, end, end + 1, in, true, std::string());
				i = plain = end + 1;
				continue;
			}
		}
		if (s[i] == '[') {
			const size_t close = s.find(']', i);
			if (close != std::string::npos && close > i + 1 && close + 1 < to && s[close + 1] == '(' && HttpsAt(s, close + 2)) {
				size_t end = close + 2;
				int open = 1;
				for (; end < to && !Blank(s[end]); end++) {
					open += s[end] == '(' ? 1 : s[end] == ')' ? -1 : 0;
					if (!open) break;
				}
				if (end < to && s[end] == ')' && end > close + 2 + kHttpsSize) {
					const std::string link = s.substr(close + 2, end - close - 2);
					flush(i);
					Put(s, line, i, i + 1, look, true, std::string());
					Put(s, line, i + 1, close, look, false, link);
					Put(s, line, close, end + 1, look, true, std::string());
					i = plain = end + 1;
					continue;
				}
			}
		}
		if (HttpsAt(s, i)) {
			const size_t end = LinkEnd(s, i, to);
			if (end > i + kHttpsSize) {
				const std::string link = s.substr(i, end - i);
				flush(i);
				Put(s, line, i, i + kHttpsSize, look, true, link);
				Put(s, line, i + kHttpsSize, end, look, false, link);
				i = plain = end;
				continue;
			}
		}
		i++;
	}
	flush(to);
}

size_t LineStart(const std::string &t, size_t at)
{
	const size_t nl = at ? t.rfind('\n', at - 1) : std::string::npos;
	return nl == std::string::npos ? 0 : nl + 1;
}

size_t MarkSize(const std::string &t, size_t line)
{
	if (!t.compare(line, 3, "## ")) return 3;
	if (const size_t n = ClanNumberSize(t, line)) return n;
	return line + 1 < t.size() && t[line + 1] == ' ' && (t[line] == '#' || t[line] == '-' || t[line] == '>') ? 2 : 0;
}

bool TitleAt(const std::string &t, size_t at) { return !t.compare(at, 2, "# ") || !t.compare(at, 3, "## "); }
bool CentredAt(const std::string &t, size_t line) { return !t.compare(line, 2, "= "); }

// Each line of what is chosen, from its start: `change` puts its text right and tells how much longer it is, and the choice stays on its letters.
template <class Change> void EachLine(std::string &text, int &from, int &to, Change change)
{
	size_t line = LineStart(text, static_cast<size_t>(from));
	int end = to;
	for (bool first = true;; first = false) {
		const int by = change(line);
		if (first) from = std::max(static_cast<int>(line), from + by);
		end = std::max(from, end + by);
		const size_t nl = text.find('\n', line);
		if (nl == std::string::npos || static_cast<int>(nl) >= end) break;
		line = nl + 1;
	}
	to = std::min(end, static_cast<int>(text.size()));
}

}

const char *ClanHueName(ClanHue hue) { return kHueNames[static_cast<int>(hue)]; }

const char *ClanPictureName(int picture) { return kClanPictures[picture]; }

std::string ClanPictureText(int picture) { return std::string("\xEF\x80") + static_cast<char>(0x80 + picture); }

int ClanPictureAt(const std::string &text, size_t at)
{
	if (at + 2 >= text.size() || text[at] != '\xEF' || text[at + 1] != '\x80') return -1;
	const int i = static_cast<unsigned char>(text[at + 2]) - 0x80;
	return i >= 0 && i < kClanPictureCount ? i : -1;
}

size_t ClanNumberSize(const std::string &text, size_t line)
{
	size_t at = line;
	while (at < text.size() && at < line + 2 && text[at] >= '0' && text[at] <= '9') at++;
	return at > line && !text.compare(at, 2, ". ") ? at + 2 - line : 0;
}

std::vector<ClanTextLine> ParseClanText(const std::string &text)
{
	std::vector<ClanTextLine> out;
	for (size_t from = 0; from <= text.size();) {
		size_t to = text.find('\n', from);
		if (to == std::string::npos) to = text.size();
		ClanTextLine line;
		line.from = from;
		line.to = to;
		size_t at = from;
		if (to - from >= 3 && text.find_first_not_of('-', from) >= to) {
			line.kind = ClanLine::Rule;
			Put(text, line, from, to, Look(), true, std::string());
			out.push_back(line);
			from = to + 1;
			continue;
		}
		if (to - from >= 2 && CentredAt(text, from)) {
			line.centred = true;
			at = from + 2;
		}
		if (to - at >= 2 && (line.centred ? TitleAt(text, at) : MarkSize(text, at) != 0)) {
			const size_t n = MarkSize(text, at);
			line.kind = ClanNumberSize(text, at) ? ClanLine::Number : n == 3 ? ClanLine::Subtitle : text[at] == '#' ? ClanLine::Title : text[at] == '-' ? ClanLine::Item : ClanLine::Quote;
			at += n;
		}
		if (at > from) Put(text, line, from, at, Look(), true, std::string());
		Inline(text, at, to, line, Look());
		bool some = false, only = line.kind == ClanLine::Text;
		for (const ClanTextRun &r : line.runs) {
			some = some || r.picture >= 0;
			only = only && (r.picture >= 0 || r.mark || text.find_first_not_of(' ', r.from) >= r.from + r.size);
		}
		line.pictures = some && only;
		out.push_back(line);
		from = to + 1;
	}
	return out;
}

std::string ClanTextCopied(const std::string &text, size_t from, size_t to)
{
	std::string out;
	bool first = true;
	for (const ClanTextLine &line : ParseClanText(text)) {
		if (line.to < from || line.from > to) continue;
		if (!first) out += "\r\n";
		first = false;
		if (line.kind == ClanLine::Item && line.from >= from) out += "\xE2\x80\xA2 ";
		if (line.kind == ClanLine::Number && line.from >= from) out += text.substr(line.from, ClanNumberSize(text, line.from));
		for (const ClanTextRun &r : line.runs) {
			// A link as it is goes whole: what is copied has to work somewhere else.
			const bool bare = r.mark && !r.link.empty();
			if ((r.mark && !bare) || r.picture >= 0) continue;
			const size_t a = std::max(from, r.from), b = std::min(to, r.from + r.size);
			if (bare ? from <= r.from + r.size && to > r.from + r.size : a < b) out += bare ? text.substr(r.from, r.size) : text.substr(a, b - a);
		}
	}
	return out;
}

ClanTextFault ClanTextCheck(const std::string &text)
{
	const size_t end = text.find_last_not_of(" \n");
	const std::string t = end == std::string::npos ? std::string() : text.substr(0, end + 1);
	if (t.size() > kClanTextBytes) return ClanTextFault::Long;
	if (!t.empty() && std::count(t.begin(), t.end(), '\n') + 1 > kClanTextLines) return ClanTextFault::Lines;
	int links = 0;
	for (size_t i = 0; i < t.size(); i++) {
		if (HttpsAt(t, i)) links++;
		if (t[i] == ']' && i + 1 < t.size() && t[i + 1] == '(' && !HttpsAt(t, i + 2)) return ClanTextFault::NotHttps;
	}
	return links > kClanTextLinks ? ClanTextFault::Links : ClanTextFault::None;
}

std::string ClanTextTyped(const std::string &typed)
{
	std::string out;
	out.reserve(typed.size());
	for (size_t i = 0; i < typed.size();) {
		const unsigned char c = static_cast<unsigned char>(typed[i]);
		if (c == '\t') out += ' ';
		if (c == '\n' || (c >= 0x20 && c < 0x7f)) out += typed[i];
		if (c < 0x80) {
			i++;
			continue;
		}
		const size_t n = (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
		bool whole = n && i + n <= typed.size();
		for (size_t k = 1; whole && k < n; k++) whole = (static_cast<unsigned char>(typed[i + k]) & 0xc0) == 0x80;
		if (!whole) {
			i++;
			continue;
		}
		unsigned cp = c & (0xff >> (n + 1));
		for (size_t k = 1; k < n; k++) cp = cp << 6 | (static_cast<unsigned char>(typed[i + k]) & 0x3f);
		// The private ones are the gestures of the game's chat.
		const bool picture = cp >= 0xf000 && cp < 0xf000 + kClanPictureCount;
		const bool hidden = !picture && ((cp >= 0x80 && cp < 0xa0) || cp == 0x200b || cp == 0x200e || cp == 0x200f || (cp >= 0x2028 && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069) ||
			cp == 0xfeff || (cp >= 0xe000 && cp <= 0xf8ff));
		if (!hidden) out.append(typed, i, n);
		i += n;
	}
	return out;
}

std::string ClanLinkHost(const std::string &link)
{
	if (!HttpsAt(link, 0)) return std::string();
	const size_t end = link.find_first_of("/?#", kHttpsSize);
	std::string host = link.substr(kHttpsSize, end == std::string::npos ? std::string::npos : end - kHttpsSize);
	// "https://discord.gg@other.example": what counts is after the sign.
	const size_t user = host.rfind('@');
	if (user != std::string::npos) host = host.substr(user + 1);
	for (char &c : host) c = Lower(c);
	return host.compare(0, 4, "www.") ? host : host.substr(4);
}

std::string ClanTextDiscord(const std::string &text)
{
	for (const ClanTextLine &line : ParseClanText(text)) {
		for (const ClanTextRun &r : line.runs) {
			const std::string host = ClanLinkHost(r.link);
			if (host == "discord.gg" || (host == "discord.com" && r.link.find("/invite/") != std::string::npos)) return r.link;
		}
	}
	return std::string();
}

void ClanTextMark(std::string &text, int &from, int &to, const std::string &mark)
{
	const int n = static_cast<int>(mark.size());
	// Blanks at the ends stay out: a mark beside one does nothing.
	while (from < to && Blank(text[static_cast<size_t>(from)])) from++;
	while (to > from && Blank(text[static_cast<size_t>(to) - 1])) to--;
	const auto has = [&](int at, const char *what) { return at >= 0 && at + 2 <= static_cast<int>(text.size()) && !text.compare(static_cast<size_t>(at), 2, what); };
	const auto stars = [&](int at, int step) {
		int count = 0;
		for (; at >= 0 && at < static_cast<int>(text.size()) && text[static_cast<size_t>(at)] == '*'; at += step) count++;
		return count;
	};
	// Around what is chosen, past the marks of the other looks.
	for (int left = from, right = to;;) {
		const int outside = std::min(stars(left - 1, -1), stars(right, 1));
		const char *pair = has(left - 2, "__") && has(right, "__") ? "__" : has(left - 2, "~~") && has(right, "~~") ? "~~" : "";
		if (mark[0] == '*' ? (n == 2 ? outside >= 2 : outside == 1 || outside == 3) : mark == pair) {
			text.erase(static_cast<size_t>(right), mark.size());
			text.erase(static_cast<size_t>(left - n), mark.size());
			from -= n;
			to -= n;
			return;
		}
		const int by = outside ? outside : *pair ? 2 : 0;
		if (!by) break;
		left -= by;
		right += by;
	}
	// Line by line: a look does not go past the end of one.
	size_t at = static_cast<size_t>(from), end = static_cast<size_t>(to);
	from += n;
	for (;;) {
		size_t stop = std::min(end, text.find('\n', at));
		if (stop > at || from - n == to) {
			text.insert(stop, mark);
			text.insert(at, mark);
			stop += 2 * mark.size();
			end += 2 * mark.size();
		}
		if (stop >= end) break;
		at = stop + 1;
	}
	to = static_cast<int>(end) - n;
	if (to < from) to = from;
}

void ClanTextStart(std::string &text, int &from, int &to, const std::string &mark)
{
	const bool title = mark[0] == '#';
	const auto body = [&](size_t line) { return CentredAt(text, line) ? line + 2 : line; };
	const size_t start = body(LineStart(text, static_cast<size_t>(from)));
	const bool numbers = ClanNumberSize(mark, 0) != 0, had = numbers ? ClanNumberSize(text, start) != 0 : !text.compare(start, mark.size(), mark);
	int number = 0;
	EachLine(text, from, to, [&](size_t line) {
		const size_t before = text.size();
		// Only a title can be in the middle.
		size_t at = body(line);
		if (!title && at > line) text.erase(line, 2), at = line;
		text.erase(at, MarkSize(text, at));
		if (!had) text.insert(at, numbers ? std::to_string(std::min(++number, 99)) + ". " : mark);
		return static_cast<int>(text.size()) - static_cast<int>(before);
	});
}

void ClanTextCentre(std::string &text, int &from, int &to)
{
	const bool had = CentredAt(text, LineStart(text, static_cast<size_t>(from)));
	EachLine(text, from, to, [&](size_t line) {
		const size_t before = text.size();
		if (CentredAt(text, line)) text.erase(line, 2);
		if (!had) {
			if (!TitleAt(text, line)) text.erase(line, MarkSize(text, line));
			text.insert(line, "= ");
		}
		return static_cast<int>(text.size()) - static_cast<int>(before);
	});
}

void ClanTextRule(std::string &text, int &from, int &to)
{
	const size_t line = LineStart(text, static_cast<size_t>(to));
	size_t end = text.find('\n', line);
	if (end == std::string::npos) end = text.size();
	const std::string made = (end > line ? "\n---" : "---") + std::string("\n");
	const bool below = end < text.size();
	text.insert(end, below ? made.substr(0, made.size() - 1) : made);
	from = to = static_cast<int>(end + made.size());
}

void ClanTextColour(std::string &text, int &from, int &to, ClanHue hue)
{
	const std::string open = "{" + std::string(ClanHueName(hue)) + ":";
	size_t size = 0;
	// Exactly what a colour holds: that one goes.
	for (int i = 1; i < kClanHues; i++) {
		const int n = static_cast<int>(std::strlen(kHueNames[i])) + 2;
		if (from < n || HueAt(text, static_cast<size_t>(from - n), size) != static_cast<ClanHue>(i) || to >= static_cast<int>(text.size()) || text[static_cast<size_t>(to)] != '}') continue;
		text.erase(static_cast<size_t>(to), 1);
		text.erase(static_cast<size_t>(from - n), static_cast<size_t>(n));
		from -= n;
		to -= n;
		if (static_cast<ClanHue>(i) == hue) return;
		break;
	}
	while (from < to && Blank(text[static_cast<size_t>(from)])) from++;
	while (to > from && Blank(text[static_cast<size_t>(to) - 1])) to--;
	// Line by line, past the mark a line starts with, and without the colours there were inside.
	std::string made;
	size_t at = static_cast<size_t>(from);
	const size_t end = static_cast<size_t>(to);
	int first = -1, last = 0;
	for (;;) {
		const size_t stop = std::min(end, text.find('\n', at));
		if (at == LineStart(text, at)) {
			size_t mark = CentredAt(text, at) ? 2 : 0;
			mark += MarkSize(text, at + mark);
			mark = std::min(mark, stop - at);
			made.append(text, at, mark);
			at += mark;
		}
		std::string piece;
		for (size_t i = at; i < stop; i++) {
			if (HueAt(text, i, size) != ClanHue::None) {
				const size_t close = HueEnd(text, i + size, stop);
				if (close != std::string::npos) {
					text[close] = '\x01';
					i += size - 1;
					continue;
				}
			}
			if (text[i] != '\x01') piece += text[i];
		}
		if (!piece.empty() || from == to) {
			made += open;
			if (first < 0) first = static_cast<int>(made.size());
			made += piece;
			last = static_cast<int>(made.size());
			made += '}';
		}
		if (stop >= end) break;
		made += '\n';
		at = stop + 1;
	}
	text.replace(static_cast<size_t>(from), end - static_cast<size_t>(from), made);
	to = from + last;
	from += std::max(0, first);
}

void ClanTextLink(std::string &text, int &from, int &to)
{
	std::string label = text.substr(static_cast<size_t>(from), static_cast<size_t>(to - from));
	const bool url = HttpsAt(label, 0) && label.find_first_of(" \n") == std::string::npos;
	const size_t nl = label.find('\n');
	if (nl != std::string::npos) label = label.substr(0, nl);
	const std::string made = url ? "[](" + label + ")" : "[" + label + "](" + kHttps + ")";
	text.replace(static_cast<size_t>(from), label.size(), made);
	// Ready to write what is missing: the words, or the address.
	from += url || label.empty() ? 1 : static_cast<int>(made.size()) - 1;
	to = from;
}
