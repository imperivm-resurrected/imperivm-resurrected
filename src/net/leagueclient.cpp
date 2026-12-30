// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#include "net/leagueclient.h"
#include "addr/state.h"
#include "core/buildid.h"
#include "core/config.h"
#include "core/guard.h"
#include "core/json.h"
#include "i18n/tr.h"
#include "core/league.h"
#include "core/leagueranked.h"
#include "core/log.h"
#include "core/version.h"
#include "core/winpath.h"
#include "mods/mods.h"
#include "net/leagueclient_internal.h"
#include "net/patrons.h"
#include "net/steamnet.h"

using namespace leagueclient_impl;

namespace {

const DWORD kResolveMs = 5000, kConnectMs = 5000, kSendMs = 10000, kReceiveMs = 15000;
const size_t kMaxBody = 512 * 1024;
const DWORD kPollEveryMs = 3000, kPollRetryMs = 6000, kMeKeepMs = 60 * 1000, kMeRestMs = 30 * 60 * 1000, kAwayAfterMs = 10 * 60 * 1000;

struct Account {
	bool loaded = false;
	std::string token, steamId, name;
};

// What the screens see of the link: the phases in between, the code and the last failure.
struct Link {
	LeagueLinkPhase phase = LeagueLinkPhase::Unlinked;
	std::string code, url, steamUrl, pollToken, error;
	int64_t expiresAt = 0;
	bool polling = false;
	DWORD nextPoll = 0;
	unsigned serial = 0;
};

struct Me {
	// `wait`: until the next read, longer after reads that failed in a row (`fails`).
	DWORD at = 0, wait = kMeKeepMs;
	int fails = 0;
	// Something changed since the read on its way was asked for: its answer is thrown away and asked again.
	bool again = false;
	// What LeagueMeShared gives: never changed once given, only replaced (ChangeView).
	std::shared_ptr<const LeagueMeView> view = std::make_shared<const LeagueMeView>();
};

std::mutex g_mx;
Account g_account;
Link g_link;
Me g_me;
// The game's language as the game thread last read it: LeagueMeRefresh is also called from the threads of other requests, which must not
// read ModsLanguage.
std::string g_lang;

// Under g_mx.
void LoadAccount()
{
	if (g_account.loaded) return;
	g_account.loaded = true;
	const Config &c = GetConfig();
	g_account.token = c.leagueToken;
	g_account.steamId = c.leagueSteamId;
	g_account.name = c.leagueName;
}

// Under g_mx.
void StoreAccount(const std::string &token, const std::string &steamId, const std::string &name)
{
	g_account.loaded = true;
	g_account.token = token;
	g_account.steamId = steamId;
	g_account.name = name;
	Config &c = MutableConfig();
	c.leagueToken = token;
	c.leagueSteamId = steamId;
	c.leagueName = name;
	SaveLeagueAccount();
}

// Under g_mx.
bool AccountValid()
{
	LoadAccount();
	const uint64_t me = SteamOwnId();
	return me && !g_account.token.empty() && g_account.steamId == std::to_string(me);
}

// It goes into a header: printable ASCII only.
bool UsableToken(const std::string &token)
{
	if (token.empty() || token.size() > 1024) return false;
	for (unsigned char c : token) {
		if (c <= ' ' || c > '~') return false;
	}
	return true;
}

std::wstring UserAgent()
{
	return winpath::Widen(std::string("ImperivmResurrected/") + ModVersionText() + " (league)", CP_UTF8);
}

// `token`: the one the request that was refused carried; a request of an account unlinked meanwhile does not forget the new one.
void Forget(const char *why, const std::string &token)
{
	{
		std::lock_guard<std::mutex> lock(g_mx);
		if (g_account.token.empty() || g_account.token != token) return;
		StoreAccount("", "", "");
		g_me = Me();
		g_link.error = "The league no longer recognises this computer. Link your account again.";
	}
	LogW("league", "account forgotten: %s", why);
}

void Open(const std::string &url)
{
	ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void StartLink(unsigned serial, std::string lang)
{
	Json body = Json::MakeObject();
	body.Set("steamId", Json::MakeString(std::to_string(SteamOwnId())));
	body.Set("name", Json::MakeString(SteamOnlinePlayerName()));
	body.Set("lang", Json::MakeString(lang));
	const HttpReply r = Http("POST", "/v1/link/start", body.Dump(), false);
	Json j;
	LeagueLinkCode start;
	const bool ok = r.Ok() && Json::Parse(r.body, j) && LeagueParseLinkStart(j, start);
	const std::string steamUrl = ok ? LeagueSteamLinkUrl(start.steamUrl, LeagueApiBase()) : std::string();
	if (ok) {
		LogI("league", "link: code issued, valid until %lld%s", static_cast<long long>(start.expiresAt),
			steamUrl.empty() ? (start.steamUrl.empty() ? "; the server has no Steam sign-in page" : "; its Steam sign-in page is not the server's, ignored")
							 : "");
	}
	else LogW("league", "link: could not get a code (%s)", r.Describe().c_str());
	{
		std::lock_guard<std::mutex> lock(g_mx);
		if (g_link.serial != serial || g_link.phase != LeagueLinkPhase::Starting) return;
		if (!ok) {
			g_link.phase = LeagueLinkPhase::Unlinked;
			if (r.status == 429) g_link.error = "Too many link codes were asked for this account. Try again in a few minutes.";
			else g_link.error = FailureText(r);
			return;
		}
		g_link.phase = LeagueLinkPhase::Waiting;
		g_link.code = start.code;
		g_link.url = start.url;
		g_link.steamUrl = steamUrl;
		g_link.pollToken = start.pollToken;
		g_link.expiresAt = start.expiresAt;
		g_link.nextPoll = GetTickCount() + kPollEveryMs;
	}
	if (!steamUrl.empty()) SteamOpenWebPage(steamUrl);
}

void PollLink(unsigned serial, std::string pollToken)
{
	const HttpReply r = Http("GET", "/v1/link/poll?token=" + UrlEncode(pollToken), "", false);
	Json j;
	const bool parsed = !r.body.empty() && Json::Parse(r.body, j);
	const LeagueLinkPoll poll = r.status == 410 || (r.Ok() && parsed) ? LeagueParseLinkPoll(r.status, j) : LeagueLinkPoll();
	const std::string own = std::to_string(SteamOwnId());
	bool linked = false;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		g_link.polling = false;
		if (g_link.serial != serial || g_link.phase != LeagueLinkPhase::Waiting) return;
		switch (poll.status) {
		case LeaguePollStatus::Pending: g_link.nextPoll = GetTickCount() + kPollEveryMs; return;
		case LeaguePollStatus::Expired:
			g_link = Link();
			g_link.serial = serial + 1;
			g_link.error = "The code expired before it was confirmed. Ask for a new one.";
			break;
		case LeaguePollStatus::Linked:
			if (!UsableToken(poll.gameToken)) {
				g_link = Link();
				g_link.serial = serial + 1;
				g_link.error = "The league server refused the request. Try again later.";
				break;
			}
			if (!poll.steamId.empty() && poll.steamId != own) {
				g_link = Link();
				g_link.serial = serial + 1;
				g_link.error = "That code was confirmed with another Steam account. Sign in on the website with this one.";
				break;
			}
			StoreAccount(poll.gameToken, own, poll.name.empty() ? SteamOnlinePlayerName() : poll.name);
			g_link = Link();
			g_link.serial = serial + 1;
			g_me = Me();
			linked = true;
			break;
		default: g_link.nextPoll = GetTickCount() + std::max<DWORD>(kPollRetryMs, static_cast<DWORD>(std::min(r.retryAfterSec, 300)) * 1000); break;
		}
	}
	if (linked) {
		LogI("league", "link: account linked");
		LeagueMeRefresh(true);
		PatronsForget(SteamOwnId());
	}
	else if (poll.status == LeaguePollStatus::Unknown) LogD("league", "link: no answer to the poll (%s); trying again", r.Describe().c_str());
	else if (poll.status != LeaguePollStatus::Pending) LogI("league", "link: ended without linking (%s)", poll.status == LeaguePollStatus::Expired ? "expired" : "another Steam account");
}

void Unlink(unsigned serial)
{
	const HttpReply r = Http("DELETE", "/v1/link/token", "", true);
	if (r.Ok() || r.status == 401) LogI("league", "unlinked: the server revoked the token");
	else LogW("league", "unlinked here, but the server did not revoke the token (%s)", r.Describe().c_str());
	{
		std::lock_guard<std::mutex> lock(g_mx);
		StoreAccount("", "", "");
		g_me = Me();
		if (g_link.serial == serial) g_link = Link();
		g_link.serial = serial + 1;
	}
	PatronsForget(SteamOwnId());
}

// In the game's language: the seasons' names of the rewards come translated.
void FetchMe(std::string lang)
{
	std::string token, steamId;
	AccountFor(token, steamId);
	const HttpReply r = Http("GET", "/v1/league/me?lang=" + lang, "", true);
	Json j;
	LeagueMe me;
	const bool ok = r.Ok() && Json::Parse(r.body, j) && LeagueParseMe(j, me);
	if (!ok && r.status != 401) LogW("league", "could not read the player's standing (%s)", r.Describe().c_str());
	std::unique_lock<std::mutex> lock(g_mx);
	// The account was unlinked or linked again meanwhile: this answer is of the one before, and the new one is read on its own.
	if (g_account.token != token) return;
	if (std::exchange(g_me.again, false) && ok) {
		lock.unlock();
		FetchMe(std::move(lang));
		return;
	}
	if (ok && me.hidden.known) PlayerClanLook(SteamOwnId(), me.hidden.clan, !me.hidden.tag);
	g_me.at = GetTickCount();
	g_me.fails = ok ? 0 : g_me.fails + 1;
	g_me.wait = RetryDelayMs(r, g_me.fails, kMeKeepMs, kMeKeepMs, kMeRestMs);
	if (!ok) {
		const bool failed = r.status != 401;
		ChangeView(g_me.view, [failed](LeagueMeView &v) {
			v.loading = false;
			v.failed = failed;
		});
		return;
	}
	auto v = std::make_shared<LeagueMeView>();
	v->loaded = true;
	v->me = std::move(me);
	g_me.view = std::move(v);
}

}

namespace leagueclient_impl {

std::string HttpReply::Describe() const
{
	if (!failure.empty()) return failure;
	std::string out = std::to_string(status);
	Json j;
	if (!body.empty() && Json::Parse(body, j)) {
		const std::string code = j.GetString("error"), message = j.GetString("message");
		if (!code.empty()) out += " " + code;
		if (!message.empty()) out += ": " + message;
	}
	return out;
}

int64_t NowMs()
{
	FILETIME ft;
	GetSystemTimeAsFileTime(&ft);
	const unsigned long long t = (static_cast<unsigned long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
	return static_cast<int64_t>((t - winpath::kUnixEpochAsFileTime) / 10000ULL);
}

int64_t TickMs()
{
	return static_cast<int64_t>(GetTickCount64());
}

std::string OwnId()
{
	const uint64_t me = SteamOwnId();
	return me ? std::to_string(me) : std::string();
}

std::string LangCode()
{
	return LeagueLangCode(ModsLanguage());
}

bool InGame()
{
	return *reinterpret_cast<void **>(addr::kGame) != nullptr;
}

bool GameInFront()
{
	DWORD pid = 0;
	const HWND front = GetForegroundWindow();
	return front && GetWindowThreadProcessId(front, &pid) && pid == GetCurrentProcessId();
}

bool PlayerAway()
{
	if (!GameInFront()) return true;
	LASTINPUTINFO input = {sizeof(input)};
	return GetLastInputInfo(&input) && GetTickCount() - input.dwTime > kAwayAfterMs;
}

unsigned RetryDelayMs(const HttpReply &r, int fails, unsigned normalMs, unsigned firstMs, unsigned capMs)
{
	return static_cast<unsigned>(LeagueBackoffMs(r.status, fails, r.retryAfterSec, normalMs, firstMs, capMs));
}

const char *FailureText(const HttpReply &r)
{
	// The league plays only official builds (the server's src/builds.ts): this one is not, and trying again will not help.
	if (r.status == 426 && r.body.find("\"outdated\":true") != std::string::npos) return "This version of Imperivm Resurrected is out of date. Update it from the main menu to play the league and tournaments.";
	if (r.status == 426 && r.body.find("\"unofficial_build\"") != std::string::npos) return "This copy of Imperivm Resurrected is not an official version. Install the official one to play the league and tournaments.";
	return r.status ? "The league server refused the request. Try again later." : "Couldn't reach the league server. Check your connection and try again.";
}

std::string UrlEncode(const std::string &s)
{
	static const char kHex[] = "0123456789ABCDEF";
	std::string out;
	for (unsigned char c : s) {
		if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += static_cast<char>(c);
		else {
			out += '%';
			out += kHex[c >> 4];
			out += kHex[c & 15];
		}
	}
	return out;
}

bool AccountFor(std::string &token, std::string &steamId)
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (!AccountValid()) return false;
	token = g_account.token;
	steamId = g_account.steamId;
	return true;
}

std::string AccountSteamId()
{
	std::lock_guard<std::mutex> lock(g_mx);
	LoadAccount();
	return g_account.steamId;
}

HttpReply Http(const char *method, const std::string &path, const std::string &body, bool auth)
{
	return HttpWith(method, path, body, auth, HttpOptions());
}

HttpReply HttpWith(const char *method, const std::string &path, const std::string &body, bool auth, const HttpOptions &options)
{
	HttpReply out;
	std::string token, steamId;
	if (auth && !AccountFor(token, steamId)) {
		out.failure = "not linked";
		return out;
	}
	const std::wstring url = winpath::Widen(LeagueApiBase() + path, CP_UTF8);
	URL_COMPONENTS uc = {sizeof(uc)};
	wchar_t host[256] = {};
	uc.lpszHostName = host;
	uc.dwHostNameLength = 256;
	uc.dwUrlPathLength = static_cast<DWORD>(-1);
	uc.dwExtraInfoLength = static_cast<DWORD>(-1);
	if (url.empty() || !WinHttpCrackUrl(url.c_str(), 0, 0, &uc)) {
		out.failure = "invalid address";
		return out;
	}
	const bool secure = uc.nScheme == INTERNET_SCHEME_HTTPS;
	const std::wstring object = std::wstring(uc.lpszUrlPath, uc.dwUrlPathLength) + (uc.lpszExtraInfo ? std::wstring(uc.lpszExtraInfo, uc.dwExtraInfoLength) : L"");
	const std::wstring agent = UserAgent();
	HINTERNET s = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!s) s = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (s) WinHttpSetTimeouts(s, kResolveMs, kConnectMs, options.sendMs ? options.sendMs : kSendMs, options.receiveMs ? options.receiveMs : kReceiveMs);
	HINTERNET c = s ? WinHttpConnect(s, std::wstring(uc.lpszHostName, uc.dwHostNameLength).c_str(), uc.nPort, 0) : nullptr;
	HINTERNET r = c ? WinHttpOpenRequest(c, winpath::Widen(method, CP_UTF8).c_str(), object.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
						  secure ? WINHTTP_FLAG_SECURE : 0)
					: nullptr;
	// Compressed answers, where Windows knows how (8.1 and later); not when the progress counts the bytes.
	DWORD unpack = WINHTTP_DECOMPRESSION_FLAG_ALL;
	if (r && !options.progress) WinHttpSetOption(r, WINHTTP_OPTION_DECOMPRESSION, &unpack, sizeof(unpack));
	auto close = [&] {
		if (r) WinHttpCloseHandle(r);
		if (c) WinHttpCloseHandle(c);
		if (s) WinHttpCloseHandle(s);
	};
	if (!r) {
		out.failure = "could not connect";
		close();
		return out;
	}
	std::wstring headers = winpath::Widen(std::string("Accept: ") + (options.accept ? options.accept : "application/json") + "\r\n", CP_UTF8);
	if (!body.empty()) headers += winpath::Widen(std::string("Content-Type: ") + (options.contentType ? options.contentType : "application/json; charset=utf-8") + "\r\n", CP_UTF8);
	if (auth) headers += L"Authorization: Bearer " + winpath::Widen(token, CP_UTF8) + L"\r\n";
	// The league plays only official builds of the mod: every request says which one this is (the SHA-256 of its DLL).
	if (!BuildSha256().empty()) headers += L"X-IR-Build: " + winpath::Widen(BuildSha256(), CP_UTF8) + L"\r\n";
	const DWORD size = static_cast<DWORD>(body.size());
	// With a progress to tell, the body goes in pieces.
	const bool pieces = options.progress && size > 0;
	bool sent = WinHttpSendRequest(r, headers.c_str(), static_cast<DWORD>(-1), size && !pieces ? const_cast<char *>(body.data()) : WINHTTP_NO_REQUEST_DATA,
					pieces ? 0 : size, size, 0) != FALSE;
	for (DWORD at = 0; sent && pieces && at < size;) {
		DWORD wrote = 0;
		const DWORD piece = std::min<DWORD>(64 * 1024, size - at);
		sent = WinHttpWriteData(r, body.data() + at, piece, &wrote) != FALSE && wrote > 0;
		at += wrote;
		options.progress(at, size);
	}
	if (!sent || !WinHttpReceiveResponse(r, nullptr)) {
		out.failure = "network error " + std::to_string(GetLastError());
		close();
		return out;
	}
	DWORD code = 0, codeSize = sizeof(code);
	WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &codeSize, WINHTTP_NO_HEADER_INDEX);
	out.status = static_cast<int>(code);
	DWORD length = 0, lengthSize = sizeof(length);
	if (!WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &length, &lengthSize, WINHTTP_NO_HEADER_INDEX)) length = 0;
	const size_t most = options.maxBody ? options.maxBody : kMaxBody;
	char buf[16384];
	for (;;) {
		DWORD n = 0;
		if (!WinHttpReadData(r, buf, sizeof(buf), &n)) {
			out.failure = "connection interrupted";
			break;
		}
		if (!n) break;
		if (out.body.size() + n > most) {
			out.failure = "answer too large";
			break;
		}
		out.body.append(buf, n);
		if (options.progress && !pieces) options.progress(out.body.size(), length);
	}
	if (out.status == 429 || out.status == 503) {
		wchar_t wait[64] = {};
		DWORD waitSize = sizeof(wait);
		if (WinHttpQueryHeaders(r, WINHTTP_QUERY_RETRY_AFTER, WINHTTP_HEADER_NAME_BY_INDEX, wait, &waitSize, WINHTTP_NO_HEADER_INDEX)) {
			std::string text;
			for (const wchar_t *w = wait; *w; w++) text += *w < 128 ? static_cast<char>(*w) : '?';
			out.retryAfterSec = LeagueParseRetryAfter(text);
		}
	}
	close();
	if (out.status == 429) {
		Json j;
		if (!out.body.empty() && Json::Parse(out.body, j)) out.retryAfterSec = std::max(out.retryAfterSec, LeagueParseError(j).retryAfter);
	}
	if (auth && out.status == 401) Forget("the server answered 401 to the token", token);
	return out;
}

}

std::string LeagueApiBase()
{
	static std::once_flag logged;
	const std::string base = LeagueBaseUrl(GetConfig().leagueUrl);
	std::call_once(logged, [&base] {
		std::string wanted = GetConfig().leagueUrl;
		while (!wanted.empty() && (wanted.back() == '/' || wanted.back() == ' ')) wanted.pop_back();
		if (!wanted.empty() && LeagueUrlIsDefault(base) && !LeagueUrlIsDefault(wanted)) {
			LogW("league", "the configured server \"%s\" is not allowed (https, or http only to this computer); using the public one", wanted.c_str());
		}
		else if (!LeagueUrlIsDefault(base)) LogI("league", "server: %s", base.c_str());
	});
	return base;
}

std::string LeagueGetJson(const std::string &path, Json &out)
{
	const HttpReply r = Http("GET", path, "", false);
	if (!r.Ok()) return r.Describe();
	std::string error;
	if (!Json::Parse(r.body, out, &error)) return "invalid answer (" + error + ")";
	return std::string();
}

LeagueLinkView LeagueLinkState()
{
	LeagueLinkView v;
	v.steamReady = SteamOwnId() != 0;
	std::lock_guard<std::mutex> lock(g_mx);
	const bool valid = AccountValid();
	v.phase = g_link.phase != LeagueLinkPhase::Unlinked ? g_link.phase : valid ? LeagueLinkPhase::Linked : LeagueLinkPhase::Unlinked;
	v.code = g_link.code;
	v.url = g_link.url;
	v.steamUrl = g_link.steamUrl;
	v.expiresAt = g_link.expiresAt;
	v.error = g_link.error;
	v.name = valid ? g_account.name : std::string();
	v.otherAccount = v.steamReady && !valid && !g_account.token.empty();
	return v;
}

bool LeagueLinked()
{
	std::lock_guard<std::mutex> lock(g_mx);
	return AccountValid();
}

void LeagueLinkStart()
{
	if (!SteamOwnId()) {
		std::lock_guard<std::mutex> lock(g_mx);
		g_link.error = "Steam is not available. Open Steam and try again.";
		return;
	}
	unsigned serial = 0;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		if (g_link.phase == LeagueLinkPhase::Starting || g_link.phase == LeagueLinkPhase::Waiting || g_link.phase == LeagueLinkPhase::Unlinking) return;
		serial = ++g_link.serial;
		g_link.phase = LeagueLinkPhase::Starting;
		g_link.error.clear();
	}
	LogI("league", "link: asking for a code");
	SafeThread(StartLink, serial, LangCode()).detach();
}

void LeagueLinkCancel()
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (g_link.phase != LeagueLinkPhase::Starting && g_link.phase != LeagueLinkPhase::Waiting) return;
	const unsigned serial = g_link.serial + 1;
	g_link = Link();
	g_link.serial = serial;
	LogI("league", "link: cancelled");
}

void LeagueUnlink()
{
	unsigned serial = 0;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		LoadAccount();
		if (g_account.token.empty() || g_link.phase != LeagueLinkPhase::Unlinked) return;
		serial = ++g_link.serial;
		g_link.phase = LeagueLinkPhase::Unlinking;
		g_link.error.clear();
	}
	SafeThread(Unlink, serial).detach();
}

void LeagueOpenLinkPage()
{
	std::string url, steamUrl;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		url = g_link.url;
		steamUrl = g_link.steamUrl;
	}
	if (!steamUrl.empty()) SteamOpenWebPage(steamUrl);
	else Open(LeagueBrowserUrl(url));
}

bool LeagueLinkOfferDeclined()
{
	std::lock_guard<std::mutex> lock(g_mx);
	return !GetConfig().leagueOfferLink;
}

void LeagueDeclineLinkOffer()
{
	{
		std::lock_guard<std::mutex> lock(g_mx);
		if (!GetConfig().leagueOfferLink) return;
		MutableConfig().leagueOfferLink = false;
		SaveLeagueOffer();
	}
	LogI("league", "link: the offer to link was declined; not shown again");
}

LeagueMeView LeagueMeState()
{
	return *LeagueMeShared();
}

std::shared_ptr<const LeagueMeView> LeagueMeShared()
{
	static const std::shared_ptr<const LeagueMeView> none = std::make_shared<const LeagueMeView>();
	std::lock_guard<std::mutex> lock(g_mx);
	return AccountValid() ? g_me.view : none;
}

void LeagueMeChange(const std::function<void(LeagueMe &)> &change)
{
	std::lock_guard<std::mutex> lock(g_mx);
	if (!AccountValid() || !g_me.view->loaded) return;
	ChangeView(g_me.view, [&change](LeagueMeView &v) { change(v.me); });
	g_me.again = g_me.again || g_me.view->loading;
}

void LeagueMeRefresh(bool force)
{
	std::string lang;
	{
		std::lock_guard<std::mutex> lock(g_mx);
		if (!AccountValid()) return;
		if (g_me.view->loading) {
			g_me.again = g_me.again || force;
			return;
		}
		if (!force && g_me.at && (GetTickCount() - g_me.at < g_me.wait || PlayerAway())) return;
		ChangeView(g_me.view, [](LeagueMeView &v) { v.loading = true; });
		lang = g_lang;
	}
	// Before the first tick only the game thread calls this.
	if (lang.empty()) lang = LangCode();
	SafeThread(FetchMe, lang).detach();
}

void LeagueGameThreadTick()
{
	unsigned serial = 0;
	std::string pollToken;
	const std::string lang = LangCode();
	{
		std::lock_guard<std::mutex> lock(g_mx);
		g_lang = lang;
		if (g_link.phase == LeagueLinkPhase::Waiting && !g_link.polling && static_cast<int>(GetTickCount() - g_link.nextPoll) >= 0) {
			if (g_link.expiresAt && NowMs() > g_link.expiresAt + 5000) {
				const unsigned next = g_link.serial + 1;
				g_link = Link();
				g_link.serial = next;
				g_link.error = "The code expired before it was confirmed. Ask for a new one.";
			}
			else {
				g_link.polling = true;
				serial = g_link.serial;
				pollToken = g_link.pollToken;
			}
		}
	}
	if (!pollToken.empty()) SafeThread(PollLink, serial, pollToken).detach();
	MatchTick();
	RankedTick();
	TourneyTick();
}
