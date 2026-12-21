// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <windows.h>

#include <memory>
#include <string>

#include "core/logcore.h"

// The log's file, written by a thread of its own: an antivirus or a busy disk can hold one write for hundreds of ms, and the thread
// that logs is often the game's. A line is kept in memory and the writer is woken at once. Flush() writes what is kept from the thread
// that calls it, for what must be on disk before going on (an error, a report, the end of the session).
//
// Until the writer runs (threads do not start while the DLL is loading) every line is written where it is logged.
class LogWriter : public LogSink {
public:
	~LogWriter();
	bool Open(const std::string &path);
	void Start();
	void Write(const char *data, size_t size) override;
	void Flush();
	void Close();

private:
	static DWORD WINAPI Run(void *self);
	bool Append(const char *data, size_t size);
	void WriteOut(const char *data, size_t size);

	HANDLE file_ = INVALID_HANDLE_VALUE, wake_ = nullptr, thread_ = nullptr;
	// `fileLock_` is taken first: who holds it takes the kept lines and writes them, so they stay in order.
	SRWLOCK fileLock_ = SRWLOCK_INIT, keptLock_ = SRWLOCK_INIT;
	std::unique_ptr<char[]> kept_, writing_;
	size_t size_ = 0;
	volatile LONG running_ = 0, stop_ = 0;
};
