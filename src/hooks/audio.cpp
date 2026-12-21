// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 THIONG
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#include <windows.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>

#include "hooks/audio.h"
#include "addr/media.h"
#include "addr/state.h"
#include "core/config.h"
#include "core/log.h"
#include "hooks/hookcount.h"
#include "hooks/soundlevels.h"

#include <atomic>

namespace {

std::atomic<bool> g_background{false}, g_cover{false};
// Calls to the player sounding now (hooks/alerts.h): the background mute lets them through.
std::atomic<int> g_alerting{0};

// Game sound types (CSoundManager +0xc of a channel): 2 and 8 ambient, 9 the spoken lines of the conversations.
const unsigned short kTypeAmbient = 2, kTypeAmbient2 = 8, kTypeConversation = 9, kTypeUi = 6;
// Config.ini [SoundChannels] gives the UI sounds (clicks, the notifications, the marks on the map) one channel: one sounding, the next
// finds none free and is not heard. kSoundTypeTable: 10 rows of 12 bytes (id at +0, the channels FindFreeChannel counts at +8).
const unsigned short kUiChannels = 4;
const int kSoundTypeRows = 10, kSoundTypeRowSize = 12, kSoundTypeChannels = 8;
const int kOptConversations = 7, kOptEffectsVolume = 10;

typedef void(__cdecl *ApplySoundOptions_t)(int *options);
typedef void(__fastcall *EnableType_t)(void *manager, void *edx, unsigned short type, int on);
typedef void(__fastcall *SetTypeVolume_t)(void *manager, void *edx, unsigned short type, unsigned short volume);
typedef void(__fastcall *UpdateChannelVolumes_t)(void *manager);
typedef char *(__fastcall *AllocChannels_t)(void *music, void *edx, unsigned type, unsigned short count);

ApplySoundOptions_t g_origApplySound = nullptr;
AllocChannels_t g_origAllocChannels = nullptr;
int g_effectsVolume = 50;
bool g_conversationsOn = true, g_optionsSeen = false;

void ApplyLevels()
{
	void *manager = *reinterpret_cast<void **>(addr::kSoundManager);
	if (!manager || !g_optionsSeen) return;
	const Config &c = GetConfig();
	const auto volume = reinterpret_cast<SetTypeVolume_t>(addr::kSoundSetTypeVolume);
	const unsigned short nature = static_cast<unsigned short>(SoundNatureVolume(c.natureVolume, g_effectsVolume));
	volume(manager, nullptr, kTypeAmbient, nature);
	volume(manager, nullptr, kTypeAmbient2, nature);
	// The game never applies its Conversations option nor a volume to them: they always played at full volume.
	reinterpret_cast<EnableType_t>(addr::kSoundEnableType)(manager, nullptr, kTypeConversation, g_conversationsOn ? 1 : 0);
	volume(manager, nullptr, kTypeConversation, static_cast<unsigned short>(SoundTypeVolume(c.conversationVolume, 50)));
	reinterpret_cast<UpdateChannelVolumes_t>(addr::kUpdateChannelVolumes)(manager);
}

void __cdecl HookApplySoundOptions(int *options)
{
	g_origApplySound(options);
	if (!options) return;
	g_effectsVolume = options[kOptEffectsVolume] & 0xffff;
	g_conversationsOn = options[kOptConversations] != 0;
	g_optionsSeen = true;
	ApplyLevels();
}

// The modern audio can play on a device that is not the default one: the session of the process is muted on all of them.
void ApplyMute()
{
	const bool mute = g_cover || (g_background && g_alerting.load() <= 0);
	HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	IMMDeviceEnumerator *enumerator = nullptr;
	IMMDeviceCollection *devices = nullptr;
	UINT count = 0, done = 0;
	if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
			reinterpret_cast<void **>(&enumerator))) &&
		SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)) && SUCCEEDED(devices->GetCount(&count))) {
		for (UINT i = 0; i < count; i++) {
			IMMDevice *device = nullptr;
			IAudioSessionManager *manager = nullptr;
			ISimpleAudioVolume *volume = nullptr;
			if (SUCCEEDED(devices->Item(i, &device)) &&
				SUCCEEDED(device->Activate(__uuidof(IAudioSessionManager), CLSCTX_ALL, nullptr, reinterpret_cast<void **>(&manager))) &&
				SUCCEEDED(manager->GetSimpleAudioVolume(nullptr, FALSE, &volume)) && SUCCEEDED(volume->SetMute(mute ? TRUE : FALSE, nullptr))) {
				done++;
			}
			if (volume) volume->Release();
			if (manager) manager->Release();
			if (device) device->Release();
		}
	}
	if (!done) LogW("audio", "sound: could not access the process audio session");
	if (devices) devices->Release();
	if (enumerator) enumerator->Release();
	if (SUCCEEDED(init)) {
		CoUninitialize();
	}
}

}

// CSoundManager's ctor reads each type's channels, writes them to its row and has DirectMusic make them.
char *__fastcall HookAllocChannels(void *music, void *edx, unsigned type, unsigned short count)
{
	if (static_cast<unsigned short>(type) == kTypeUi && count < kUiChannels) {
		char *row = reinterpret_cast<char *>(addr::kSoundTypeTable);
		for (int i = 0; i < kSoundTypeRows; i++, row += kSoundTypeRowSize) {
			if (*reinterpret_cast<unsigned short *>(row) != kTypeUi) continue;
			*reinterpret_cast<unsigned short *>(row + kSoundTypeChannels) = kUiChannels;
			LogI("audio", "UI sounds: %u channels instead of %u, so marks on the map made one after another are all heard", kUiChannels, count);
			count = kUiChannels;
			break;
		}
	}
	return g_origAllocChannels(music, edx, type, count);
}

void SoundLevelsApply()
{
	ApplyLevels();
}

void InstallSoundLevels(bool knownExe)
{
	if (!knownExe) return;
	if (!HookInstall(addr::kAllocSoundChannels, &HookAllocChannels, &g_origAllocChannels)) {
		LogE("audio", "could not hook AllocChannels: one UI sound at a time, as in the game");
	}
	if (HookInstall(addr::kApplySoundOptions, &HookApplySoundOptions, &g_origApplySound)) {
		LogD("audio", "nature sounds and conversations have their own volume");
	}
	else {
		LogE("audio", "could not hook ApplySoundOptions: nature sounds and conversations keep the game's volumes");
	}
}

void AudioSetBackgroundMute(bool mute)
{
	g_background = mute;
	ApplyMute();
}

void AudioAlertHold(bool on)
{
	const int before = on ? g_alerting.fetch_add(1) : g_alerting.fetch_sub(1);
	const int after = before + (on ? 1 : -1);
	// Only the first call and the last one change what is heard, and only while the background mute is on.
	if (g_background && ((on && before == 0) || (!on && after == 0))) ApplyMute();
}

void AudioSetCoverMute(bool mute)
{
	if (g_cover.exchange(mute) != mute) ApplyMute();
}
