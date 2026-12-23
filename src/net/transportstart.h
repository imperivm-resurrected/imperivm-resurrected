// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Liga Steam contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#pragma once
#include <cstdint>
#include <cstring>

namespace transportstart {

// The pause this computer asks for on its next turn, and whether to tell who asked.
struct PauseRequest {
	int32_t toggle = 0;
	int32_t notice = 0;
};

inline PauseRequest Request(const void *transport)
{
	PauseRequest request;
	memcpy(&request, static_cast<const char *>(transport) + 0x3f8, sizeof(request));
	return request;
}

// CNetTransport's constructor leaves the request as the memory had it.
inline void SetRequest(void *transport, const PauseRequest &request)
{
	memcpy(static_cast<char *>(transport) + 0x3f8, &request, sizeof(request));
}

// The game never reads what the others ask for in the first packet: a pause in it would stop only the computer that sent it, and the
// clocks would part. One asked for while loading waits for the second.
template <class Advance> void *AdvanceFirst(void *transport, Advance advance)
{
	const PauseRequest request = Request(transport);
	SetRequest(transport, {});
	void *result = advance(transport);
	if (request.toggle) SetRequest(transport, request);
	return result;
}

}
