// Copyright (c) 2026 Starhermit. MIT License.
#include "Voice/StarhermitVoiceCodec.h"

#include <cmath>

namespace
{
	constexpr int32 UlawBias = 0x84;
	constexpr int32 UlawClip = 32635;

	const int32 StepTable[89] = {
		7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80,
		88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544,
		598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749,
		3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635,
		13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

	const int32 IndexTable[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

	void AdpcmStep(int32& Predictor, int32& Index, int32 Code)
	{
		const int32 Step = StepTable[Index];
		int32 D = Step >> 3;
		if (Code & 4) D += Step;
		if (Code & 2) D += Step >> 1;
		if (Code & 1) D += Step >> 2;
		Predictor = FMath::Clamp((Code & 8) ? Predictor - D : Predictor + D, -32768, 32767);
		Index = FMath::Clamp(Index + IndexTable[Code], 0, 88);
	}

	int16 ReadInt16(const uint8* P) { return static_cast<int16>(static_cast<uint16>(P[0] | (P[1] << 8))); }

	void WriteInt16(uint8* P, int16 V)
	{
		P[0] = static_cast<uint8>(static_cast<uint16>(V) & 0xFF);
		P[1] = static_cast<uint8>(static_cast<uint16>(V) >> 8);
	}
}

int32 FStarhermitVoiceCodecs::PayloadBytes(EStarhermitVoiceCodec Codec)
{
	switch (Codec)
	{
	case EStarhermitVoiceCodec::Pcm16: return 640;
	case EStarhermitVoiceCodec::Ulaw16: return 320;
	case EStarhermitVoiceCodec::Adpcm16: return 4 + 160;
	case EStarhermitVoiceCodec::Adpcm8: return 4 + 80;
	}
	return 0;
}

int32 FStarhermitVoiceCodecs::PayloadBytes(uint8 Codec)
{
	return Codec < CodecCount ? PayloadBytes(static_cast<EStarhermitVoiceCodec>(Codec)) : 0;
}

uint8 FStarhermitVoiceCodecs::UlawEncode(int16 Sample)
{
	int32 S = Sample;
	int32 Sign = 0;
	if (S < 0)
	{
		Sign = 0x80;
		S = -S;
	}
	S = FMath::Min(S, UlawClip) + UlawBias;
	int32 Exponent = 7;
	for (int32 Mask = 0x4000; Exponent > 0 && (S & Mask) == 0; Mask >>= 1) --Exponent;
	const int32 Mantissa = (S >> (Exponent + 3)) & 0x0F;
	return static_cast<uint8>(~(Sign | (Exponent << 4) | Mantissa) & 0xFF);
}

int16 FStarhermitVoiceCodecs::UlawDecode(uint8 Value)
{
	const int32 U = ~Value & 0xFF;
	const int32 Exponent = (U >> 4) & 7;
	const int32 Mantissa = U & 0x0F;
	const int32 S = (((Mantissa << 3) + UlawBias) << Exponent) - UlawBias;
	return static_cast<int16>((U & 0x80) ? -S : S);
}

TArray<uint8> FStarhermitVoiceCodecs::AdpcmEncode(const int16* Samples, int32 Count, int32& Index)
{
	Index = FMath::Clamp(Index, 0, 88);
	TArray<uint8> Out;
	Out.SetNumZeroed(4 + (Count + 1) / 2);
	int32 Predictor = Count > 0 ? Samples[0] : 0;
	WriteInt16(Out.GetData(), static_cast<int16>(Predictor));
	Out[2] = static_cast<uint8>(Index);
	Out[3] = 0;
	for (int32 I = 0; I < Count; ++I)
	{
		int32 Diff = Samples[I] - Predictor;
		int32 Code = 0;
		if (Diff < 0)
		{
			Code = 8;
			Diff = -Diff;
		}
		int32 T = StepTable[Index];
		if (Diff >= T)
		{
			Code |= 4;
			Diff -= T;
		}
		T >>= 1;
		if (Diff >= T)
		{
			Code |= 2;
			Diff -= T;
		}
		T >>= 1;
		if (Diff >= T) Code |= 1;
		AdpcmStep(Predictor, Index, Code);
		if ((I & 1) == 0) Out[4 + I / 2] = static_cast<uint8>(Code);
		else Out[4 + I / 2] |= static_cast<uint8>(Code << 4);
	}
	return Out;
}

void FStarhermitVoiceCodecs::AdpcmDecode(const uint8* Block, int16* OutSamples, int32 Count)
{
	int32 Predictor = ReadInt16(Block);
	int32 Index = FMath::Clamp(static_cast<int32>(Block[2]), 0, 88);
	for (int32 I = 0; I < Count; ++I)
	{
		const uint8 B = Block[4 + I / 2];
		const int32 Code = (I & 1) ? (B >> 4) : (B & 0x0F);
		AdpcmStep(Predictor, Index, Code);
		OutSamples[I] = static_cast<int16>(Predictor);
	}
}

void FStarhermitVoiceCodecs::Downsample(const int16* Wide, int32 WideCount, int16* OutNarrow)
{
	for (int32 I = 0; I < WideCount / 2; ++I)
		OutNarrow[I] = static_cast<int16>((Wide[2 * I] + Wide[2 * I + 1]) >> 1);
}

void FStarhermitVoiceCodecs::Upsample(const int16* Narrow, int32 NarrowCount, int16* OutWide)
{
	for (int32 I = 0; I < NarrowCount; ++I)
	{
		OutWide[2 * I] = Narrow[I];
		OutWide[2 * I + 1] = I + 1 < NarrowCount ? static_cast<int16>((Narrow[I] + Narrow[I + 1]) >> 1) : Narrow[I];
	}
}

TArray<uint8> FStarhermitVoiceCodecs::Encode(EStarhermitVoiceCodec Codec, const int16* Samples320, int32& AdpcmIndex)
{
	TArray<uint8> Out;
	switch (Codec)
	{
	case EStarhermitVoiceCodec::Pcm16:
		Out.SetNumZeroed(640);
		for (int32 I = 0; I < FrameSamples; ++I) WriteInt16(Out.GetData() + 2 * I, Samples320[I]);
		return Out;
	case EStarhermitVoiceCodec::Ulaw16:
		Out.SetNumZeroed(FrameSamples);
		for (int32 I = 0; I < FrameSamples; ++I) Out[I] = UlawEncode(Samples320[I]);
		return Out;
	case EStarhermitVoiceCodec::Adpcm16:
		return AdpcmEncode(Samples320, FrameSamples, AdpcmIndex);
	case EStarhermitVoiceCodec::Adpcm8:
	{
		int16 Narrow[FrameSamples / 2];
		Downsample(Samples320, FrameSamples, Narrow);
		return AdpcmEncode(Narrow, FrameSamples / 2, AdpcmIndex);
	}
	}
	return Out;
}

bool FStarhermitVoiceCodecs::Decode(EStarhermitVoiceCodec Codec, const uint8* Payload, int32 PayloadSize, TArray<int16>& OutSamples320)
{
	if (PayloadSize != PayloadBytes(Codec)) return false;
	OutSamples320.SetNumZeroed(FrameSamples);
	int16* Out = OutSamples320.GetData();
	switch (Codec)
	{
	case EStarhermitVoiceCodec::Pcm16:
		for (int32 I = 0; I < FrameSamples; ++I) Out[I] = ReadInt16(Payload + 2 * I);
		return true;
	case EStarhermitVoiceCodec::Ulaw16:
		for (int32 I = 0; I < FrameSamples; ++I) Out[I] = UlawDecode(Payload[I]);
		return true;
	case EStarhermitVoiceCodec::Adpcm16:
		AdpcmDecode(Payload, Out, FrameSamples);
		return true;
	case EStarhermitVoiceCodec::Adpcm8:
	{
		int16 Narrow[FrameSamples / 2];
		AdpcmDecode(Payload, Narrow, FrameSamples / 2);
		Upsample(Narrow, FrameSamples / 2, Out);
		return true;
	}
	}
	return false;
}

void FStarhermitVoiceCodecs::WriteHeader(uint8* Destination, const FStarhermitVoiceFrameHeader& Header)
{
	Destination[0] = Version;
	Destination[1] = static_cast<uint8>(static_cast<uint8>(Header.Codec) | (Header.bMarker ? MarkerBit : 0));
	Destination[2] = static_cast<uint8>(Header.Sequence & 0xFF);
	Destination[3] = static_cast<uint8>(Header.Sequence >> 8);
}

TArray<uint8> FStarhermitVoiceCodecs::EncodeFrame(const FStarhermitVoiceFrameHeader& Header, const int16* Samples320, int32& AdpcmIndex)
{
	const TArray<uint8> Payload = Encode(Header.Codec, Samples320, AdpcmIndex);
	TArray<uint8> Frame;
	Frame.SetNumZeroed(HeaderBytes);
	WriteHeader(Frame.GetData(), Header);
	Frame.Append(Payload);
	return Frame;
}

bool FStarhermitVoiceCodecs::ParseFrame(const uint8* Frame, int32 FrameSize, FStarhermitVoiceFrameHeader& OutHeader, const uint8*& OutPayload, int32& OutPayloadSize)
{
	if (FrameSize < HeaderBytes || Frame[0] != Version) return false;
	const uint8 Codec = Frame[1] & 0x7F;
	const int32 Size = PayloadBytes(Codec);
	if (Size == 0 || FrameSize != HeaderBytes + Size) return false;
	if ((Codec == static_cast<uint8>(EStarhermitVoiceCodec::Adpcm16) || Codec == static_cast<uint8>(EStarhermitVoiceCodec::Adpcm8)) && Frame[HeaderBytes + 2] > 88)
		return false;
	OutHeader.Codec = static_cast<EStarhermitVoiceCodec>(Codec);
	OutHeader.bMarker = (Frame[1] & MarkerBit) != 0;
	OutHeader.Sequence = static_cast<uint16>(Frame[2] | (Frame[3] << 8));
	OutPayload = Frame + HeaderBytes;
	OutPayloadSize = Size;
	return true;
}

double FStarhermitVoiceCodecs::Rms(const int16* Samples, int32 Count)
{
	if (Count <= 0) return 0.0;
	double Sum = 0;
	for (int32 I = 0; I < Count; ++I)
	{
		const double V = Samples[I] / 32768.0;
		Sum += V * V;
	}
	return std::sqrt(Sum / Count);
}
