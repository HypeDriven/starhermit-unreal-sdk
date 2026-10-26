// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"

/**
 * Voice protocol v2 codecs (spec/voice-protocol.html). A higher number is always fewer bytes.
 * Every frame is 20 ms of mono audio; the wire layout and every codec are pinned by the spec's test
 * vectors, which the unit tests check bit for bit.
 */
enum class EStarhermitVoiceCodec : uint8
{
	/** 320 s16le samples at 16 kHz: 640 bytes, 256 kbps. The v1 bridge's codec. */
	Pcm16 = 0,
	/** 320 G.711 mu-law bytes at 16 kHz: 320 bytes, 128 kbps. */
	Ulaw16 = 1,
	/** IMA ADPCM, 320 samples at 16 kHz: 164 bytes, 66 kbps. */
	Adpcm16 = 2,
	/** IMA ADPCM, 160 samples at 8 kHz (resampled around the codec): 84 bytes, 34 kbps. */
	Adpcm8 = 3
};

/** The 4-byte v2 frame header: version, codec with the talk-spurt marker bit, sequence. */
struct STARHERMIT_API FStarhermitVoiceFrameHeader
{
	EStarhermitVoiceCodec Codec = EStarhermitVoiceCodec::Pcm16;
	/** First frame of a talk spurt. */
	bool bMarker = false;
	/** +1 per frame the sender sends (wraps at 65536); a gap is a lost frame. */
	uint16 Sequence = 0;
};

struct STARHERMIT_API FStarhermitVoiceCodecs
{
	static constexpr uint8 Version = 2;
	static constexpr int32 HeaderBytes = 4;
	static constexpr int32 FrameSamples = 320;
	static constexpr int32 SampleRate = 16000;
	static constexpr int32 FrameMilliseconds = 20;
	static constexpr int32 CodecCount = 4;
	static constexpr uint8 MarkerBit = 0x80;

	/** Payload size of one frame in Codec; 0 for an unknown codec. */
	static int32 PayloadBytes(EStarhermitVoiceCodec Codec);
	static int32 PayloadBytes(uint8 Codec);

	/**
	 * Encodes one 320-sample frame. AdpcmIndex carries the IMA step index from the encoder's previous
	 * frame (0 for the first) and is updated; it is ignored by PCM and mu-law.
	 */
	static TArray<uint8> Encode(EStarhermitVoiceCodec Codec, const int16* Samples320, int32& AdpcmIndex);

	/** Decodes one payload to 320 samples at 16 kHz. False when the payload has the wrong size. */
	static bool Decode(EStarhermitVoiceCodec Codec, const uint8* Payload, int32 PayloadSize, TArray<int16>& OutSamples320);

	/** Writes a whole v2 frame: header plus encoded payload. */
	static TArray<uint8> EncodeFrame(const FStarhermitVoiceFrameHeader& Header, const int16* Samples320, int32& AdpcmIndex);

	/**
	 * Parses a v2 frame, validating version, codec, exact size and (for ADPCM) the step index, exactly as
	 * the relay does. OutPayload points into Frame.
	 */
	static bool ParseFrame(const uint8* Frame, int32 FrameSize, FStarhermitVoiceFrameHeader& OutHeader, const uint8*& OutPayload, int32& OutPayloadSize);

	static void WriteHeader(uint8* Destination, const FStarhermitVoiceFrameHeader& Header);

	static uint8 UlawEncode(int16 Sample);
	static int16 UlawDecode(uint8 Value);

	/** IMA ADPCM block: 4-byte header (predictor, step index, 0) then one nibble per sample, low first. */
	static TArray<uint8> AdpcmEncode(const int16* Samples, int32 Count, int32& Index);
	static void AdpcmDecode(const uint8* Block, int16* OutSamples, int32 Count);

	/** 16 kHz -> 8 kHz: y[i] = (x[2i] + x[2i+1]) >> 1. */
	static void Downsample(const int16* Wide, int32 WideCount, int16* OutNarrow);
	/** 8 kHz -> 16 kHz: y[2i] = x[i], y[2i+1] = (x[i] + x[i+1]) >> 1, the last sample repeated. */
	static void Upsample(const int16* Narrow, int32 NarrowCount, int16* OutWide);

	/** Root-mean-square level of a frame, 0..1. */
	static double Rms(const int16* Samples, int32 Count);
};
