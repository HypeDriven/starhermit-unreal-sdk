// Copyright (c) 2026 Starhermit. MIT License.
#include "Voice/StarhermitVoiceUdp.h"

#include "Core/StarhermitText.h"

#include <cstring>

namespace
{
	const uint8 SBox[256] = {
		0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
		0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
		0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
		0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
		0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
		0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
		0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
		0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
		0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
		0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
		0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
		0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
		0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
		0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
		0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
		0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16};

	uint8 Xtime(uint8 X) { return static_cast<uint8>((X << 1) ^ ((X & 0x80) ? 0x1b : 0x00)); }

	void PutU32Be(uint8* P, uint32 V)
	{
		P[0] = static_cast<uint8>(V >> 24);
		P[1] = static_cast<uint8>(V >> 16);
		P[2] = static_cast<uint8>(V >> 8);
		P[3] = static_cast<uint8>(V);
	}

	void PutU64Be(uint8* P, uint64 V)
	{
		for (int32 I = 7; I >= 0; --I)
		{
			P[I] = static_cast<uint8>(V & 0xFF);
			V >>= 8;
		}
	}

	void PutU64Le(uint8* P, uint64 V)
	{
		for (int32 I = 0; I < 8; ++I)
		{
			P[I] = static_cast<uint8>(V & 0xFF);
			V >>= 8;
		}
	}

	void PutU32Le(uint8* P, uint32 V)
	{
		for (int32 I = 0; I < 4; ++I)
		{
			P[I] = static_cast<uint8>(V & 0xFF);
			V >>= 8;
		}
	}

	/** X = X * Y in GF(2^128) with GCM's bit order. */
	void GfMultiply(uint8* X, const uint8* Y)
	{
		uint8 Z[16] = {0};
		uint8 V[16];
		std::memcpy(V, Y, 16);
		for (int32 I = 0; I < 128; ++I)
		{
			if (X[I / 8] & (0x80 >> (I % 8)))
				for (int32 K = 0; K < 16; ++K) Z[K] ^= V[K];
			const bool bLsb = (V[15] & 1) != 0;
			for (int32 K = 15; K > 0; --K) V[K] = static_cast<uint8>((V[K] >> 1) | ((V[K - 1] & 1) << 7));
			V[0] >>= 1;
			if (bLsb) V[0] ^= 0xE1;
		}
		std::memcpy(X, Z, 16);
	}
}

FStarhermitAes256Gcm::FStarhermitAes256Gcm(const uint8* Key32)
{
	// Key expansion for AES-256: 15 round keys of 16 bytes.
	std::memcpy(RoundKeys, Key32, 32);
	uint8 Rcon = 0x01;
	for (int32 I = 32; I < 240; I += 4)
	{
		uint8 T[4] = {RoundKeys[I - 4], RoundKeys[I - 3], RoundKeys[I - 2], RoundKeys[I - 1]};
		if (I % 32 == 0)
		{
			const uint8 First = T[0];
			T[0] = static_cast<uint8>(SBox[T[1]] ^ Rcon);
			T[1] = SBox[T[2]];
			T[2] = SBox[T[3]];
			T[3] = SBox[First];
			Rcon = Xtime(Rcon);
		}
		else if (I % 32 == 16)
		{
			for (int32 K = 0; K < 4; ++K) T[K] = SBox[T[K]];
		}
		for (int32 K = 0; K < 4; ++K) RoundKeys[I + K] = static_cast<uint8>(RoundKeys[I - 32 + K] ^ T[K]);
	}

	uint8 Zero[16] = {0};
	EncryptBlock(Zero, H);
}

void FStarhermitAes256Gcm::EncryptBlock(const uint8* In16, uint8* Out16) const
{
	uint8 S[16];
	for (int32 I = 0; I < 16; ++I) S[I] = static_cast<uint8>(In16[I] ^ RoundKeys[I]);
	for (int32 Round = 1; Round <= 14; ++Round)
	{
		// SubBytes and ShiftRows (state is column-major: S[col*4 + row]).
		uint8 T[16];
		for (int32 Col = 0; Col < 4; ++Col)
			for (int32 Row = 0; Row < 4; ++Row)
				T[Col * 4 + Row] = SBox[S[((Col + Row) % 4) * 4 + Row]];
		if (Round != 14)
		{
			for (int32 Col = 0; Col < 4; ++Col)
			{
				uint8* C = T + Col * 4;
				const uint8 A0 = C[0], A1 = C[1], A2 = C[2], A3 = C[3];
				const uint8 All = static_cast<uint8>(A0 ^ A1 ^ A2 ^ A3);
				C[0] = static_cast<uint8>(A0 ^ All ^ Xtime(static_cast<uint8>(A0 ^ A1)));
				C[1] = static_cast<uint8>(A1 ^ All ^ Xtime(static_cast<uint8>(A1 ^ A2)));
				C[2] = static_cast<uint8>(A2 ^ All ^ Xtime(static_cast<uint8>(A2 ^ A3)));
				C[3] = static_cast<uint8>(A3 ^ All ^ Xtime(static_cast<uint8>(A3 ^ A0)));
			}
		}
		for (int32 I = 0; I < 16; ++I) S[I] = static_cast<uint8>(T[I] ^ RoundKeys[Round * 16 + I]);
	}
	std::memcpy(Out16, S, 16);
}

void FStarhermitAes256Gcm::Ctr(const uint8* Nonce12, uint32 InitialCounter, const uint8* In, int32 Size, uint8* Out) const
{
	uint8 Counter[16];
	std::memcpy(Counter, Nonce12, 12);
	uint32 Value = InitialCounter;
	for (int32 Offset = 0; Offset < Size; Offset += 16)
	{
		PutU32Be(Counter + 12, Value++);
		uint8 Stream[16];
		EncryptBlock(Counter, Stream);
		const int32 N = FMath::Min(16, Size - Offset);
		for (int32 I = 0; I < N; ++I) Out[Offset + I] = static_cast<uint8>(In[Offset + I] ^ Stream[I]);
	}
}

void FStarhermitAes256Gcm::Ghash(const uint8* Aad, int32 AadSize, const uint8* Ciphertext, int32 Size, uint8* OutS16) const
{
	uint8 X[16] = {0};
	auto Absorb = [&](const uint8* Data, int32 Count)
	{
		for (int32 Offset = 0; Offset < Count; Offset += 16)
		{
			const int32 N = FMath::Min(16, Count - Offset);
			for (int32 I = 0; I < N; ++I) X[I] ^= Data[Offset + I];
			GfMultiply(X, H);
		}
	};
	Absorb(Aad, AadSize);
	Absorb(Ciphertext, Size);
	uint8 Lengths[16];
	PutU64Be(Lengths, static_cast<uint64>(AadSize) * 8);
	PutU64Be(Lengths + 8, static_cast<uint64>(Size) * 8);
	for (int32 I = 0; I < 16; ++I) X[I] ^= Lengths[I];
	GfMultiply(X, H);
	std::memcpy(OutS16, X, 16);
}

void FStarhermitAes256Gcm::Seal(const uint8* Nonce12, const uint8* Aad, int32 AadSize, const uint8* Plaintext, int32 Size, uint8* OutCiphertext, uint8* OutTag16) const
{
	Ctr(Nonce12, 2, Plaintext, Size, OutCiphertext);
	uint8 S[16];
	Ghash(Aad, AadSize, OutCiphertext, Size, S);
	uint8 J0[16];
	std::memcpy(J0, Nonce12, 12);
	PutU32Be(J0 + 12, 1);
	uint8 Mask[16];
	EncryptBlock(J0, Mask);
	for (int32 I = 0; I < 16; ++I) OutTag16[I] = static_cast<uint8>(S[I] ^ Mask[I]);
}

bool FStarhermitAes256Gcm::Open(const uint8* Nonce12, const uint8* Aad, int32 AadSize, const uint8* Ciphertext, int32 Size, const uint8* Tag16, uint8* OutPlaintext) const
{
	uint8 S[16];
	Ghash(Aad, AadSize, Ciphertext, Size, S);
	uint8 J0[16];
	std::memcpy(J0, Nonce12, 12);
	PutU32Be(J0 + 12, 1);
	uint8 Mask[16];
	EncryptBlock(J0, Mask);
	// Constant-time comparison: how many tag bytes matched must not leak.
	uint8 Difference = 0;
	for (int32 I = 0; I < 16; ++I) Difference |= static_cast<uint8>((S[I] ^ Mask[I]) ^ Tag16[I]);
	if (Difference != 0) return false;
	Ctr(Nonce12, 2, Ciphertext, Size, OutPlaintext);
	return true;
}

// -----------------------------------------------------------------------------------------------

bool FStarhermitReplayWindow::Check(uint64 Counter) const
{
	if (Counter == 0) return false;
	if (Counter > Highest) return true;
	const uint64 Behind = Highest - Counter;
	return Behind < 64 && (Seen & (1ULL << Behind)) == 0;
}

bool FStarhermitReplayWindow::Accept(uint64 Counter)
{
	if (Counter > Highest)
	{
		const uint64 Shift = Counter - Highest;
		Seen = Shift >= 64 ? 1ULL : ((Seen << Shift) | 1ULL);
		Highest = Counter;
		return true;
	}
	Seen |= 1ULL << (Highest - Counter);
	return false;
}

// -----------------------------------------------------------------------------------------------

TArray<uint8> FStarhermitVoiceUdpDatagram::Seal(const FStarhermitAes256Gcm& Aes, uint8 Type, const uint8* ConnectionId8, uint64 Counter, uint32 Direction, const uint8* Plaintext, int32 Size)
{
	TArray<uint8> Datagram;
	Datagram.SetNumZeroed(Overhead + Size);
	uint8* D = Datagram.GetData();
	D[0] = Type;
	std::memcpy(D + 1, ConnectionId8, ConnectionIdBytes);
	PutU64Le(D + 9, Counter);
	uint8 Nonce[12];
	PutU32Le(Nonce, Direction);
	PutU64Le(Nonce + 4, Counter);
	Aes.Seal(Nonce, D, HeaderBytes, Plaintext, Size, D + HeaderBytes, D + HeaderBytes + Size);
	return Datagram;
}

bool FStarhermitVoiceUdpDatagram::Open(const FStarhermitAes256Gcm& Aes, const uint8* Datagram, int32 Size, uint32 Direction, TArray<uint8>& OutPlaintext)
{
	const int32 Length = Size - Overhead;
	if (Length < 0) return false;
	uint8 Nonce[12];
	PutU32Le(Nonce, Direction);
	std::memcpy(Nonce + 4, Datagram + 9, 8);
	OutPlaintext.SetNumZeroed(Length);
	if (!Aes.Open(Nonce, Datagram, HeaderBytes, Datagram + HeaderBytes, Length, Datagram + HeaderBytes + Length, OutPlaintext.GetData()))
	{
		OutPlaintext.Reset();
		return false;
	}
	return true;
}

uint64 FStarhermitVoiceUdpDatagram::CounterOf(const uint8* Datagram)
{
	uint64 V = 0;
	for (int32 I = 7; I >= 0; --I) V = (V << 8) | Datagram[9 + I];
	return V;
}

// -----------------------------------------------------------------------------------------------

TSharedPtr<FStarhermitVoiceUdpSession> FStarhermitVoiceUdpSession::Create(const FString& ConnectionIdBase64, const FString& KeyBase64)
{
	TArray<uint8> Id, Key;
	if (!FStarhermitText::Base64Decode(ConnectionIdBase64, Id) || Id.Num() != FStarhermitVoiceUdpDatagram::ConnectionIdBytes) return nullptr;
	if (!FStarhermitText::Base64Decode(KeyBase64, Key) || Key.Num() != FStarhermitVoiceUdpDatagram::KeyBytes) return nullptr;
	return MakeShareable(new FStarhermitVoiceUdpSession(Id.GetData(), Key.GetData()));
}

FStarhermitVoiceUdpSession::FStarhermitVoiceUdpSession(const uint8* InConnectionId, const uint8* InKey)
	: Aes(InKey)
{
	std::memcpy(ConnectionId, InConnectionId, 8);
}

TArray<uint8> FStarhermitVoiceUdpSession::SealAudio(const TArray<uint8>& Frame)
{
	return FStarhermitVoiceUdpDatagram::Seal(Aes, FStarhermitVoiceUdpDatagram::ClientAudio, ConnectionId, ++TxCounter, FStarhermitVoiceUdpDatagram::ClientToRelay, Frame.GetData(), Frame.Num());
}

TArray<uint8> FStarhermitVoiceUdpSession::SealPing(const uint8* Ping8)
{
	return FStarhermitVoiceUdpDatagram::Seal(Aes, FStarhermitVoiceUdpDatagram::ClientPing, ConnectionId, ++TxCounter, FStarhermitVoiceUdpDatagram::ClientToRelay, Ping8, FStarhermitVoiceUdpDatagram::PingBytes);
}

bool FStarhermitVoiceUdpSession::Open(const uint8* Datagram, int32 Size, FOpened& Out)
{
	// The order is the spec's: length, type, connection id, replay window, then the tag. Only a
	// datagram that passes all of them is acted on and moves the window.
	if (Size < FStarhermitVoiceUdpDatagram::Overhead || Size > FStarhermitVoiceUdpDatagram::MaxBytes) return false;
	const uint8 Type = Datagram[0];
	if (Type != FStarhermitVoiceUdpDatagram::RelayAudio && Type != FStarhermitVoiceUdpDatagram::RelayPong) return false;
	if (std::memcmp(Datagram + 1, ConnectionId, 8) != 0) return false;
	const uint64 Counter = FStarhermitVoiceUdpDatagram::CounterOf(Datagram);
	if (!Replay.Check(Counter)) return false;
	TArray<uint8> Plain;
	if (!FStarhermitVoiceUdpDatagram::Open(Aes, Datagram, Size, FStarhermitVoiceUdpDatagram::RelayToClient, Plain)) return false;
	Replay.Accept(Counter);
	Out.Type = Type;
	Out.Plaintext = MoveTemp(Plain);
	return true;
}
