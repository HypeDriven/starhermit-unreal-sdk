// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"

/**
 * AES-256-GCM with a 96-bit nonce and 128-bit tag, in portable C++ so the voice UDP transport needs no
 * platform crypto library (consoles and mobile included). It encrypts a few hundred bytes fifty times a
 * second; it is not tuned for bulk data. Verified against the NIST GCM test vectors.
 */
class STARHERMIT_API FStarhermitAes256Gcm
{
public:
	explicit FStarhermitAes256Gcm(const uint8* Key32);

	void Seal(const uint8* Nonce12, const uint8* Aad, int32 AadSize, const uint8* Plaintext, int32 Size, uint8* OutCiphertext, uint8* OutTag16) const;

	/** False (and OutPlaintext untouched beyond Size) when the tag does not verify. */
	bool Open(const uint8* Nonce12, const uint8* Aad, int32 AadSize, const uint8* Ciphertext, int32 Size, const uint8* Tag16, uint8* OutPlaintext) const;

	/** One raw AES-256 block encryption (exposed for the test vectors). */
	void EncryptBlock(const uint8* In16, uint8* Out16) const;

private:
	void Ghash(const uint8* Aad, int32 AadSize, const uint8* Ciphertext, int32 Size, uint8* OutS16) const;
	void Ctr(const uint8* Nonce12, uint32 InitialCounter, const uint8* In, int32 Size, uint8* Out) const;

	uint8 RoundKeys[240];
	uint8 H[16];
};

/** The 64-counter sliding replay window both ends of a voice UDP session keep. */
class STARHERMIT_API FStarhermitReplayWindow
{
public:
	/** Whether Counter is new: never 0, not seen, not more than 63 behind the highest. */
	bool Check(uint64 Counter) const;
	/** Records Counter; true when it is a new highest. Call only after the datagram authenticated. */
	bool Accept(uint64 Counter);
	uint64 GetHighest() const { return Highest; }

private:
	uint64 Highest = 0;
	uint64 Seen = 0;
};

/** Datagram types and sizes of the voice UDP transport. */
struct STARHERMIT_API FStarhermitVoiceUdpDatagram
{
	static constexpr uint8 ClientAudio = 1;
	static constexpr uint8 ClientPing = 2;
	static constexpr uint8 RelayAudio = 3;
	static constexpr uint8 RelayPong = 4;
	static constexpr uint32 ClientToRelay = 1;
	static constexpr uint32 RelayToClient = 2;
	static constexpr int32 HeaderBytes = 17;
	static constexpr int32 TagBytes = 16;
	static constexpr int32 Overhead = HeaderBytes + TagBytes;
	static constexpr int32 MaxBytes = 1200;
	static constexpr int32 ConnectionIdBytes = 8;
	static constexpr int32 KeyBytes = 32;
	static constexpr int32 PingBytes = 8;

	/**
	 * [type][connection id: 8][counter: uint64 LE][ciphertext][tag: 16]; nonce = direction (uint32 LE) ||
	 * counter (uint64 LE); AAD = bytes 0..16.
	 */
	static TArray<uint8> Seal(const FStarhermitAes256Gcm& Aes, uint8 Type, const uint8* ConnectionId8, uint64 Counter, uint32 Direction, const uint8* Plaintext, int32 Size);
	static bool Open(const FStarhermitAes256Gcm& Aes, const uint8* Datagram, int32 Size, uint32 Direction, TArray<uint8>& OutPlaintext);
	static uint64 CounterOf(const uint8* Datagram);
};

/**
 * The client end of one voice UDP session, built from the voice.session event's udp block. It seals
 * what the client sends (audio frames, pings) and opens what the relay sends, in the order the spec
 * prescribes: length, type, connection id, replay window, then the tag - and only an authenticated
 * datagram moves the window.
 */
class STARHERMIT_API FStarhermitVoiceUdpSession
{
public:
	/** False when the base64 connection id or key has the wrong size. */
	static TSharedPtr<FStarhermitVoiceUdpSession> Create(const FString& ConnectionIdBase64, const FString& KeyBase64);

	TArray<uint8> SealAudio(const TArray<uint8>& Frame);
	TArray<uint8> SealPing(const uint8* Ping8);

	/** What an accepted relay datagram carried. */
	struct FOpened
	{
		uint8 Type = 0;
		TArray<uint8> Plaintext;
	};

	/** Opens a relay datagram; false for anything invalid, replayed or forged. */
	bool Open(const uint8* Datagram, int32 Size, FOpened& Out);

	const uint8* GetConnectionId() const { return ConnectionId; }

private:
	FStarhermitVoiceUdpSession(const uint8* InConnectionId, const uint8* InKey);

	uint8 ConnectionId[8];
	FStarhermitAes256Gcm Aes;
	uint64 TxCounter = 0;
	FStarhermitReplayWindow Replay;
};
