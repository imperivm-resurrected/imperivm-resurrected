// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "miniaudio.h"
#include "core/config.h"
#include "core/playeralert.h"
#include "hooks/dmshim.h"
#include "core/log.h"
#include "hooks/gamefiles.h"
#include "hooks/soundlevels.h"
#include "addr/media.h"

namespace {
const GUID kClsidLoader = {0xd2ac2892, 0xb39b, 0x11d1, {0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd}};
const GUID kClsidPerformance = {0xd2ac2881, 0xb39b, 0x11d1, {0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd}};
const GUID kGuidNotificationSegment = {0xd2ac2899, 0xb39b, 0x11d1, {0x87, 0x04, 0x00, 0x60, 0x08, 0x93, 0xb1, 0xbd}};

const DWORD kSegfSecondary = 0x80;
const DWORD kSegEnd = 1;

ma_engine g_engine;
// Set once, under g_deviceMx, when the engine is up; the playback calls and the interface tones read it without that lock.
std::atomic<bool> g_engineReady{false};
// The engine plays through a device of the mod's own, so the output can change without rebuilding the sounds.
ma_context g_context;
ma_device g_device;
bool g_contextReady = false, g_deviceReady = false;
std::mutex g_deviceMx;
std::string g_deviceName;
std::atomic<bool> g_deviceStopping{false}, g_deviceLost{false};
std::recursive_mutex g_mx;
HANDLE g_wakeDispatcher = nullptr;
HANDLE g_dispatcher = nullptr;
std::atomic<bool> g_quit{false};
DWORD g_t0 = 0;

DWORD NowMs() { return GetTickCount() - g_t0; }

struct FakePath;
struct FakeSegment;
struct FakeState;

struct Voice {
	ma_decoder dec;
	ma_sound snd;
	bool inited = false;
	std::atomic<bool> ended{false};
	std::atomic<bool> stopped{false};
	bool notified = false;
	bool primary = false;
};

#define FN(f) reinterpret_cast<void *>(&f)

struct ComObj {
	void **vtbl;
	LONG refs;
};

HRESULT __stdcall NotImpl(void *) { LogW("audio", "modern audio: call to an unimplemented COM method"); return E_NOTIMPL; }

void **MakeVtbl(int slots)
{
	void **v = new void *[slots];
	for (int i = 0; i < slots; i++) {
		v[i] = reinterpret_cast<void *>(&NotImpl);
	}
	return v;
}

struct FakeSegment : ComObj {
	std::shared_ptr<std::vector<char>> data;
	std::string name;
	DWORD repeats = 0;
	DWORD lengthMs = 1;
};

struct FakeState : ComObj {
	FakeSegment *seg = nullptr;
	FakePath *path = nullptr;
	Voice *voice = nullptr;
	DWORD startMs = 0;
};

struct FakeBuffer : ComObj {
	FakePath *owner;
};
struct FakePath : ComObj {
	ma_sound_group group;
	bool groupInited = false;
	DWORD type = 0;
	FakeBuffer buffer;
};

struct FakePerf : ComObj {
	HANDLE notify = nullptr;
	std::deque<BYTE *> queue;
};
struct FakeLoader : ComObj {};

FakePerf *g_perf = nullptr;
std::vector<FakeState *> g_active;

ULONG AddRefObj(ComObj *o) { return InterlockedIncrement(&o->refs); }

void OnSoundEnd(void *user, ma_sound *)
{
	static_cast<Voice *>(user)->ended = true;
	SetEvent(g_wakeDispatcher);
}

void StopVoice(Voice *v)
{
	if (v && v->inited && !v->stopped && !v->ended) {
		v->stopped = true;
		ma_sound_stop(&v->snd);
	}
}

void DestroyVoice(Voice *v)
{
	if (!v) return;
	if (v->inited) {
		ma_sound_uninit(&v->snd);
		ma_decoder_uninit(&v->dec);
	}
	delete v;
}

bool VoicePlaying(Voice *v)
{
	return v && v->inited && !v->ended && !v->stopped;
}

void **g_vtSegment = nullptr;

HRESULT __stdcall SegQI(FakeSegment *self, REFIID, void **out) { AddRefObj(self); *out = self; return S_OK; }
ULONG __stdcall SegAddRef(FakeSegment *self) { return AddRefObj(self); }
ULONG __stdcall SegRelease(FakeSegment *self)
{
	LONG r = InterlockedDecrement(&self->refs);
	if (r == 0) delete self;
	return r;
}
HRESULT __stdcall SegGetLength(FakeSegment *self, LONG *mt) { *mt = static_cast<LONG>(self->lengthMs); return S_OK; }
HRESULT __stdcall SegSetRepeats(FakeSegment *self, DWORD n) { self->repeats = n; return S_OK; }
HRESULT __stdcall SegGetStartPoint(FakeSegment *, LONG *mt) { *mt = 0; return S_OK; }
HRESULT __stdcall SegDownload(FakeSegment *, IUnknown *) { return S_OK; }
// DirectMusic falls silent once a segment's waves are unloaded. The game's StopChannel stops only a channel's first segment and unloads
// the others, which kept the ambient sounds of a match playing to their end in the main menu.
HRESULT __stdcall SegUnload(FakeSegment *self, IUnknown *)
{
	std::lock_guard<std::recursive_mutex> lock(g_mx);
	for (FakeState *s : g_active) {
		if (s->seg == self) StopVoice(s->voice);
	}
	return S_OK;
}

void **g_vtState = nullptr;

HRESULT __stdcall StQI(FakeState *self, REFIID, void **out) { AddRefObj(self); *out = self; return S_OK; }
ULONG __stdcall StAddRef(FakeState *self) { return AddRefObj(self); }
ULONG __stdcall StRelease(FakeState *self)
{
	LONG r = InterlockedDecrement(&self->refs);
	if (r == 0) {
		StopVoice(self->voice);
		DestroyVoice(self->voice);
		if (self->seg) SegRelease(self->seg);
		delete self;
	}
	return r;
}
HRESULT __stdcall StGetSegment(FakeState *self, FakeSegment **out)
{
	*out = self->seg;
	if (self->seg) AddRefObj(self->seg);
	return self->seg ? S_OK : E_FAIL;
}
HRESULT __stdcall StGetStartTime(FakeState *self, LONG *mt) { *mt = static_cast<LONG>(self->startMs); return S_OK; }

void **g_vtBuffer = nullptr;
ULONG __stdcall PathRelease(FakePath *self);

HRESULT __stdcall BufQI(FakeBuffer *self, REFIID, void **out) { AddRefObj(self->owner); *out = self; return S_OK; }
ULONG __stdcall BufAddRef(FakeBuffer *self) { return AddRefObj(self->owner); }
ULONG __stdcall BufRelease(FakeBuffer *self) { return PathRelease(self->owner); }
HRESULT __stdcall BufSetPan(FakeBuffer *self, LONG pan)
{
	if (pan > 10000) pan = 10000;
	if (pan < -10000) pan = -10000;
	float b = 0.0f;
	if (pan > 0) b = 1.0f - powf(10.0f, -pan / 2000.0f);
	if (pan < 0) b = -(1.0f - powf(10.0f, pan / 2000.0f));
	ma_sound_group_set_pan(&self->owner->group, b);
	return S_OK;
}

void **g_vtPath = nullptr;

HRESULT __stdcall PathQI(FakePath *self, REFIID, void **out) { AddRefObj(self); *out = self; return S_OK; }
ULONG __stdcall PathAddRef(FakePath *self) { return AddRefObj(self); }
ULONG __stdcall PathRelease(FakePath *self)
{
	LONG r = InterlockedDecrement(&self->refs);
	if (r == 0) {
		std::lock_guard<std::recursive_mutex> lock(g_mx);
		for (FakeState *s : g_active) {
			if (s->path == self) {
				StopVoice(s->voice);
				DestroyVoice(s->voice);
				s->voice = nullptr;
				s->path = nullptr;
			}
		}
		if (self->groupInited) ma_sound_group_uninit(&self->group);
		delete self;
	}
	return r;
}
HRESULT __stdcall PathGetObjectInPath(FakePath *self, DWORD, DWORD, DWORD, REFGUID, DWORD, REFGUID, void **out)
{
	AddRefObj(self);
	*out = &self->buffer;
	return S_OK;
}
HRESULT __stdcall PathSetVolume(FakePath *self, LONG mB, DWORD)
{
	if (mB > 2000) mB = 2000;
	if (mB < -9600) mB = -9600;
	ma_sound_group_set_volume(&self->group, powf(10.0f, mB / 2000.0f));
	return S_OK;
}

void **g_vtPerf = nullptr;

void StopAllVoices()
{
	std::lock_guard<std::recursive_mutex> lock(g_mx);
	for (FakeState *s : g_active) StopVoice(s->voice);
}

HRESULT __stdcall PerfFreePMsg(FakePerf *, BYTE *msg);

HRESULT __stdcall PerfQI(FakePerf *self, REFIID, void **out) { AddRefObj(self); *out = self; return S_OK; }
ULONG __stdcall PerfAddRef(FakePerf *self) { return AddRefObj(self); }
ULONG __stdcall PerfRelease(FakePerf *self)
{
	LONG r = InterlockedDecrement(&self->refs);
	if (r == 0) {
		StopAllVoices();
		std::lock_guard<std::recursive_mutex> lock(g_mx);
		for (BYTE *m : self->queue) {
			PerfFreePMsg(self, m);
		}
		self->queue.clear();
		g_perf = nullptr;
		delete self;
	}
	return r;
}

HRESULT __stdcall PerfStop(FakePerf *, FakeSegment *seg, FakeState *st, LONG, DWORD)
{
	std::lock_guard<std::recursive_mutex> lock(g_mx);
	if (!seg && !st) {
		StopAllVoices();
		return S_OK;
	}
	for (FakeState *s : g_active) {
		if ((st && s == st) || (!st && seg && s->seg == seg)) StopVoice(s->voice);
	}
	return S_OK;
}

HRESULT __stdcall PerfIsPlaying(FakePerf *, FakeSegment *seg, FakeState *st)
{
	std::lock_guard<std::recursive_mutex> lock(g_mx);
	if (st) return VoicePlaying(st->voice) ? S_OK : S_FALSE;
	for (FakeState *s : g_active) {
		if (s->seg == seg && VoicePlaying(s->voice)) return S_OK;
	}
	return S_FALSE;
}

HRESULT __stdcall PerfGetTime(FakePerf *, LONGLONG *rt, LONG *mt)
{
	if (rt) *rt = static_cast<LONGLONG>(NowMs()) * 10000;
	if (mt) *mt = static_cast<LONG>(NowMs());
	return S_OK;
}

HRESULT __stdcall PerfFreePMsg(FakePerf *, BYTE *msg)
{
	if (msg) {
		FakeState *st = *reinterpret_cast<FakeState **>(msg + 0x34);
		if (st) StRelease(st);
		delete[] msg;
	}
	return S_OK;
}

HRESULT __stdcall PerfSetNotificationHandle(FakePerf *self, HANDLE h, LONGLONG)
{
	self->notify = h;
	return S_OK;
}

HRESULT __stdcall PerfGetNotificationPMsg(FakePerf *self, BYTE **out)
{
	std::lock_guard<std::recursive_mutex> lock(g_mx);
	if (self->queue.empty()) {
		*out = nullptr;
		return S_FALSE;
	}
	*out = self->queue.front();
	self->queue.pop_front();
	return S_OK;
}

HRESULT __stdcall PerfAddNotificationType(FakePerf *, REFGUID) { return S_OK; }
HRESULT __stdcall PerfCloseDown(FakePerf *) { StopAllVoices(); return S_OK; }

void DeviceData(ma_device *, void *out, const void *, ma_uint32 frames)
{
	ma_engine_read_pcm_frames(&g_engine, out, frames, nullptr);
}

void DeviceNotification(const ma_device_notification *n)
{
	if (n->type != ma_device_notification_type_stopped || g_deviceStopping) return;
	g_deviceLost = true;
	if (g_wakeDispatcher) SetEvent(g_wakeDispatcher);
}

struct DeviceList {
	std::vector<std::string> names;
	std::vector<ma_device_id> ids;
};

DeviceList ListDevices()
{
	DeviceList list;
	ma_device_info *infos = nullptr;
	ma_uint32 count = 0;
	if (!g_contextReady || ma_context_get_devices(&g_context, &infos, &count, nullptr, nullptr) != MA_SUCCESS) return list;
	for (ma_uint32 i = 0; i < count; i++) {
		list.names.push_back(infos[i].name);
		list.ids.push_back(infos[i].id);
	}
	return list;
}

// With g_deviceMx held. An empty name, or one that is not connected, is the default device.
bool OpenDevice(const std::string &wanted)
{
	const DeviceList list = ListDevices();
	const int index = SoundPickDevice(list.names, wanted);
	if (!wanted.empty() && index < 0) LogW("audio", "modern audio: the output device \"%s\" is not connected, using the default one", wanted.c_str());
	for (int attempt = index; ; attempt = -1) {
		ma_device_config dc = ma_device_config_init(ma_device_type_playback);
		dc.playback.pDeviceID = attempt >= 0 ? &list.ids[attempt] : nullptr;
		dc.playback.format = ma_format_f32;
		dc.playback.channels = g_engineReady ? ma_engine_get_channels(&g_engine) : 0;
		dc.sampleRate = g_engineReady ? ma_engine_get_sample_rate(&g_engine) : 0;
		dc.dataCallback = &DeviceData;
		dc.notificationCallback = &DeviceNotification;
		dc.noPreSilencedOutputBuffer = MA_TRUE;
		dc.noClip = MA_TRUE;
		if (ma_device_init(&g_context, &dc, &g_device) == MA_SUCCESS) {
			g_deviceReady = true;
			g_deviceName = attempt >= 0 ? list.names[attempt] : std::string();
			LogI("audio", "modern audio: output to %s", attempt >= 0 ? list.names[attempt].c_str() : "the default device");
			return true;
		}
		if (attempt < 0) break;
		LogW("audio", "modern audio: could not open \"%s\", trying the default device", list.names[attempt].c_str());
	}
	g_deviceReady = false;
	g_deviceName.clear();
	LogE("audio", "modern audio: could not open an output device");
	return false;
}

// With g_deviceMx held.
void SwitchDevice(const std::string &wanted)
{
	if (g_deviceReady) {
		g_deviceStopping = true;
		ma_device_uninit(&g_device);
		g_deviceStopping = false;
		g_deviceReady = false;
	}
	if (OpenDevice(wanted) && ma_device_start(&g_device) != MA_SUCCESS) LogE("audio", "modern audio: the output device does not start");
}

void CheckLostDevice()
{
	if (!g_deviceLost.exchange(false)) return;
	std::lock_guard<std::mutex> lock(g_deviceMx);
	// The default device follows Windows by itself; a chosen one that goes away is replaced by the default one.
	if (!g_engineReady || g_deviceName.empty()) return;
	LogW("audio", "modern audio: \"%s\" stopped, switching to the default device", g_deviceName.c_str());
	SwitchDevice("");
}

HRESULT __stdcall PerfInitAudio(FakePerf *, void **, void **, HWND, DWORD, DWORD, DWORD, void *)
{
	std::lock_guard<std::mutex> lock(g_deviceMx);
	if (g_engineReady) return S_OK;
	if (!g_contextReady) {
		if (ma_context_init(nullptr, 0, nullptr, &g_context) != MA_SUCCESS) {
			LogE("audio", "modern audio: could not start miniaudio");
			return E_FAIL;
		}
		g_contextReady = true;
	}
	if (!OpenDevice(GetConfig().outputDevice)) return E_FAIL;
	ma_engine_config cfg = ma_engine_config_init();
	cfg.pDevice = &g_device;
	if (ma_engine_init(&cfg, &g_engine) != MA_SUCCESS) {
		LogE("audio", "modern audio: could not start miniaudio");
		g_deviceStopping = true;
		ma_device_uninit(&g_device);
		g_deviceStopping = false;
		g_deviceReady = false;
		return E_FAIL;
	}
	g_engineReady = true;
	ma_engine_set_volume(&g_engine, SoundMasterGain(GetConfig().masterVolume));
	LogI("audio", "modern audio: miniaudio ready (%u Hz, %u channels)", ma_engine_get_sample_rate(&g_engine),
		ma_engine_get_channels(&g_engine));
	return S_OK;
}

HRESULT __stdcall PerfCreateStandardAudioPath(FakePerf *, DWORD type, DWORD, BOOL, FakePath **out)
{
	if (!g_engineReady) return E_FAIL;
	auto *p = new FakePath();
	p->vtbl = g_vtPath;
	p->refs = 1;
	p->type = type;
	p->buffer.vtbl = g_vtBuffer;
	p->buffer.refs = 0;
	p->buffer.owner = p;
	if (ma_sound_group_init(&g_engine, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &p->group) != MA_SUCCESS) {
		delete p;
		return E_FAIL;
	}
	p->groupInited = true;
	ma_sound_group_set_pan_mode(&p->group, ma_pan_mode_balance);
	*out = p;
	return S_OK;
}

HRESULT __stdcall PerfPlaySegmentEx(FakePerf *, FakeSegment *seg, void *, void *, DWORD flags, LONGLONG,
	FakeState **outState, void *from, FakePath *path)
{
	if (!seg || !seg->data || !path || !g_engineReady) return E_FAIL;
	std::lock_guard<std::recursive_mutex> lock(g_mx);
	const bool primary = !(flags & kSegfSecondary);

	for (FakeState *s : g_active) {
		if ((from && s->path == from) || (primary && s->voice && s->voice->primary)) StopVoice(s->voice);
	}

	auto *v = new Voice();
	v->primary = primary;
	ma_decoder_config dc = ma_decoder_config_init(ma_format_f32, 0, 0);
	if (ma_decoder_init_memory(seg->data->data(), seg->data->size(), &dc, &v->dec) != MA_SUCCESS) {
		delete v;
		return E_FAIL;
	}
	if (ma_sound_init_from_data_source(&g_engine, &v->dec, MA_SOUND_FLAG_NO_SPATIALIZATION, &path->group,
			&v->snd) != MA_SUCCESS) {
		ma_decoder_uninit(&v->dec);
		delete v;
		return E_FAIL;
	}
	v->inited = true;
	ma_sound_set_looping(&v->snd, seg->repeats == 0xFFFFFFFF ? MA_TRUE : MA_FALSE);
	ma_sound_set_end_callback(&v->snd, &OnSoundEnd, v);

	auto *st = new FakeState();
	st->vtbl = g_vtState;
	st->refs = 2;
	st->seg = seg;
	AddRefObj(seg);
	st->path = path;
	st->voice = v;
	st->startMs = NowMs();
	g_active.push_back(st);
	ma_sound_start(&v->snd);
	*outState = st;
	return S_OK;
}

void **g_vtLoader = nullptr;

HRESULT __stdcall LdrQI(FakeLoader *self, REFIID, void **out) { AddRefObj(self); *out = self; return S_OK; }
ULONG __stdcall LdrAddRef(FakeLoader *self) { return AddRefObj(self); }
ULONG __stdcall LdrRelease(FakeLoader *self)
{
	LONG r = InterlockedDecrement(&self->refs);
	if (r == 0) delete self;
	return r;
}

HRESULT __stdcall LdrGetObject(FakeLoader *, BYTE *desc, REFIID, void **out)
{
	*out = nullptr;
	void *stream = *reinterpret_cast<void **>(desc + 0x34c);
	if (!stream) return E_FAIL;
	uintptr_t vt = *reinterpret_cast<uintptr_t *>(stream);
	const char *name = nullptr;
	unsigned mode = 0;
	if (vt == addr::kVtblOggStream) {
		name = static_cast<const char *>(stream) + 0xc;
		mode = 0x41;
	}
	else if (vt == addr::kVtblFileStream) {
		name = static_cast<const char *>(stream) + 0x8;
		mode = 0xc1;
	}
	if (!name) {
		LogW("audio", "modern audio: unknown stream (vtable %08x)", static_cast<unsigned>(vt));
		return E_FAIL;
	}
	auto data = std::make_shared<std::vector<char>>();
	if (!ReadGameFile(name, mode, *data) || data->empty()) {
		LogW("audio", "modern audio: could not read %s", name);
		return E_FAIL;
	}
	ma_decoder dec;
	ma_decoder_config dc = ma_decoder_config_init(ma_format_f32, 0, 0);
	if (ma_decoder_init_memory(data->data(), data->size(), &dc, &dec) != MA_SUCCESS) {
		LogW("audio", "modern audio: unsupported format in %s", name);
		return E_FAIL;
	}
	ma_uint64 frames = 0;
	ma_decoder_get_length_in_pcm_frames(&dec, &frames);
	DWORD lenMs = dec.outputSampleRate ? static_cast<DWORD>(frames * 1000 / dec.outputSampleRate) : 0;
	ma_decoder_uninit(&dec);

	auto *seg = new FakeSegment();
	seg->vtbl = g_vtSegment;
	seg->refs = 1;
	seg->data = data;
	seg->name = name;
	seg->lengthMs = lenMs ? lenMs : 1;
	*out = seg;
	return S_OK;
}
HRESULT __stdcall LdrReleaseObjectByUnknown(FakeLoader *, IUnknown *) { return S_OK; }

DWORD WINAPI DispatcherThread(LPVOID)
{
	while (!g_quit) {
		WaitForSingleObject(g_wakeDispatcher, 50);
		CheckLostDevice();
		std::lock_guard<std::recursive_mutex> lock(g_mx);
		bool signal = false;
		for (size_t i = 0; i < g_active.size();) {
			FakeState *s = g_active[i];
			Voice *v = s->voice;
			if (v && v->ended && !v->notified && g_perf) {
				v->notified = true;
				BYTE *msg = new BYTE[0x60]();
				AddRefObj(s);
				*reinterpret_cast<FakeState **>(msg + 0x34) = s;
				memcpy(msg + 0x38, &kGuidNotificationSegment, sizeof(GUID));
				*reinterpret_cast<DWORD *>(msg + 0x48) = kSegEnd;
				g_perf->queue.push_back(msg);
				signal = true;
			}
			bool done = !v || v->stopped || (v->ended && v->notified);
			if (done && s->refs == 1) {
				g_active.erase(g_active.begin() + i);
				StRelease(s);
				continue;
			}
			i++;
		}
		if (signal && g_perf && g_perf->notify) SetEvent(g_perf->notify);
	}
	return 0;
}

typedef HRESULT(WINAPI *CoCreateInstance_t)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);
CoCreateInstance_t g_origCoCreate = nullptr;

void BuildVtables()
{
	g_vtLoader = MakeVtbl(16);
	g_vtLoader[0] = FN(LdrQI); g_vtLoader[1] = FN(LdrAddRef); g_vtLoader[2] = FN(LdrRelease);
	g_vtLoader[0x0c / 4] = FN(LdrGetObject); g_vtLoader[0x34 / 4] = FN(LdrReleaseObjectByUnknown);

	g_vtPerf = MakeVtbl(64);
	g_vtPerf[0] = FN(PerfQI); g_vtPerf[1] = FN(PerfAddRef); g_vtPerf[2] = FN(PerfRelease);
	g_vtPerf[0x14 / 4] = FN(PerfStop); g_vtPerf[0x38 / 4] = FN(PerfIsPlaying); g_vtPerf[0x3c / 4] = FN(PerfGetTime);
	g_vtPerf[0x44 / 4] = FN(PerfFreePMsg); g_vtPerf[0x50 / 4] = FN(PerfSetNotificationHandle);
	g_vtPerf[0x54 / 4] = FN(PerfGetNotificationPMsg); g_vtPerf[0x58 / 4] = FN(PerfAddNotificationType);
	g_vtPerf[0x98 / 4] = FN(PerfCloseDown); g_vtPerf[0xb0 / 4] = FN(PerfInitAudio);
	g_vtPerf[0xb4 / 4] = FN(PerfPlaySegmentEx); g_vtPerf[0xc4 / 4] = FN(PerfCreateStandardAudioPath);

	g_vtSegment = MakeVtbl(40);
	g_vtSegment[0] = FN(SegQI); g_vtSegment[1] = FN(SegAddRef); g_vtSegment[2] = FN(SegRelease);
	g_vtSegment[0x0c / 4] = FN(SegGetLength); g_vtSegment[0x18 / 4] = FN(SegSetRepeats);
	g_vtSegment[0x58 / 4] = FN(SegGetStartPoint); g_vtSegment[0x74 / 4] = FN(SegDownload); g_vtSegment[0x78 / 4] = FN(SegUnload);

	g_vtState = MakeVtbl(12);
	g_vtState[0] = FN(StQI); g_vtState[1] = FN(StAddRef); g_vtState[2] = FN(StRelease);
	g_vtState[0x10 / 4] = FN(StGetSegment); g_vtState[0x14 / 4] = FN(StGetStartTime);

	g_vtPath = MakeVtbl(12);
	g_vtPath[0] = FN(PathQI); g_vtPath[1] = FN(PathAddRef); g_vtPath[2] = FN(PathRelease);
	g_vtPath[0x0c / 4] = FN(PathGetObjectInPath); g_vtPath[0x14 / 4] = FN(PathSetVolume);

	g_vtBuffer = MakeVtbl(24);
	g_vtBuffer[0] = FN(BufQI); g_vtBuffer[1] = FN(BufAddRef); g_vtBuffer[2] = FN(BufRelease);
	g_vtBuffer[0x40 / 4] = FN(BufSetPan);
}

bool g_shimEnabled = false;

bool CreateFake(REFCLSID clsid, LPVOID *out)
{
	if (!g_shimEnabled) return false;
	if (IsEqualGUID(clsid, kClsidLoader)) {
		auto *l = new FakeLoader();
		l->vtbl = g_vtLoader;
		l->refs = 1;
		*out = l;
		LogD("audio", "modern audio: DirectMusic Loader replaced");
		return true;
	}
	if (IsEqualGUID(clsid, kClsidPerformance)) {
		auto *p = new FakePerf();
		p->vtbl = g_vtPerf;
		p->refs = 1;
		g_perf = p;
		*out = p;
		if (!g_dispatcher) {
			g_t0 = GetTickCount();
			g_wakeDispatcher = CreateEventW(nullptr, FALSE, FALSE, nullptr);
			g_dispatcher = CreateThread(nullptr, 0, DispatcherThread, nullptr, 0, nullptr);
		}
		LogD("audio", "modern audio: DirectMusic Performance replaced");
		return true;
	}
	return false;
}

}

bool DmShimCreate(REFCLSID clsid, LPVOID *out)
{
	return CreateFake(clsid, out);
}

void InstallModernAudio(bool knownExe)
{
	if (!knownExe || !GetConfig().modernAudio) {
		LogD("audio", "original DirectMusic%s", knownExe ? "" : " (unknown executable)");
		return;
	}
	BuildVtables();
	g_shimEnabled = true;
	LogI("audio", "modern audio: enabled (miniaudio instead of DirectMusic)");
}

bool DmShimReady()
{
	std::lock_guard<std::mutex> lock(g_deviceMx);
	return g_engineReady;
}

void DmShimSetMasterVolume(int percent)
{
	std::lock_guard<std::mutex> lock(g_deviceMx);
	if (g_engineReady) ma_engine_set_volume(&g_engine, SoundMasterGain(percent));
}

std::vector<std::string> DmShimOutputDevices()
{
	std::lock_guard<std::mutex> lock(g_deviceMx);
	return ListDevices().names;
}

void DmShimSetOutputDevice(const std::string &name)
{
	std::lock_guard<std::mutex> lock(g_deviceMx);
	if (!g_engineReady || (g_deviceReady && name == g_deviceName)) return;
	SwitchDevice(name);
}

bool DmShimPausePath(void *path, bool pause)
{
	auto *p = static_cast<FakePath *>(path);
	if (!g_shimEnabled || !p || p->vtbl != g_vtPath || !p->groupInited) return false;
	if (pause) ma_sound_group_stop(&p->group);
	else ma_sound_group_start(&p->group);
	return true;
}

namespace {
struct UiTone {
	ma_audio_buffer buf;
	ma_sound snd;
	bool ready = false;
	// Its loudness before the alerts' volume.
	float volume = 1.0f;
};
constexpr int kUiTones = 9;
// The Roman horn that calls the player (core/playeralert.h); the tones before it are short synthesized beeps.
constexpr int kUiHorn = 8;
UiTone g_uiTones[kUiTones];
std::mutex g_uiMx;

}

void UiSoundPlay(int kind)
{
	if (kind < 0 || kind >= kUiTones || !GetConfig().onlineAlerts) return;
	std::lock_guard<std::mutex> lock(g_uiMx);
	if (!g_engineReady) return;
	UiTone &t = g_uiTones[kind];
	if (!t.ready) {
		static const struct {
			float freq[4];
			int notes;
			float noteSecs;
			float volume;
		} kSpec[kUiHorn] = {{{988.0f, 0, 0, 0}, 1, 0.10f, 0.45f}, {{784.0f, 1047.0f, 1319.0f, 0}, 3, 0.09f, 0.5f}, {{740.0f, 0, 0, 0}, 1, 0.10f, 0.4f},
			// A patron joins: a short fanfare, G C E G.
			{{784.0f, 1047.0f, 1319.0f, 1568.0f}, 4, 0.12f, 0.55f},
			// A ranked game won (C E G) or lost (G E flat), a new rank (C G C E, slower) and a rank lost (D A, low).
			{{523.0f, 659.0f, 784.0f, 0}, 3, 0.11f, 0.5f}, {{392.0f, 311.0f, 0, 0}, 2, 0.16f, 0.4f}, {{523.0f, 784.0f, 1047.0f, 1319.0f}, 4, 0.14f, 0.55f},
			{{294.0f, 220.0f, 0, 0}, 2, 0.22f, 0.45f}};
		const ma_uint32 rate = ma_engine_get_sample_rate(&g_engine);
		std::vector<float> data;
		ma_uint32 total = 0;
		float volume = 0.8f;
		if (kind == kUiHorn) {
			const std::vector<float> horn = PlayerAlertCornu(rate);
			total = static_cast<ma_uint32>(horn.size());
			data.resize(horn.size() * 2);
			for (size_t i = 0; i < horn.size(); i++) data[i * 2] = data[i * 2 + 1] = horn[i];
		}
		else {
			const auto &s = kSpec[kind];
			volume = s.volume;
			const ma_uint32 step = static_cast<ma_uint32>(rate * s.noteSecs), tail = static_cast<ma_uint32>(rate * 0.14f);
			total = step * (s.notes - 1) + step + tail;
			data.assign(static_cast<size_t>(total) * 2, 0.0f);
			const float twoPi = 6.2831853f;
			for (int n = 0; n < s.notes; n++) {
				for (ma_uint32 j = 0; j < step + tail && n * step + j < total; j++) {
					const float sec = j / static_cast<float>(rate);
					const float attack = j < rate / 250 ? j / (rate / 250.0f) : 1.0f;
					const float env = attack * expf(-sec * 16.0f);
					const float v = (sinf(twoPi * s.freq[n] * sec) + 0.3f * sinf(2 * twoPi * s.freq[n] * sec)) * env * 0.4f;
					data[static_cast<size_t>(n * step + j) * 2] += v;
					data[static_cast<size_t>(n * step + j) * 2 + 1] += v;
				}
			}
		}
		if (!total) return;
		ma_audio_buffer_config cfg = ma_audio_buffer_config_init(ma_format_f32, 2, total, data.data(), nullptr);
		if (ma_audio_buffer_init_copy(&cfg, &t.buf) != MA_SUCCESS) return;
		if (ma_sound_init_from_data_source(&g_engine, &t.buf, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &t.snd) != MA_SUCCESS) {
			ma_audio_buffer_uninit(&t.buf);
			return;
		}
		t.volume = volume;
		t.ready = true;
	}
	// The alerts' own volume (Options, Sound), heard at once while its slider is dragged.
	ma_sound_set_volume(&t.snd, t.volume * GetConfig().alertVolume / 100.0f);
	ma_sound_stop(&t.snd);
	ma_sound_seek_to_pcm_frame(&t.snd, 0);
	ma_sound_start(&t.snd);
}

namespace {
// The samples of the volumes of Options: sounds of the game's files, kept while the game runs.
struct Sample {
	std::vector<uint8_t> wav;
	ma_decoder dec;
	ma_sound snd;
	bool ready = false;
	DWORD started = 0;
};
constexpr int kSamples = 6;
Sample g_samples[kSamples];
}

void SoundSamplePlay(int key, const std::vector<uint8_t> &wav, float volume, int maxMs)
{
	if (key < 0 || key >= kSamples || wav.empty()) return;
	std::lock_guard<std::mutex> lock(g_uiMx);
	if (!g_engineReady) return;
	Sample &s = g_samples[key];
	if (!s.ready) {
		s.wav = wav;
		ma_decoder_config dc = ma_decoder_config_init(ma_format_f32, 0, 0);
		if (ma_decoder_init_memory(s.wav.data(), s.wav.size(), &dc, &s.dec) != MA_SUCCESS) {
			LogW("audio", "a sample of the options cannot be decoded");
			return;
		}
		if (ma_sound_init_from_data_source(&g_engine, &s.dec, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &s.snd) != MA_SUCCESS) {
			ma_decoder_uninit(&s.dec);
			return;
		}
		s.ready = true;
	}
	ma_sound_set_volume(&s.snd, std::clamp(volume, 0.0f, 1.0f));
	// While it sounds only its volume follows the slider; a short one starts again a moment after it ends.
	const DWORD now = GetTickCount();
	if (ma_sound_is_playing(&s.snd) || now - s.started < 160) return;
	s.started = now;
	ma_sound_seek_to_pcm_frame(&s.snd, 0);
	ma_sound_set_fade_in_milliseconds(&s.snd, 1, 1, 0);
	ma_sound_set_stop_time_in_milliseconds(&s.snd, ~static_cast<ma_uint64>(0));
	if (maxMs > 0) ma_sound_set_stop_time_with_fade_in_milliseconds(&s.snd, ma_engine_get_time_in_milliseconds(&g_engine) + maxMs, 300);
	ma_sound_start(&s.snd);
}

namespace {
struct Stream {
	ma_data_source_base base;
	ma_sound snd;
	unsigned rate = 0;
	void (*read)(void *, float *, unsigned) = nullptr;
	void *ctx = nullptr;
	bool ready = false;
};
Stream g_stream;

ma_result StreamRead(ma_data_source *src, void *out, ma_uint64 frames, ma_uint64 *done)
{
	const Stream *s = reinterpret_cast<Stream *>(src);
	if (out) s->read(s->ctx, static_cast<float *>(out), static_cast<unsigned>(frames));
	if (done) *done = frames;
	return MA_SUCCESS;
}

ma_result StreamFormat(ma_data_source *src, ma_format *format, ma_uint32 *channels, ma_uint32 *rate, ma_channel *map, size_t mapCap)
{
	if (format) *format = ma_format_f32;
	if (channels) *channels = 1;
	if (rate) *rate = reinterpret_cast<Stream *>(src)->rate;
	if (map) ma_channel_map_init_standard(ma_standard_channel_map_default, map, mapCap, 1);
	return MA_SUCCESS;
}

const ma_data_source_vtable kStreamCalls = {StreamRead, nullptr, StreamFormat, nullptr, nullptr, nullptr, 0};
}

bool SoundStreamStart(unsigned rate, void (*read)(void *ctx, float *out, unsigned frames), void *ctx)
{
	std::lock_guard<std::mutex> lock(g_uiMx);
	if (!g_engineReady || g_stream.ready) return g_stream.ready;
	g_stream.rate = rate;
	g_stream.read = read;
	g_stream.ctx = ctx;
	ma_data_source_config dc = ma_data_source_config_init();
	dc.vtable = &kStreamCalls;
	if (ma_data_source_init(&dc, &g_stream.base) != MA_SUCCESS) return false;
	if (ma_sound_init_from_data_source(&g_engine, &g_stream.base, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &g_stream.snd) != MA_SUCCESS) {
		ma_data_source_uninit(&g_stream.base);
		return false;
	}
	g_stream.ready = ma_sound_start(&g_stream.snd) == MA_SUCCESS;
	if (!g_stream.ready) {
		ma_sound_uninit(&g_stream.snd);
		ma_data_source_uninit(&g_stream.base);
	}
	return g_stream.ready;
}
