#include "TestFramework.h"
#include "Fakes.h"

#include "Core/StarhermitRestClient.h"
#include "Sockets/StarhermitConnection.h"

namespace
{
	class FProbeConnection : public FStarhermitConnection
	{
	public:
		using FStarhermitConnection::FStarhermitConnection;
		EStarhermitCredential Credential = EStarhermitCredential::Account;
		FString Slug;
		TArray<FString> Received;
		int32 Opened = 0;
		int32 Reopened = 0;

		virtual FString GetPath() const override { return TEXT("probe"); }
		virtual EStarhermitCredential GetCredential() const override { return Credential; }
		virtual FString GetGameSlug() const override { return Slug; }
		virtual void BuildQuery(TArray<TPair<FString, FString>>& Query) const override { Query.Emplace(FString(TEXT("roomId")), FString(TEXT("r 1"))); }
		virtual void HandleText(const FString& Text) override { Received.Add(Text); }
		virtual void OnOpened(bool bReconnect) override { bReconnect ? ++Reopened : ++Opened; }
	};

	struct FSocketHarness
	{
		TSharedRef<FFakeTransport> Transport = MakeShared<FFakeTransport>();
		TSharedRef<FFakeScheduler> Scheduler = MakeShared<FFakeScheduler>();
		TSharedRef<FFakeSocketFactory> Sockets = MakeShared<FFakeSocketFactory>();
		TSharedPtr<FStarhermitSessionManager> Sessions;
		TSharedPtr<FStarhermitScopedCredentials> Credentials;
		TSharedPtr<FStarhermitRestClient> Rest;
		TSharedPtr<FProbeConnection> Connection;
		int32 Tickets = 0;

		FSocketHarness()
		{
			FStarhermitOptions Options;
			Options.ApiBaseUrl = TEXT("https://api.test/api/v1/");
			Options.Transport = Transport;
			Options.Scheduler = Scheduler;
			Options.MaxOutboundQueuedMessages = 2;
			Sessions = MakeShared<FStarhermitSessionManager>(MakeShared<FStarhermitMemoryTokenStore>(), Scheduler, 60.0).ToSharedPtr();
			Sessions->Set(FStarhermitSession(MakeJwt(TEXT("{\"sub\":\"u\",\"exp\":4102444800}")), TEXT("r")));
			Credentials = MakeShared<FStarhermitScopedCredentials>().ToSharedPtr();
			Rest = MakeShared<FStarhermitRestClient>(Options, Sessions.ToSharedRef(), Credentials.ToSharedRef()).ToSharedPtr();
			Connection = MakeShared<FProbeConnection>(Rest.ToSharedRef(), Sockets, TEXT("probe")).ToSharedPtr();
		}

		void TicketsWork()
		{
			Transport->Route(TEXT("connection-tickets"), FFakeReply::Json(200, TEXT("{\"ticket\":\"tkt\",\"expiresIn\":30}")));
		}
	};
}

TEST(Connection, HandshakePresentsAFreshTicketAndNoBearer)
{
	FSocketHarness H;
	H.TicketsWork();
	bool bConnected = false;
	H.Connection->Connect([&](const TStarhermitResult<FStarhermitNoContent>& R) { bConnected = R.IsOk(); });
	REQUIRE(H.Sockets->Sockets.Num() == 1);
	FFakeSocket& Socket = H.Sockets->Last();
	CHECK_EQ(Socket.Url, TEXT("wss://api.test/ws/v1/probe?roomId=r%201&ticket=tkt"));
	for (const auto& Header : Socket.Headers) CHECK(!Header.Key.Equals(TEXT("Authorization"), ESearchCase::IgnoreCase));
	CHECK(H.Connection->GetState() == EStarhermitConnectionState::Connecting);
	Socket.AcceptConnection();
	CHECK(bConnected);
	CHECK(H.Connection->IsConnected());
	CHECK_EQ(H.Connection->Opened, 1);
	CHECK(H.Transport->Header(0, TEXT("Authorization")).StartsWith(TEXT("Bearer ")));
}

TEST(Connection, TicketEndpointMissingFallsBackToToken)
{
	FSocketHarness H;
	H.Transport->Route(TEXT("connection-tickets"), FFakeReply::Json(404, TEXT("{}")));
	H.Connection->Connect();
	FFakeSocket& Socket = H.Sockets->Last();
	CHECK(Socket.Url.Contains(TEXT("access_token=ey"), ESearchCase::CaseSensitive));
	bool bHeader = false;
	for (const auto& Header : Socket.Headers) bHeader |= Header.Key.Equals(TEXT("Authorization"), ESearchCase::IgnoreCase);
	CHECK(bHeader);
}

TEST(Connection, OtherTicketRefusalFailsTheConnect)
{
	FSocketHarness H;
	H.Transport->Route(TEXT("connection-tickets"), FFakeReply::Json(429, TEXT("{\"error\":\"slow down\"}")));
	FStarhermitError Error;
	H.Connection->Connect([&](const TStarhermitResult<FStarhermitNoContent>& R) { if (R.IsError()) Error = R.GetError(); });
	H.Scheduler->RunAll();
	CHECK_EQ(Error.Status, 429);
	CHECK_EQ(H.Sockets->Sockets.Num(), 0);
	CHECK(H.Connection->GetState() == EStarhermitConnectionState::Faulted);
}

TEST(Connection, LaunchSocketBuysItsTicketWithTheLaunchToken)
{
	FSocketHarness H;
	H.TicketsWork();
	H.Connection->Credential = EStarhermitCredential::Launch;
	H.Connection->Slug = TEXT("chess");
	FStarhermitScopedToken Launch;
	Launch.Token = TEXT("launch-xyz");
	H.Credentials->SetLaunchToken(TEXT("chess"), Launch);
	H.Connection->Connect();
	CHECK_EQ(H.Transport->Header(0, TEXT("Authorization")), TEXT("Bearer launch-xyz"));
}

TEST(Connection, ServerSocketUsesTokenWithoutTicket)
{
	FSocketHarness H;
	H.Connection->Credential = EStarhermitCredential::Server;
	FStarhermitScopedToken Server;
	Server.Token = TEXT("srv");
	H.Credentials->SetServerToken(TEXT("chess"), Server);
	H.Connection->Connect();
	CHECK_EQ(H.Transport->Sent.Num(), 0);
	CHECK(H.Sockets->Last().Url.Contains(TEXT("access_token=srv"), ESearchCase::CaseSensitive));
}

TEST(Connection, QueuesWhileConnectingThenFlushesInOrder)
{
	FSocketHarness H;
	H.TicketsWork();
	H.Connection->Connect();
	CHECK(H.Connection->SendText(TEXT("a")));
	CHECK(H.Connection->SendText(TEXT("b")));
	FStarhermitError Error;
	CHECK(!H.Connection->SendText(TEXT("c"), &Error));
	CHECK(Error.Kind == EStarhermitErrorKind::Protocol);
	H.Sockets->Last().AcceptConnection();
	REQUIRE(H.Sockets->Last().SentText.Num() == 2);
	CHECK_EQ(H.Sockets->Last().SentText[0], TEXT("a"));
	CHECK_EQ(H.Sockets->Last().SentText[1], TEXT("b"));
}

TEST(Connection, SendWhenDisconnectedIsRefused)
{
	FSocketHarness H;
	FStarhermitError Error;
	CHECK(!H.Connection->SendText(TEXT("x"), &Error));
	CHECK(Error.Message.Contains(TEXT("not connected")));
}

TEST(Connection, DropReconnectsWithANewTicketAndReopens)
{
	FSocketHarness H;
	H.TicketsWork();
	H.Connection->Connect();
	H.Sockets->Last().AcceptConnection();
	int32 Closed = 0;
	H.Connection->OnClosed.AddLambda([&](int32, const FString&) { ++Closed; });
	H.Sockets->Last().ServerClose(1006, TEXT(""), false);
	CHECK_EQ(Closed, 1);
	CHECK(H.Connection->GetState() == EStarhermitConnectionState::Reconnecting);
	H.Scheduler->Advance(1.0); // first backoff is 0.5 s +/- 20%
	REQUIRE(H.Sockets->Sockets.Num() == 2);
	H.Sockets->Last().AcceptConnection();
	CHECK(H.Connection->IsConnected());
	CHECK_EQ(H.Connection->Reopened, 1);
	CHECK_EQ(H.Transport->Sent.Num(), 2); // one ticket per handshake
}

TEST(Connection, PolicyCloseStopsReconnecting)
{
	for (int32 Code : {1008, 1009, 1011, 4001, 4003})
	{
		FSocketHarness H;
		H.TicketsWork();
		H.Connection->Connect();
		H.Sockets->Last().AcceptConnection();
		H.Sockets->Last().ServerClose(Code);
		CHECK(H.Connection->GetState() == EStarhermitConnectionState::Faulted);
		H.Scheduler->RunAll();
		CHECK_EQ(H.Sockets->Sockets.Num(), 1);
	}
}

TEST(Connection, ReconnectRefusedWithForbiddenGivesUp)
{
	FSocketHarness H;
	H.TicketsWork();
	H.Connection->Connect();
	H.Sockets->Last().AcceptConnection();
	H.Transport->Routes.clear();
	H.Transport->Route(TEXT("connection-tickets"), FFakeReply::Json(403, TEXT("{}")));
	H.Sockets->Last().ServerClose(1006, TEXT(""), false);
	H.Scheduler->RunAll();
	CHECK(H.Connection->GetState() == EStarhermitConnectionState::Faulted);
}

TEST(Connection, ConnectTimeoutFaultsTheFirstConnect)
{
	FSocketHarness H;
	H.TicketsWork();
	FStarhermitError Error;
	H.Connection->Connect([&](const TStarhermitResult<FStarhermitNoContent>& R) { if (R.IsError()) Error = R.GetError(); });
	H.Scheduler->Advance(60);
	CHECK(Error.Kind == EStarhermitErrorKind::Timeout);
	CHECK(H.Connection->GetState() == EStarhermitConnectionState::Faulted);
	CHECK(H.Sockets->Last().bClosed);
}

TEST(Connection, CloseStopsEverythingAndIgnoresLateEvents)
{
	FSocketHarness H;
	H.TicketsWork();
	H.Connection->Connect();
	FFakeSocket& Socket = H.Sockets->Last();
	Socket.AcceptConnection();
	H.Connection->Close();
	CHECK(Socket.bClosed);
	CHECK(H.Connection->GetState() == EStarhermitConnectionState::Disconnected);
	Socket.ServerText(TEXT("late"));
	Socket.ServerClose(1006);
	CHECK_EQ(H.Connection->Received.Num(), 0);
	H.Scheduler->RunAll();
	CHECK_EQ(H.Sockets->Sockets.Num(), 1);
}

TEST(Connection, FramesAreDelivered)
{
	FSocketHarness H;
	H.TicketsWork();
	H.Connection->Connect();
	H.Sockets->Last().AcceptConnection();
	H.Sockets->Last().ServerText(TEXT("{\"type\":\"x\"}"));
	CHECK_EQ(H.Connection->Received.Num(), 1);
}
