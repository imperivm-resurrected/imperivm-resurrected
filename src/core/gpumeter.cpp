// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "core/gpumeter.h"

#define NOMINMAX
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "core/log.h"

namespace perf {

namespace {
// The card's counters came with Windows 10 1709. Loaded by hand: the game must start without them.
struct Pdh {
	decltype(&PdhOpenQueryW) open = nullptr;
	decltype(&PdhAddEnglishCounterW) add = nullptr;
	decltype(&PdhCollectQueryData) collect = nullptr;
	decltype(&PdhGetFormattedCounterArrayW) read = nullptr;
	PDH_HQUERY query = nullptr;
	PDH_HCOUNTER engines = nullptr;
	bool ready = false;
};

template <class T> bool Load(HMODULE dll, const char *name, T &out)
{
	out = reinterpret_cast<T>(GetProcAddress(dll, name));
	return out != nullptr;
}

Pdh OpenPdh()
{
	Pdh p;
	const HMODULE dll = LoadLibraryExW(L"pdh.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (!dll || !Load(dll, "PdhOpenQueryW", p.open) || !Load(dll, "PdhAddEnglishCounterW", p.add) || !Load(dll, "PdhCollectQueryData", p.collect) ||
		!Load(dll, "PdhGetFormattedCounterArrayW", p.read)) {
		LogW("perf", "graphics card: its counters are not available (error %lu)", GetLastError());
		return p;
	}
	PDH_STATUS s = p.open(nullptr, 0, &p.query);
	if (s == ERROR_SUCCESS) s = p.add(p.query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &p.engines);
	if (s == ERROR_SUCCESS) s = p.collect(p.query);
	p.ready = s == ERROR_SUCCESS;
	if (!p.ready) LogW("perf", "graphics card: Windows does not say how busy it is (%08lx)", static_cast<unsigned long>(s));
	return p;
}
}

GpuUse GpuUseOf(const std::vector<GpuEngineUse> &engines, unsigned pid)
{
	struct Sum {
		double process = 0, total = 0;
	};
	std::map<std::wstring, Sum> sums;
	const std::wstring mine = L"pid_" + std::to_wstring(pid) + L"_";
	for (const GpuEngineUse &e : engines) {
		const size_t at = e.instance.find(L"luid_");
		if (at == std::wstring::npos) continue;
		Sum &sum = sums[e.instance.substr(at)];
		sum.total += e.percent;
		if (e.instance.compare(0, mine.size(), mine) == 0) sum.process += e.percent;
	}
	GpuUse use;
	if (sums.empty()) return use;
	double process = 0, total = 0;
	for (const auto &s : sums) {
		process = std::max(process, s.second.process);
		total = std::max(total, s.second.total);
	}
	use.process = static_cast<float>(std::min(process, 100.0));
	use.total = static_cast<float>(std::min(total, 100.0));
	return use;
}

GpuUse GpuMeterTake()
{
	static std::atomic<const Pdh *> opened{nullptr};
	static bool asked = false;
	static std::vector<uint64_t> buffer;
	if (!asked) {
		// Windows takes most of a second to find its counters the first time.
		asked = true;
		std::thread([] { opened = new Pdh(OpenPdh()); }).detach();
	}
	const Pdh *ready = opened;
	if (!ready || !ready->ready) return GpuUse();
	const Pdh &pdh = *ready;
	if (pdh.collect(pdh.query) != ERROR_SUCCESS) return GpuUse();
	DWORD bytes = static_cast<DWORD>(buffer.size() * sizeof(buffer[0])), count = 0;
	PDH_STATUS s = PDH_MORE_DATA;
	// The processes change between the size and the read: asked again with the new size.
	for (int i = 0; i < 3 && s == PDH_MORE_DATA; i++) {
		buffer.resize((bytes + sizeof(buffer[0]) - 1) / sizeof(buffer[0]));
		bytes = static_cast<DWORD>(buffer.size() * sizeof(buffer[0]));
		s = pdh.read(pdh.engines, PDH_FMT_DOUBLE, &bytes, &count, buffer.empty() ? nullptr : reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(buffer.data()));
	}
	if (s != ERROR_SUCCESS) return GpuUse();
	const auto *items = reinterpret_cast<const PDH_FMT_COUNTERVALUE_ITEM_W *>(buffer.data());
	std::vector<GpuEngineUse> engines;
	for (DWORD i = 0; i < count; i++) {
		if (items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA || items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA) {
			engines.push_back({items[i].szName, items[i].FmtValue.doubleValue});
		}
	}
	return GpuUseOf(engines, GetCurrentProcessId());
}

}
