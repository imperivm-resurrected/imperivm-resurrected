// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "check.h"

#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "core/logwriter.h"

namespace {
std::string ReadAll(const std::string &path)
{
	std::ifstream in(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void Put(LogWriter &w, const std::string &line) { w.Write(line.data(), line.size()); }
}

int main()
{
	char folder[MAX_PATH];
	GetTempPathA(MAX_PATH, folder);
	const std::string path = std::string(folder) + "imperivm-logwriter-" + std::to_string(GetCurrentProcessId()) + ".log";

	{
		LogWriter w;
		CHECK(w.Open(path));
		Put(w, "before\n");
		CHECK(ReadAll(path) == "before\r\n");
		w.Start();
		Put(w, "an error\n");
		w.Flush();
		CHECK(ReadAll(path) == "before\r\nan error\r\n");
		w.Close();
		Put(w, "late\n");
		CHECK(ReadAll(path) == "before\r\nan error\r\n");
	}

	// Many threads, more than the memory kept at once: no line is lost or split, and each thread's are in order.
	{
		const int kThreads = 6, kLines = 8000;
		LogWriter w;
		CHECK(w.Open(path));
		w.Start();
		std::vector<std::thread> threads;
		for (int t = 0; t < kThreads; t++) {
			threads.emplace_back([&w, t, kLines] {
				for (int i = 0; i < kLines; i++) Put(w, std::to_string(t) + " " + std::to_string(i) + " " + std::string(60, 'x') + "\n");
			});
		}
		for (std::thread &t : threads) t.join();
		w.Close();
		std::ifstream in(path);
		std::vector<int> next(kThreads);
		int wrong = 0, t, i;
		std::string rest;
		while (in >> t >> i >> rest) {
			if (t < 0 || t >= kThreads || next[t]++ != i || rest.size() != 60) wrong++;
		}
		CHECK(wrong == 0);
		for (const int n : next) CHECK(n == kLines);
	}
	DeleteFileA(path.c_str());
	return test::Summary("logwriter");
}
