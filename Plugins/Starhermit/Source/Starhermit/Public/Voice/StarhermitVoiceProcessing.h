// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Voice/StarhermitVoiceCodec.h"

/**
 * The client behaviour spec/voice-protocol.html expects ("not enforced by the relay, but what makes
 * the protocol work"). Each piece is a plain class driven by explicit timestamps, so it is unit-tested
 * deterministically and can be used with or without FStarhermitVoiceConnection.
 */

/**
 * Silence is not sent. A frame is speech when its RMS (0..1) is above max(0.01, 3 x noise floor), the
 * floor a slow average of quiet frames; speech holds for 300 ms after the last loud frame. The frame
 * before the onset is sent too, as the marked first frame, so words do not lose their start.
 */
class STARHERMIT_API FStarhermitVoiceActivityDetector
{
public:
	/** What to do with one captured 20 ms frame. */
	struct FDecision
	{
		/** Send this frame. */
		bool bSend = false;
		/** First frame of a talk spurt: set the header's marker bit. */
		bool bMarker = false;
		/** At an onset: send the previous (pre-roll) frame first, marked, then this one unmarked. */
		bool bSendPreRoll = false;
	};

	FDecision Process(const int16* Samples320);

	/** The frame kept as pre-roll (the last frame processed before this one). */
	const TArray<int16>& GetPreRoll() const { return PreRoll; }
	double GetNoiseFloor() const { return NoiseFloor; }
	bool IsSpeaking() const { return HangoverFrames > 0; }

	/** Frames of hold after the last loud one (300 ms). */
	static constexpr int32 HangoverFrameCount = 15;

private:
	double NoiseFloor = 0.0;
	bool bFloorPrimed = false;
	int32 HangoverFrames = 0;
	TArray<int16> PreRoll;
	TArray<int16> Current;
};

/**
 * Sender quality ladder over codecs 1..3 (codec 0 is the v1 bridge's), starting at 1. Steps down one at
 * once on congestion - a backed-up send queue, voice.uplink loss over 3%, or a ping round trip 200 ms
 * above its minimum - at most once per 2 s; steps up one after 10 s without congestion.
 */
class STARHERMIT_API FStarhermitVoiceQualityLadder
{
public:
	EStarhermitVoiceCodec GetCodec() const { return Codec; }

	/** A voice.uplink report. */
	void OnUplinkReport(int32 Received, int32 Lost, double NowSeconds);
	/** A ping round trip. */
	void OnRoundTrip(double RoundTripSeconds, double NowSeconds);
	/** The outbound queue held more than 3 frames (60 ms). */
	void OnSendBacklog(double NowSeconds);
	/** Call every frame; steps up after a clean stretch. */
	void Tick(double NowSeconds);

	double GetMinRoundTrip() const { return MinRoundTrip; }

private:
	void Congested(double NowSeconds);

	EStarhermitVoiceCodec Codec = EStarhermitVoiceCodec::Ulaw16;
	double LastStepDown = -1e9;
	double LastCongestion = -1e9;
	double LastStepUp = -1e9;
	double MinRoundTrip = 1e9;
};

/**
 * The listener side of adaptation: every 5 s, loss or late frames over 5% raise the minimum codec the
 * relay may deliver (the receive message) by one; 15 s clean lowers it.
 */
class STARHERMIT_API FStarhermitVoiceReceiveMonitor
{
public:
	/** A frame arrived from Sender with this sequence. */
	void OnFrame(const FString& Sender, uint16 Sequence, double NowSeconds);
	/** A frame arrived too late to be played. */
	void OnLate(double NowSeconds);

	/** Returns true (and the new value) when the minimum codec should change. */
	bool Evaluate(double NowSeconds, int32& OutMinCodec);
	int32 GetMinCodec() const { return MinCodec; }

private:
	struct FSender
	{
		bool bHasLast = false;
		uint16 Last = 0;
	};

	TMap<FString, FSender> Senders;
	int32 Received = 0;
	int32 Lost = 0;
	int32 Late = 0;
	double WindowStart = -1;
	double CleanSince = -1;
	int32 MinCodec = 0;
};

/**
 * A per-sender jitter buffer with concealment. The target delay is clamp(40 + 3 J, 40, 200) ms, J the
 * RFC 3550 inter-arrival jitter. Playout starts once the target is buffered at a marked frame; a buffer
 * more than 60 ms over target drops a frame to catch up; a missing frame mid-spurt is concealed by
 * repeating the last one at 0.6, then 0.3, then silence.
 */
class STARHERMIT_API FStarhermitVoiceJitterBuffer
{
public:
	/** Adds a decoded frame. Returns false when it arrived too late to be played. */
	bool Push(uint16 Sequence, bool bMarker, const TArray<int16>& Samples320, double ArrivalSeconds);

	/**
	 * Takes the next 20 ms to play into OutSamples320. Returns false (and silence) while nothing is
	 * playing. Call once per 20 ms of output.
	 */
	bool Pull(TArray<int16>& OutSamples320);

	/** Current target delay in milliseconds. */
	double GetTargetMs() const;
	double GetJitterMs() const { return JitterMs; }
	int32 GetBufferedFrames() const { return Frames.Num(); }
	bool IsPlaying() const { return bPlaying; }

private:
	struct FFrame
	{
		uint16 Sequence = 0;
		bool bMarker = false;
		TArray<int16> Samples;
	};

	static int32 SeqDelta(uint16 A, uint16 B) { return static_cast<int16>(static_cast<uint16>(A - B)); }

	TArray<FFrame> Frames;
	bool bPlaying = false;
	bool bHasNext = false;
	uint16 NextSequence = 0;
	TArray<int16> LastPlayed;
	int32 Concealed = 0;
	double JitterMs = 0;
	bool bHasTransit = false;
	double LastTransitMs = 0;
};
