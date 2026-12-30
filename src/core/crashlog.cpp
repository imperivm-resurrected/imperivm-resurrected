// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstdint>
#include <cstring>

#include "core/crashlog.h"
#include "core/log.h"
#include "core/sysinfo.h"

thread_local int g_crashLogQuiet = 0;

namespace {

LONG g_logged = 0;
const LONG kMaxLogged = 4;

bool DescribeAddress(uintptr_t addr, char *out, size_t size)
{
	HMODULE mod = nullptr;
	if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCSTR>(addr), &mod) || !mod) {
		return false;
	}
	char path[MAX_PATH] = {};
	GetModuleFileNameA(mod, path, MAX_PATH);
	const char *name = strrchr(path, '\\');
	sprintf_s(out, size, "%s+%x", name ? name + 1 : path, static_cast<unsigned>(addr - reinterpret_cast<uintptr_t>(mod)));
	return true;
}

bool IsCodeAddress(uintptr_t addr)
{
	MEMORY_BASIC_INFORMATION mbi;
	if (!VirtualQuery(reinterpret_cast<void *>(addr), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return false;
	return (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

const int kStackWords = 2048;

// How many words from esp, up to kStackWords, lie in the memory region that holds them.
int StackWords(const CONTEXT *c)
{
	MEMORY_BASIC_INFORMATION mbi;
	if (!VirtualQuery(reinterpret_cast<const void *>(c->Esp), &mbi, sizeof(mbi))) return 0;
	const uintptr_t stackEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
	if (stackEnd <= c->Esp) return 0;
	const uintptr_t words = (stackEnd - c->Esp) / sizeof(uintptr_t);
	return words < static_cast<uintptr_t>(kStackWords) ? static_cast<int>(words) : kStackWords;
}

void LogContext(const char *tag, const CONTEXT *c, LogLevel level, const uintptr_t *sp, int words)
{
	LogAt(level, "crash", "%s registers: eax=%08lx ebx=%08lx ecx=%08lx edx=%08lx esi=%08lx edi=%08lx ebp=%08lx esp=%08lx", tag, c->Eax, c->Ebx, c->Ecx, c->Edx,
		c->Esi, c->Edi, c->Ebp, c->Esp);
	int shown = 0;
	char line[1024] = "";
	for (int k = 0; k < words && shown < 48; k++) {
		const uintptr_t v = sp[k];
		if (v < 0x10000 || !IsCodeAddress(v)) continue;
		char d[160];
		if (!DescribeAddress(v, d, sizeof(d))) continue;
		char item[200];
		sprintf_s(item, " [+%x]%s", k * 4, d);
		if (strlen(line) + strlen(item) > 900) {
			LogAt(level, "crash", "%s stack:%s", tag, line);
			line[0] = 0;
		}
		strcat_s(line, item);
		shown++;
	}
	if (line[0]) LogAt(level, "crash", "%s stack:%s", tag, line);
}

// The text of a C++ exception: MSVC's std::exception holds a vtable and then the text. A failed `new` ("bad allocation") and a missing file
// look alike in the game's own crash report, which only says "COULDN'T FIND OR PARSE MAP FILE" (what its symbol lookup prints without a map file).
void CppExceptionText(const EXCEPTION_RECORD *er, char *what, size_t size)
{
	strcpy_s(what, size, "?");
	__try {
		if (er->NumberParameters >= 2 && er->ExceptionInformation[1]) {
			const char *text = reinterpret_cast<const char *const *>(er->ExceptionInformation[1])[1];
			size_t n = 0;
			for (; text && n < size - 1 && text[n] >= 32 && text[n] < 127; n++) what[n] = text[n];
			if (n) what[n] = 0;
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER) {
	}
}

// What is left of the game's 4 GB, in a stack buffer (the heap may be what ran out). The largest free block matters more than the sum: a heap
// grows by one piece.
void MemoryLeft(char *out, size_t size)
{
	MEMORYSTATUSEX m = {};
	m.dwLength = sizeof(m);
	if (!GlobalMemoryStatusEx(&m)) {
		strcpy_s(out, size, "memory unknown");
		return;
	}
	sprintf_s(out, size, "free: %lu MB of the game's addresses (largest block %lu MB), %lu MB of memory, %lu MB with the page file",
		static_cast<unsigned long>(m.ullAvailVirtual >> 20), LargestFreeBlockMb(), static_cast<unsigned long>(m.ullAvailPhys >> 20),
		static_cast<unsigned long>(m.ullAvailPageFile >> 20));
}

LONG CALLBACK Handler(EXCEPTION_POINTERS *ep)
{
	const DWORD code = ep->ExceptionRecord->ExceptionCode;
	if (code == 0xE06D7363 && g_crashLogQuiet == 0) {
		static LONG cpp = 0, noMemory = 0;
		char what[64];
		CppExceptionText(ep->ExceptionRecord, what, sizeof(what));
		// Always for a failed `new`, whatever the other exceptions used of the limit: it is the one that ends in a crash.
		const bool bad = strncmp(what, "bad alloc", 9) == 0;
		if (InterlockedIncrement(bad ? &noMemory : &cpp) <= 8) {
			g_crashLogQuiet++;
			char where[160] = "?", left[200] = "";
			DescribeAddress(reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress), where, sizeof(where));
			if (bad) MemoryLeft(left, sizeof(left));
			LogW("crash", "C++ exception \"%s\" thrown in %s; thread %lu%s%s", what, where, GetCurrentThreadId(), bad ? "; " : "", left);
			g_crashLogQuiet--;
		}
		return EXCEPTION_CONTINUE_SEARCH;
	}
	if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_STACK_OVERFLOW &&
		code != 0xC0000374 && code != EXCEPTION_PRIV_INSTRUCTION) {
		return EXCEPTION_CONTINUE_SEARCH;
	}
	if (g_crashLogQuiet > 0) return EXCEPTION_CONTINUE_SEARCH;
	if (InterlockedIncrement(&g_logged) > kMaxLogged) return EXCEPTION_CONTINUE_SEARCH;
	const CONTEXT *c = ep->ContextRecord;
	char where[160] = "?";
	DescribeAddress(c->Eip, where, sizeof(where));
	const ULONG_PTR *info = ep->ExceptionRecord->ExceptionInformation;
	LogF("crash", "CRASH %08lx at %08lx (%s)%s%08lx; thread %lu", code, static_cast<unsigned long>(c->Eip), where,
		code == EXCEPTION_ACCESS_VIOLATION ? (info[0] == 1 ? ", writing to " : info[0] == 8 ? ", executing " : ", reading ") : ", data",
		static_cast<unsigned long>(code == EXCEPTION_ACCESS_VIOLATION ? info[1] : 0), GetCurrentThreadId());
	LogContext("CRASH", c, kLogFatal, reinterpret_cast<const uintptr_t *>(c->Esp), StackWords(c));
	return EXCEPTION_CONTINUE_SEARCH;
}

}

namespace {

HANDLE g_mainThread = nullptr;
std::atomic<DWORD> g_loadingSince{0};
const int kHangChecks = 3, kHangChecksLoading = 24;
const DWORD kBootGraceMs = 90000;
DWORD g_bootTick = 0;
uintptr_t g_hangStack[kStackWords];

BOOL CALLBACK FindGameWindow(HWND hwnd, LPARAM param)
{
	DWORD pid = 0;
	GetWindowThreadProcessId(hwnd, &pid);
	if (pid != GetCurrentProcessId() || !IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) return TRUE;
	*reinterpret_cast<HWND *>(param) = hwnd;
	return FALSE;
}

DWORD WINAPI Watchdog(void *)
{
	int hung = 0, logged = 0;
	bool reported = false;
	for (;;) {
		Sleep(1000);
		HWND wnd = nullptr;
		EnumWindows(FindGameWindow, reinterpret_cast<LPARAM>(&wnd));
		if (!wnd) continue;
		DWORD_PTR result = 0;
		if (SendMessageTimeoutA(wnd, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 1500, &result)) {
			hung = 0;
			reported = false;
			continue;
		}
		const bool starting = GetTickCount() - g_bootTick < kBootGraceMs;
		const int limit = g_loadingSince.load() || starting ? kHangChecksLoading : kHangChecks;
		if (++hung < limit || reported || logged >= 3) continue;
		reported = true;
		logged++;
		CONTEXT c = {};
		c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
		if (SuspendThread(g_mainThread) == static_cast<DWORD>(-1)) continue;
		// Only lock-free calls while the main thread is stopped: it may hold the log's lock, the heap's or the loader's.
		const bool ok = GetThreadContext(g_mainThread, &c) != 0;
		const int words = ok ? StackWords(&c) : 0;
		if (words) memcpy(g_hangStack, reinterpret_cast<const void *>(c.Esp), words * sizeof(uintptr_t));
		ResumeThread(g_mainThread);
		if (ok) {
			char where[160] = "?";
			DescribeAddress(c.Eip, where, sizeof(where));
			g_crashLogQuiet++;
			LogE("crash", "HANG: the main thread has not responded for a few seconds; it is at %08lx (%s)", static_cast<unsigned long>(c.Eip), where);
			LogContext("HANG", &c, kLogError, g_hangStack, words);
			g_crashLogQuiet--;
		}
	}
}

}

void CrashLogLoadingBegin()
{
	g_loadingSince = GetTickCount() | 1;
}

bool CrashLogLoadingEnd()
{
	const DWORD since = g_loadingSince.exchange(0);
	if (!since) return false;
	LogI("game", "game load took %.1f s", static_cast<double>(GetTickCount() - since) / 1000.0);
	return true;
}

void CrashLogCaller(const char *tag)
{
	CONTEXT c = {};
	RtlCaptureContext(&c);
	const int words = StackWords(&c);
	LogContext(tag, &c, kLogInfo, reinterpret_cast<const uintptr_t *>(c.Esp), words);
}

void InstallCrashLog()
{
	g_bootTick = GetTickCount();
	AddVectoredExceptionHandler(1, Handler);
	ULONG guarantee = 64 * 1024;
	SetThreadStackGuarantee(&guarantee);
	if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, 0)) {
		CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);
	}
}
