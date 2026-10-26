// Copyright (c) 2026 Starhermit. MIT License.
#include "Voice/StarhermitVoiceProcessing.h"

#include <cmath>

// -----------------------------------------------------------------------------------------------
// Voice activity
// -----------------------------------------------------------------------------------------------

FStarhermitVoiceActivityDetector::FDecision FStarhermitVoiceActivityDetector::Process(const int16* Samples320)
{
	PreRoll = MoveTemp(Current);
	Current = TArray<int16>(Samples320, FStarhermitVoiceCodecs::FrameSamples);

	const double Level = FStarhermitVoiceCodecs::Rms(Samples320, FStarhermitVoiceCodecs::FrameSamples);
	const double Threshold = FMath::Max(0.01, 3.0 * NoiseFloor);
	const bool bLoud = Level > Threshold;

	if (!bLoud)
	{
		// The floor follows quiet frames only, slowly, so speech never raises its own threshold.
		NoiseFloor = bFloorPrimed ? NoiseFloor * 0.95 + Level * 0.05 : Level;
		bFloorPrimed = true;
	}

	FDecision Decision;
	if (bLoud)
	{
		const bool bOnset = HangoverFrames == 0;
		HangoverFrames = HangoverFrameCount;
		Decision.bSend = true;
		if (bOnset)
		{
			Decision.bSendPreRoll = PreRoll.Num() == FStarhermitVoiceCodecs::FrameSamples;
			// The marker goes on the first frame sent: the pre-roll when there is one.
			Decision.bMarker = !Decision.bSendPreRoll;
		}
		return Decision;
	}

	if (HangoverFrames > 0)
	{
		--HangoverFrames;
		Decision.bSend = true;
	}
	return Decision;
}

// -----------------------------------------------------------------------------------------------
// Sender quality ladder
// -----------------------------------------------------------------------------------------------

void FStarhermitVoiceQualityLadder::Congested(double NowSeconds)
{
	LastCongestion = NowSeconds;
	if (NowSeconds - LastStepDown < 2.0) return;
	const uint8 Current = static_cast<uint8>(Codec);
	if (Current < 3)
	{
		Codec = static_cast<EStarhermitVoiceCodec>(Current + 1);
		LastStepDown = NowSeconds;
	}
}

void FStarhermitVoiceQualityLadder::OnUplinkReport(int32 Received, int32 Lost, double NowSeconds)
{
	const int32 Total = Received + Lost;
	if (Total > 0 && static_cast<double>(Lost) / Total > 0.03) Congested(NowSeconds);
}

void FStarhermitVoiceQualityLadder::OnRoundTrip(double RoundTripSeconds, double NowSeconds)
{
	MinRoundTrip = FMath::Min(MinRoundTrip, RoundTripSeconds);
	if (RoundTripSeconds > MinRoundTrip + 0.2) Congested(NowSeconds);
}

void FStarhermitVoiceQualityLadder::OnSendBacklog(double NowSeconds)
{
	Congested(NowSeconds);
}

void FStarhermitVoiceQualityLadder::Tick(double NowSeconds)
{
	const uint8 Current = static_cast<uint8>(Codec);
	if (Current <= 1) return;
	const double CleanSince = FMath::Max(LastCongestion, LastStepUp);
	if (NowSeconds - CleanSince >= 10.0)
	{
		Codec = static_cast<EStarhermitVoiceCodec>(Current - 1);
		LastStepUp = NowSeconds;
	}
}

// -----------------------------------------------------------------------------------------------
// Receive monitor
// -----------------------------------------------------------------------------------------------

void FStarhermitVoiceReceiveMonitor::OnFrame(const FString& Sender, uint16 Sequence, double NowSeconds)
{
	if (WindowStart < 0) WindowStart = NowSeconds;
	if (CleanSince < 0) CleanSince = NowSeconds;
	FSender& State = Senders.FindOrAdd(Sender);
	if (State.bHasLast)
	{
		const int32 Gap = static_cast<int16>(static_cast<uint16>(Sequence - State.Last));
		// Silence is not sent, so a gap in sequence is a lost frame; large jumps are a new stream.
		if (Gap > 1 && Gap < 50) Lost += Gap - 1;
		if (Gap <= 0) return; // duplicate or reordered: not counted twice
	}
	State.bHasLast = true;
	State.Last = Sequence;
	++Received;
}

void FStarhermitVoiceReceiveMonitor::OnLate(double NowSeconds)
{
	if (WindowStart < 0) WindowStart = NowSeconds;
	++Late;
}

bool FStarhermitVoiceReceiveMonitor::Evaluate(double NowSeconds, int32& OutMinCodec)
{
	if (WindowStart < 0 || NowSeconds - WindowStart < 5.0) return false;
	const int32 Expected = Received + Lost;
	const double BadRatio = Expected > 0 ? static_cast<double>(Lost + Late) / Expected : 0.0;
	Received = Lost = Late = 0;
	WindowStart = NowSeconds;

	if (BadRatio > 0.05)
	{
		CleanSince = NowSeconds;
		if (MinCodec < 3)
		{
			++MinCodec;
			OutMinCodec = MinCodec;
			return true;
		}
		return false;
	}
	if (MinCodec > 0 && NowSeconds - CleanSince >= 15.0)
	{
		--MinCodec;
		CleanSince = NowSeconds;
		OutMinCodec = MinCodec;
		return true;
	}
	return false;
}

// -----------------------------------------------------------------------------------------------
// Jitter buffer
// -----------------------------------------------------------------------------------------------

double FStarhermitVoiceJitterBuffer::GetTargetMs() const
{
	return FMath::Clamp(40.0 + 3.0 * JitterMs, 40.0, 200.0);
}

bool FStarhermitVoiceJitterBuffer::Push(uint16 Sequence, bool bMarker, const TArray<int16>& Samples320, double ArrivalSeconds)
{
	// RFC 3550 interarrival jitter, in ms, against the sender's 20 ms clock.
	const double ArrivalMs = ArrivalSeconds * 1000.0;
	const double Transit = ArrivalMs - Sequence * 20.0;
	if (bHasTransit)
	{
		double D = Transit - LastTransitMs;
		// Sequence wrap (65536 * 20 ms) shows up as a huge step; ignore it.
		if (std::fabs(D) < 10000.0) JitterMs += (std::fabs(D) - JitterMs) / 16.0;
	}
	bHasTransit = true;
	LastTransitMs = Transit;

	if (bPlaying && bHasNext && SeqDelta(Sequence, NextSequence) < 0) return false; // already played past it

	for (const FFrame& Existing : Frames)
		if (Existing.Sequence == Sequence) return true;

	FFrame Frame;
	Frame.Sequence = Sequence;
	Frame.bMarker = bMarker;
	Frame.Samples = Samples320;
	int32 Insert = Frames.Num();
	while (Insert > 0 && SeqDelta(Frames[Insert - 1].Sequence, Sequence) > 0) --Insert;
	Frames.Insert(Frame, Insert);
	return true;
}

bool FStarhermitVoiceJitterBuffer::Pull(TArray<int16>& OutSamples320)
{
	OutSamples320.SetNumZeroed(FStarhermitVoiceCodecs::FrameSamples);
	const int32 TargetFrames = static_cast<int32>(std::ceil(GetTargetMs() / 20.0));

	if (!bPlaying)
	{
		// Start at a marked frame once the target is buffered.
		while (Frames.Num() > 0 && !Frames[0].bMarker && Frames.Num() > TargetFrames) Frames.RemoveAt(0);
		if (Frames.Num() == 0 || !Frames[0].bMarker || Frames.Num() < TargetFrames) return false;
		bPlaying = true;
		bHasNext = true;
		NextSequence = Frames[0].Sequence;
		Concealed = 0;
	}

	// More than 60 ms over target: drop one frame to catch up.
	if (Frames.Num() > TargetFrames + 3 && Frames.Num() > 1)
	{
		Frames.RemoveAt(0);
		NextSequence = Frames[0].Sequence;
	}

	if (Frames.Num() > 0 && Frames[0].Sequence == NextSequence)
	{
		LastPlayed = Frames[0].Samples;
		OutSamples320 = LastPlayed;
		Frames.RemoveAt(0);
		Concealed = 0;
		++NextSequence;
		return true;
	}

	// Missing mid-spurt: repeat the last frame at 0.6, then 0.3, then silence.
	++NextSequence;
	++Concealed;
	if (Concealed <= 2 && LastPlayed.Num() == FStarhermitVoiceCodecs::FrameSamples)
	{
		const double Gain = Concealed == 1 ? 0.6 : 0.3;
		for (int32 I = 0; I < FStarhermitVoiceCodecs::FrameSamples; ++I)
			OutSamples320[I] = static_cast<int16>(LastPlayed[I] * Gain);
		return true;
	}

	if (Frames.Num() == 0)
	{
		// The spurt ended: wait for the next marked frame.
		bPlaying = false;
		bHasNext = false;
		return false;
	}
	// A gap longer than concealment covers: resume at whatever arrived next.
	NextSequence = Frames[0].Sequence;
	return true;
}
