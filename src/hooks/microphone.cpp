// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include "hooks/microphone.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/log.h"
#include "hooks/soundlevels.h"
#include "miniaudio.h"

namespace {
constexpr size_t kKept = kMicrophoneRate;
constexpr auto kRetry = std::chrono::seconds(2);

struct Mic {
	std::mutex contextMx;
	ma_context context;
	bool contextReady = false, contextTried = false;

	// What is asked for.
	std::mutex mx;
	std::condition_variable wake;
	bool on = false, started = false;
	std::string name;

	// The thread's.
	ma_device device;
	bool open = false, running = false, saidFailed = false;
	std::string openName;

	std::atomic<bool> stopping{false}, lost{false}, failed{false};

	std::mutex samplesMx;
	bool keep = false;
	std::vector<int16_t> samples;
};
// Never destroyed: its thread and the device's go on until the process ends.
Mic &g = *new Mic;

struct Devices {
	std::vector<std::string> names;
	std::vector<ma_device_id> ids;
};

bool ContextReady()
{
	if (!g.contextTried) {
		g.contextTried = true;
		g.contextReady = ma_context_init(nullptr, 0, nullptr, &g.context) == MA_SUCCESS;
		if (!g.contextReady) LogE("audio", "microphone: could not start miniaudio");
	}
	return g.contextReady;
}

Devices List()
{
	std::lock_guard<std::mutex> lock(g.contextMx);
	Devices list;
	ma_device_info *infos = nullptr;
	ma_uint32 count = 0;
	if (!ContextReady() || ma_context_get_devices(&g.context, nullptr, nullptr, &infos, &count) != MA_SUCCESS) return list;
	for (ma_uint32 i = 0; i < count; i++) {
		list.names.push_back(infos[i].name);
		list.ids.push_back(infos[i].id);
	}
	return list;
}

void Data(ma_device *, void *, const void *in, ma_uint32 frames)
{
	std::lock_guard<std::mutex> lock(g.samplesMx);
	if (!g.keep || !in) return;
	const int16_t *pcm = static_cast<const int16_t *>(in);
	g.samples.insert(g.samples.end(), pcm, pcm + frames);
	if (g.samples.size() > kKept) g.samples.erase(g.samples.begin(), g.samples.end() - kKept);
}

void Notification(const ma_device_notification *n)
{
	if (n->type != ma_device_notification_type_stopped || g.stopping) return;
	g.lost = true;
	g.wake.notify_one();
}

void Close()
{
	if (!g.open) return;
	g.stopping = true;
	ma_device_uninit(&g.device);
	g.stopping = false;
	g.open = g.running = false;
}

bool OpenAs(const ma_device_id *id)
{
	ma_device_config dc = ma_device_config_init(ma_device_type_capture);
	dc.capture.pDeviceID = id;
	dc.capture.format = ma_format_s16;
	dc.capture.channels = 1;
	dc.sampleRate = kMicrophoneRate;
	dc.periodSizeInMilliseconds = 10;
	dc.dataCallback = &Data;
	dc.notificationCallback = &Notification;
	g.lost = false;
	const ma_result made = ma_device_init(&g.context, &dc, &g.device);
	if (made == MA_SUCCESS) {
		g.open = true;
		const ma_result begun = ma_device_start(&g.device);
		g.running = begun == MA_SUCCESS;
		if (g.running) return true;
		Close();
		if (!g.saidFailed) LogW("audio", "microphone: it does not start (%s)", ma_result_description(begun));
	}
	else if (!g.saidFailed) LogW("audio", "microphone: it cannot be opened (%s)", ma_result_description(made));
	return false;
}

bool Open(const std::string &wanted)
{
	const Devices list = List();
	const int index = SoundPickDevice(list.names, wanted);
	g.openName = wanted;
	bool opened = false;
	if (!list.names.empty()) {
		if (index >= 0) opened = OpenAs(&list.ids[index]);
		if (!opened) opened = OpenAs(nullptr);
	}
	else if (!g.saidFailed) LogW("audio", "microphone: none is connected");
	if (opened) {
		char name[MA_MAX_DEVICE_NAME_LENGTH + 1] = {};
		ma_device_get_name(&g.device, ma_device_type_capture, name, sizeof(name), nullptr);
		LogI("audio", "microphone: recording with \"%s\" (asked for \"%s\", %u connected)", name, wanted.c_str(), static_cast<unsigned>(list.names.size()));
	}
	g.saidFailed = !opened;
	return opened;
}

void Work()
{
	std::unique_lock<std::mutex> lock(g.mx);
	for (;;) {
		const auto news = [] { return g.lost || g.on != g.running || (g.on && g.name != g.openName); };
		// One that failed is tried again every so often, or at once when another is chosen.
		if (g.failed && g.on && g.name == g.openName) g.wake.wait_for(lock, kRetry, [] { return !g.on || g.name != g.openName; });
		else g.wake.wait(lock, news);
		const bool on = g.on;
		const std::string name = g.name;
		lock.unlock();
		if (g.lost.exchange(false) || name != g.openName) Close();
		if (!on) {
			if (g.running) {
				g.stopping = true;
				ma_device_stop(&g.device);
				g.stopping = false;
				g.running = false;
			}
			g.failed = false;
		}
		else if (!g.running) {
			// Already open it is on in a moment, so no first word is lost.
			g.running = g.open && ma_device_start(&g.device) == MA_SUCCESS;
			if (!g.running) {
				Close();
				g.failed = !Open(name);
			}
			else g.failed = false;
		}
		lock.lock();
	}
}
}

std::vector<std::string> MicrophoneList() { return List().names; }

void MicrophoneSet(bool on, const std::string &name)
{
	std::lock_guard<std::mutex> lock(g.mx);
	const bool begins = on && !g.on;
	if (on == g.on && (!on || name == g.name)) return;
	{
		std::lock_guard<std::mutex> samples(g.samplesMx);
		if (begins) g.samples.clear();
		g.keep = on;
	}
	g.on = on;
	if (on) g.name = name;
	if (on && !g.started) {
		g.started = true;
		std::thread(Work).detach();
	}
	g.wake.notify_one();
}

size_t MicrophoneRead(int16_t *out, size_t cap)
{
	std::lock_guard<std::mutex> lock(g.samplesMx);
	const size_t n = std::min(cap, g.samples.size()) & ~static_cast<size_t>(1);
	std::copy_n(g.samples.begin(), n, out);
	g.samples.erase(g.samples.begin(), g.samples.begin() + n);
	return n;
}

bool MicrophoneFailed() { return g.failed; }
