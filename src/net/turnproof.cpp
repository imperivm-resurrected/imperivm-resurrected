// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Imperivm Resurrected contributors
// Part of Imperivm Resurrected. GPL-3.0-or-later license with an exception for Steamworks: see LICENSE and ADDITIONAL-PERMISSION.md.
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>

#include "net/turnsession.h"

#include <cstdint>
#include <memory>

namespace turns {
namespace {
struct PublicKey {
	BCRYPT_ECCKEY_BLOB header{BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32};
	Proof xy{};
};
static_assert(sizeof(PublicKey) == sizeof(BCRYPT_ECCKEY_BLOB) + 64);
}

// A fresh key for this match only. The public coordinates travel on the
// existing authenticated peer channel before anyone can submit a batch.
struct Session::Keys {
	BCRYPT_ALG_HANDLE ec = nullptr, sha = nullptr;
	BCRYPT_KEY_HANDLE local = nullptr;

	~Keys()
	{
		if (local) BCryptDestroyKey(local);
		if (ec) BCryptCloseAlgorithmProvider(ec, 0);
		if (sha) BCryptCloseAlgorithmProvider(sha, 0);
	}

	bool Digest(const Room &room, const Input &in, UCHAR (&hash)[32]) const
	{
		if (in.seat >= kSeats || in.packet.empty() || in.packet.size() > kMaxPacket) return false;
		// Native little-endian fields match the Windows x86 wire format.
		uint64_t fields[] = {room.lobby, room.match, room.roster[in.seat], in.seat, in.sequence, in.commands};
		BCRYPT_HASH_HANDLE h = nullptr;
		if (BCryptCreateHash(sha, &h, nullptr, 0, nullptr, 0, 0) != 0) return false;
		const bool ok = BCryptHashData(h, reinterpret_cast<PUCHAR>(fields), sizeof(fields), 0) == 0 &&
			BCryptHashData(h, reinterpret_cast<PUCHAR>(const_cast<char *>(in.packet.data())), static_cast<ULONG>(in.packet.size()), 0) == 0 &&
			BCryptFinishHash(h, hash, sizeof(hash), 0) == 0;
		BCryptDestroyHash(h);
		return ok;
	}
};

bool Session::CreateKey(Proof &publicKey)
{
	keys_ = std::make_shared<Keys>();
	PublicKey blob;
	ULONG bytes = 0;
	if (BCryptOpenAlgorithmProvider(&keys_->ec, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) != 0 ||
		BCryptOpenAlgorithmProvider(&keys_->sha, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0 ||
		BCryptGenerateKeyPair(keys_->ec, &keys_->local, 256, 0) != 0 || BCryptFinalizeKeyPair(keys_->local, 0) != 0 ||
		BCryptExportKey(keys_->local, nullptr, BCRYPT_ECCPUBLIC_BLOB, reinterpret_cast<PUCHAR>(&blob), sizeof(blob), &bytes, 0) != 0 ||
		bytes != sizeof(blob)) return false;
	publicKey = blob.xy;
	return true;
}

bool Session::Sign(Input &in) const
{
	UCHAR hash[32];
	ULONG bytes = 0;
	return keys_->Digest(room_, in, hash) &&
		BCryptSignHash(keys_->local, nullptr, hash, sizeof(hash), in.proof.data(), sizeof(in.proof), &bytes, 0) == 0 && bytes == sizeof(in.proof);
}

bool Session::Verify(const Input &in) const
{
	UCHAR hash[32];
	if (!keys_->Digest(room_, in, hash)) return false;
	PublicKey blob;
	blob.xy = publicKeys_[in.seat];
	BCRYPT_KEY_HANDLE key = nullptr;
	if (BCryptImportKeyPair(keys_->ec, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key, reinterpret_cast<PUCHAR>(&blob), sizeof(blob), 0) != 0) return false;
	const bool ok = BCryptVerifySignature(key, nullptr, hash, sizeof(hash), const_cast<PUCHAR>(in.proof.data()), sizeof(in.proof), 0) == 0;
	BCryptDestroyKey(key);
	return ok;
}
}
