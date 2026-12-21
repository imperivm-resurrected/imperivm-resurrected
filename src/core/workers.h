// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <system_error>
#include <thread>
#include <type_traits>

// A few threads that help the one that asks with a short piece of work in parts. It does the parts too, and all of them when no thread
// wakes in time, so it never takes longer than alone by more than a wake-up. One thread asks, always the same.
class Workers {
public:
	explicit Workers(int helpers) : wanted_(helpers) {}
	Workers(const Workers &) = delete;
	Workers &operator=(const Workers &) = delete;
	~Workers()
	{
		{
			std::lock_guard<std::mutex> lock(lock_);
			over_ = true;
		}
		wake_.notify_all();
		for (int i = 0; i < helpers_; i++) threads_[i].join();
	}

	// part(i) for each i below `parts`, in any order and at once; back when all are done.
	template <class Part> void Run(int parts, Part &&part)
	{
		if (parts > 1) Start();
		if (parts <= 1 || !helpers_) {
			for (int i = 0; i < parts; i++) part(i);
			return;
		}
		Job job;
		job.parts = parts;
		job.with = &part;
		job.call = [](void *with, int i) { (*static_cast<std::remove_reference_t<Part> *>(with))(i); };
		{
			std::lock_guard<std::mutex> lock(lock_);
			job_ = &job;
			serial_++;
		}
		wake_.notify_all();
		Work(job);
		std::unique_lock<std::mutex> lock(lock_);
		// From here on no other thread takes it up.
		job_ = nullptr;
		done_.wait(lock, [&] { return inside_ == 0; });
	}

private:
	static const int kMost = 8;
	struct Job {
		std::atomic<int> next{0};
		int parts = 0;
		void *with = nullptr;
		void (*call)(void *with, int i) = nullptr;
	};

	static void Work(Job &job)
	{
		for (int i = job.next++; i < job.parts; i = job.next++) job.call(job.with, i);
	}

	// With the first work, not with the object: one that is a global is made while the DLL loads.
	void Start()
	{
		if (started_) return;
		started_ = true;
		for (int i = 0; i < (std::min)(wanted_, static_cast<int>(kMost)); i++) {
			try {
				threads_[i] = std::thread([this] { Help(); });
			}
			catch (const std::system_error &) {
				return;
			}
			helpers_++;
		}
	}

	void Help()
	{
		unsigned seen = 0;
		std::unique_lock<std::mutex> lock(lock_);
		for (;;) {
			wake_.wait(lock, [&] { return over_ || (job_ && serial_ != seen); });
			if (over_) return;
			seen = serial_;
			Job &job = *job_;
			inside_++;
			lock.unlock();
			Work(job);
			lock.lock();
			if (--inside_ == 0) done_.notify_one();
		}
	}

	std::mutex lock_;
	std::condition_variable wake_, done_;
	std::thread threads_[kMost];
	Job *job_ = nullptr;
	unsigned serial_ = 0;
	int wanted_, helpers_ = 0, inside_ = 0;
	bool started_ = false, over_ = false;
};
