// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/logwriter.h"

#include <cstring>
#include <utility>

namespace {
const size_t kKeptBytes = 1u << 20;
// A thread that died (the process is ending) or crashed holding a lock never gives it back.
const DWORD kLockMs = 250;

class Lock {
public:
	explicit Lock(SRWLOCK &lock) : lock_(lock)
	{
		const DWORD start = GetTickCount();
		while (!(held_ = TryAcquireSRWLockExclusive(&lock_) != 0) && GetTickCount() - start < kLockMs) Sleep(0);
	}
	~Lock()
	{
		if (held_) ReleaseSRWLockExclusive(&lock_);
	}
	Lock(const Lock &) = delete;
	Lock &operator=(const Lock &) = delete;
	bool Held() const { return held_; }

private:
	SRWLOCK &lock_;
	bool held_ = false;
};
}

LogWriter::~LogWriter() { Close(); }

bool LogWriter::Open(const std::string &path)
{
	file_ = CreateFileA(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file_ == INVALID_HANDLE_VALUE) return false;
	kept_.reset(new char[kKeptBytes]);
	writing_.reset(new char[kKeptBytes]);
	return true;
}

void LogWriter::Start()
{
	if (file_ == INVALID_HANDLE_VALUE || thread_) return;
	wake_ = CreateEventA(nullptr, FALSE, FALSE, nullptr);
	if (wake_) thread_ = CreateThread(nullptr, 0, Run, this, 0, nullptr);
}

DWORD WINAPI LogWriter::Run(void *self)
{
	LogWriter &w = *static_cast<LogWriter *>(self);
	InterlockedExchange(&w.running_, 1);
	while (!w.stop_) {
		WaitForSingleObject(w.wake_, INFINITE);
		w.Flush();
	}
	return 0;
}

bool LogWriter::Append(const char *data, size_t size)
{
	const Lock lock(keptLock_);
	if (!lock.Held()) return false;
	size_t n = size_;
	for (size_t i = 0; i < size; i++) {
		if (n + 2 > kKeptBytes) return false;
		if (data[i] == '\n') kept_[n++] = '\r';
		kept_[n++] = data[i];
	}
	size_ = n;
	return true;
}

void LogWriter::Write(const char *data, size_t size)
{
	if (file_ == INVALID_HANDLE_VALUE || !size) return;
	if (!Append(data, size)) {
		Flush();
		Append(data, size);
	}
	if (running_) SetEvent(wake_);
	else Flush();
}

void LogWriter::Flush()
{
	if (file_ == INVALID_HANDLE_VALUE) return;
	const Lock file(fileLock_);
	if (!file.Held()) return;
	size_t size = 0;
	{
		const Lock lock(keptLock_);
		if (!lock.Held()) return;
		std::swap(kept_, writing_);
		std::swap(size, size_);
	}
	WriteOut(writing_.get(), size);
}

void LogWriter::WriteOut(const char *data, size_t size)
{
	while (size) {
		DWORD done = 0;
		if (!WriteFile(file_, data, static_cast<DWORD>(size), &done, nullptr) || !done) return;
		data += done;
		size -= done;
	}
}

void LogWriter::Close()
{
	if (file_ == INVALID_HANDLE_VALUE) return;
	InterlockedExchange(&stop_, 1);
	InterlockedExchange(&running_, 0);
	Flush();
	if (thread_) {
		// While the process ends the thread is already gone, and this returns at once.
		SetEvent(wake_);
		WaitForSingleObject(thread_, kLockMs);
		CloseHandle(thread_);
		thread_ = nullptr;
	}
	CloseHandle(file_);
	file_ = INVALID_HANDLE_VALUE;
}
