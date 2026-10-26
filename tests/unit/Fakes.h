// Scripted stand-ins for the platform seams: an HTTP transport that answers from a script and
// records what was sent, a manual clock with timers, and a WebSocket factory whose sockets the test
// drives by hand.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitPlatform.h"
#include "Core/StarhermitText.h"

#include <deque>
#include <map>

class FFakeScheduler : public IStarhermitScheduler
{
public:
	double Now = 1000.0;
	/** Wall clock at Now == 1000; UtcNow moves with Now. */
	FDateTime BaseUtc = FDateTime(2026, 10, 26, 12, 0, 0);

	virtual double NowSeconds() const override { return Now; }
	virtual FDateTime UtcNow() const override { return FDateTime(BaseUtc.GetTicks() + static_cast<int64>((Now - 1000.0) * 1e7)); }

	virtual uint64 Schedule(double DelaySeconds, TFunction<void()> Callback) override
	{
		const uint64 Id = ++NextId;
		Timers[Id] = {Now + DelaySeconds, std::move(Callback)};
		LastDelay = DelaySeconds;
		return Id;
	}

	virtual void CancelTimer(uint64 Handle) override { Timers.erase(Handle); }

	/** Moves time forward, firing every timer that falls due, in order. */
	void Advance(double Seconds)
	{
		const double Target = Now + Seconds;
		while (true)
		{
			uint64 Due = 0;
			double When = Target + 1;
			for (const auto& Entry : Timers)
				if (Entry.second.first <= Target && Entry.second.first < When) { When = Entry.second.first; Due = Entry.first; }
			if (Due == 0) break;
			Now = When;
			auto Callback = std::move(Timers[Due].second);
			Timers.erase(Due);
			Callback();
		}
		Now = Target;
	}

	/** Fires every pending timer regardless of its time. */
	void RunAll()
	{
		for (int Guard = 0; Guard < 1000 && !Timers.empty(); ++Guard)
		{
			auto It = Timers.begin();
			for (auto I = Timers.begin(); I != Timers.end(); ++I)
				if (I->second.first < It->second.first) It = I;
			Now = std::max(Now, It->second.first);
			auto Callback = std::move(It->second.second);
			Timers.erase(It);
			Callback();
		}
	}

	size_t PendingTimers() const { return Timers.size(); }
	double LastDelay = 0;

private:
	uint64 NextId = 0;
	std::map<uint64, std::pair<double, TFunction<void()>>> Timers;
};

/** One canned answer. */
struct FFakeReply
{
	int32 Status = 200;
	FString Body;
	TArray<TPair<FString, FString>> Headers;
	bool bTransportFailure = false;
	bool bTimeout = false;

	static FFakeReply Json(int32 Status, const FString& Body) { FFakeReply R; R.Status = Status; R.Body = Body; R.Headers.Emplace(FString(TEXT("Content-Type")), FString(TEXT("application/json"))); return R; }
	static FFakeReply Empty(int32 Status) { FFakeReply R; R.Status = Status; return R; }
	static FFakeReply Failure() { FFakeReply R; R.Status = 0; R.bTransportFailure = true; return R; }
	FFakeReply& Header(const TCHAR* Name, const FString& Value) { Headers.Emplace(FString(Name), Value); return *this; }
};

class FFakeTransport : public IStarhermitHttpTransport
{
public:
	struct FCall : public IStarhermitHttpCall
	{
		bool bCancelled = false;
		virtual void Cancel() override { bCancelled = true; }
	};

	/** Answers the next request with this reply. */
	void Enqueue(const FFakeReply& Reply) { Script.push_back(Reply); }

	/** Answers every request whose path contains Fragment with Reply (checked before the script). */
	void Route(const FString& Fragment, const FFakeReply& Reply) { Routes.push_back({Fragment, Reply}); }

	/** When set, requests wait until Flush() instead of answering immediately. */
	bool bDeferred = false;

	virtual TSharedPtr<IStarhermitHttpCall> Send(const FStarhermitHttpRequest& Request, TFunction<void(const FStarhermitHttpResponse&)> OnComplete) override
	{
		Sent.Add(Request);
		auto Call = MakeShared<FCall>();
		Pending.push_back({Request, std::move(OnComplete), Call});
		if (!bDeferred) Flush();
		return Call;
	}

	void Flush()
	{
		while (!Pending.empty())
		{
			auto Item = std::move(Pending.front());
			Pending.pop_front();
			if (std::get<2>(Item)->bCancelled) continue;
			FFakeReply Reply;
			bool bRouted = false;
			for (const auto& Route : Routes)
				if (std::get<0>(Item).Url.Contains(Route.first, ESearchCase::CaseSensitive)) { Reply = Route.second; bRouted = true; break; }
			if (!bRouted)
			{
				if (Script.empty()) { Reply = FFakeReply::Json(599, TEXT("{\"error\":\"no scripted reply\"}")); }
				else { Reply = Script.front(); Script.pop_front(); }
			}
			FStarhermitHttpResponse Response;
			Response.Status = Reply.bTransportFailure || Reply.bTimeout ? 0 : Reply.Status;
			Response.bTimedOut = Reply.bTimeout;
			Response.TransportError = Reply.bTransportFailure ? FString(TEXT("connection reset")) : FString();
			Response.Headers = Reply.Headers;
			Response.Body = FStarhermitText::ToUtf8(Reply.Body);
			std::get<1>(Item)(Response);
		}
	}

	FString Header(int32 Index, const FString& Name) const
	{
		for (const auto& H : Sent[Index].Headers) if (H.Key.Equals(Name, ESearchCase::IgnoreCase)) return H.Value;
		return FString();
	}
	FString BodyText(int32 Index) const { return FStarhermitText::FromUtf8(Sent[Index].Body); }

	TArray<FStarhermitHttpRequest> Sent;
	std::deque<FFakeReply> Script;
	std::vector<std::pair<FString, FFakeReply>> Routes;
	std::deque<std::tuple<FStarhermitHttpRequest, TFunction<void(const FStarhermitHttpResponse&)>, TSharedRef<FCall>>> Pending;
};

class FFakeSocket : public IStarhermitWebSocket
{
public:
	FFakeSocket(FString InUrl, TArray<TPair<FString, FString>> InHeaders, FStarhermitWebSocketEvents InEvents)
		: Url(std::move(InUrl)), Headers(std::move(InHeaders)), Events(std::move(InEvents)) {}

	virtual void Connect() override { bConnectCalled = true; }
	virtual void SendText(const FString& Text) override { SentText.Add(Text); }
	virtual void SendBinary(const TArray<uint8>& Bytes) override { SentBinary.Add(Bytes); }
	virtual void Close(int32 Code, const FString& Reason) override { bClosed = true; CloseCode = Code; bConnected = false; }
	virtual bool IsConnected() const override { return bConnected; }

	// Test controls: play the server.
	void AcceptConnection() { bConnected = true; if (Events.OnConnected) Events.OnConnected(); }
	void FailConnection(const FString& Error) { if (Events.OnConnectionError) Events.OnConnectionError(Error); }
	void ServerClose(int32 Code, const FString& Reason = FString(), bool bClean = true) { bConnected = false; if (Events.OnClosed) Events.OnClosed(Code, Reason, bClean); }
	void ServerText(const FString& Text) { if (Events.OnText) Events.OnText(Text); }
	void ServerBinary(const TArray<uint8>& Bytes) { if (Events.OnBinary) Events.OnBinary(Bytes); }

	FString Url;
	TArray<TPair<FString, FString>> Headers;
	FStarhermitWebSocketEvents Events;
	TArray<FString> SentText;
	TArray<TArray<uint8>> SentBinary;
	bool bConnectCalled = false;
	bool bConnected = false;
	bool bClosed = false;
	int32 CloseCode = 0;
};

class FFakeSocketFactory : public IStarhermitWebSocketFactory
{
public:
	virtual TSharedRef<IStarhermitWebSocket> Create(const FString& Url, const TArray<TPair<FString, FString>>& Headers, FStarhermitWebSocketEvents Events) override
	{
		auto Socket = MakeShared<FFakeSocket>(Url, Headers, std::move(Events));
		Sockets.Add(Socket.ToSharedPtr());
		return Socket;
	}

	FFakeSocket& Last() { return *Sockets.Last(); }
	TArray<TSharedPtr<FFakeSocket>> Sockets;
};

class FCapturingLogger : public IStarhermitLogger
{
public:
	virtual void Log(EStarhermitLogLevel Level, const FString& Message) override { Lines.Add(Message); }
	bool Contains(const FString& Fragment) const
	{
		for (const FString& L : Lines) if (L.Contains(Fragment, ESearchCase::CaseSensitive)) return true;
		return false;
	}
	TArray<FString> Lines;
};

/** Builds an unsigned JWT with the given payload JSON (the SDK never verifies signatures). */
inline FString MakeJwt(const FString& PayloadJson)
{
	const TArray<uint8> Header = FStarhermitText::ToUtf8(TEXT("{\"alg\":\"none\"}"));
	const TArray<uint8> Payload = FStarhermitText::ToUtf8(PayloadJson);
	return FStarhermitText::Base64Encode(Header) + TEXT(".") + FStarhermitText::Base64Encode(Payload) + TEXT(".sig");
}
