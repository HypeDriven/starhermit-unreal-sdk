// Copyright (c) 2026 Starhermit. MIT License.
#include "Sockets/StarhermitGameUploadConnection.h"

#include "Core/StarhermitText.h"

FStarhermitGameUploadConnection::FStarhermitGameUploadConnection(TSharedRef<FStarhermitRestClient> InRest, TSharedRef<IStarhermitWebSocketFactory> InFactory,
	const FStarhermitGameUploadTarget& InTarget)
	: FStarhermitConnection(MoveTemp(InRest), MoveTemp(InFactory), TEXT("game-upload"))
	, Target(InTarget)
{
	// The delegate is a member, so it cannot outlive this object.
	StateHandle = OnStateChanged.AddRaw(this, &FStarhermitGameUploadConnection::HandleStateChanged);
}

FStarhermitGameUploadConnection::~FStarhermitGameUploadConnection()
{
	OnStateChanged.Remove(StateHandle);
}

FString FStarhermitGameUploadConnection::GetPath() const
{
	return TEXT("game-upload");
}

void FStarhermitGameUploadConnection::BuildQuery(TArray<TPair<FString, FString>>& Query) const
{
	if (!Target.GameId.IsEmpty()) Query.Emplace(FString(TEXT("gameId")), Target.GameId);
	if (!Target.DisplayName.IsEmpty()) Query.Emplace(FString(TEXT("displayName")), Target.DisplayName);
	if (!Target.LaunchPath.IsEmpty()) Query.Emplace(FString(TEXT("launchPath")), Target.LaunchPath);
	if (Target.Apply == EStarhermitGameUploadApply::Merge) Query.Emplace(FString(TEXT("mode")), FString(TEXT("merge")));
}

void FStarhermitGameUploadConnection::OnOpened(bool bReconnect)
{
	// A reattached socket would be a fresh upload: splicing the rest of an archive onto it would
	// publish something that was never the archive. A drop fails the upload instead.
	bAutoReconnect = false;
}

FStarhermitError FStarhermitGameUploadConnection::MakeError(const FString& Message)
{
	FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Protocol, Message);
	Error.OperationId = TEXT("gameUpload.upload");
	return Error;
}

bool FStarhermitGameUploadConnection::IsActive() const
{
	return Phase == EStarhermitGameUploadPhase::WaitingForReady || Phase == EStarhermitGameUploadPhase::Streaming ||
		Phase == EStarhermitGameUploadPhase::AwaitingComplete || Phase == EStarhermitGameUploadPhase::Publishing;
}

bool FStarhermitGameUploadConnection::Upload(TArray<uint8> Archive, FStarhermitError* OutError)
{
	const int64 Total = Archive.Num();
	TSharedRef<TArray<uint8>> Bytes = MakeShared<TArray<uint8>>(MoveTemp(Archive));
	return Begin(Total, [Bytes](int64 Offset, int32 Count, TArray<uint8>& Out)
	{
		if (Offset < 0 || Count < 0 || Offset + Count > Bytes->Num()) return false;
		Out = TArray<uint8>(Bytes->GetData() + Offset, Count);
		return true;
	}, OutError);
}

bool FStarhermitGameUploadConnection::UploadFrom(int64 InTotalBytes, FArchiveReader InReader, FStarhermitError* OutError)
{
	return Begin(InTotalBytes, MoveTemp(InReader), OutError);
}

bool FStarhermitGameUploadConnection::Begin(int64 InTotalBytes, FArchiveReader InReader, FStarhermitError* OutError)
{
	auto Refuse = [OutError](const FString& Message)
	{
		if (OutError) *OutError = MakeError(Message);
		return false;
	};
	if (IsActive()) return Refuse(TEXT("An upload is already in progress on this connection."));
	if (InTotalBytes < 0 || !InReader) return Refuse(TEXT("An upload needs a size and a way to read the archive."));
	if (GetState() == EStarhermitConnectionState::Disconnected || GetState() == EStarhermitConnectionState::Faulted) Ready.Reset();

	Reader = MoveTemp(InReader);
	TotalBytes = InTotalBytes;
	BytesSent = 0;
	BytesAcknowledged = 0;
	Phase = EStarhermitGameUploadPhase::WaitingForReady;

	if (Ready.IsSet() && IsConnected())
	{
		// Connected earlier and already told the allowance: start at once.
		FStarhermitJsonValue None;
		HandleReady(None);
		return true;
	}
	if (!IsConnected()) Connect();
	return true;
}

void FStarhermitGameUploadConnection::HandleReady(const FStarhermitJsonValue& Frame)
{
	if (Frame.IsObject())
	{
		FStarhermitGameUploadReady Notice;
		StarhermitReadJson(Frame[TEXT("mode")], Notice.Mode);
		StarhermitReadJson(Frame[TEXT("apply")], Notice.Apply);
		StarhermitReadJson(Frame[TEXT("limitBytes")], Notice.LimitBytes);
		StarhermitReadJson(Frame[TEXT("heartbeatSeconds")], Notice.HeartbeatSeconds);
		Ready = Notice;
		OnReady.Broadcast(Notice);
	}

	if (Phase == EStarhermitGameUploadPhase::Idle)
	{
		// Manual streaming: the caller sends chunks itself.
		Phase = EStarhermitGameUploadPhase::Streaming;
		return;
	}
	if (Phase != EStarhermitGameUploadPhase::WaitingForReady || !Ready.IsSet()) return;

	const int64 Limit = Ready->LimitBytes;
	if (Limit > 0 && TotalBytes > Limit)
	{
		// The server would cut the archive off at byte Limit + 1; spending the upload to learn that is
		// waste. Refused before a byte is sent, and the server is told to discard the attempt.
		FStarhermitError Error = MakeError(FString(TEXT("The archive is ")) + FStarhermitText::FromInt64(TotalBytes) +
			TEXT(" bytes; this upload's allowance is ") + FStarhermitText::FromInt64(Limit) + TEXT(" bytes."));
		Error.Status = 413;
		Error.ErrorCode = TEXT("upload_too_large");
		Error.Limit = Limit;
		Error.Used = TotalBytes;
		Phase = EStarhermitGameUploadPhase::Failed;
		Reader = nullptr;
		SendText(TEXT("{\"type\":\"abort\"}"));
		Close();
		OnFailed.Broadcast(Error);
		return;
	}
	Phase = EStarhermitGameUploadPhase::Streaming;
	Pump();
}

void FStarhermitGameUploadConnection::Pump()
{
	if (bPumping || Phase != EStarhermitGameUploadPhase::Streaming || !Reader) return;
	bPumping = true;
	const int32 MaxChunk = FMath::Max(1, FMath::Min(ChunkBytes, GetRest().GetOptions().MaxOutgoingMessageBytes));
	while (Phase == EStarhermitGameUploadPhase::Streaming && BytesSent < TotalBytes && BytesSent - BytesAcknowledged < MaxUnacknowledgedBytes)
	{
		const int32 Count = static_cast<int32>(FMath::Min<int64>(MaxChunk, TotalBytes - BytesSent));
		TArray<uint8> Chunk;
		if (!Reader(BytesSent, Count, Chunk) || Chunk.Num() != Count)
		{
			bPumping = false;
			const FStarhermitError Error = MakeError(TEXT("The archive could not be read; the upload was aborted and nothing was published."));
			Phase = EStarhermitGameUploadPhase::Failed;
			Reader = nullptr;
			SendText(TEXT("{\"type\":\"abort\"}"));
			Close();
			OnFailed.Broadcast(Error);
			return;
		}
		FStarhermitError SendError;
		if (!SendBinary(Chunk, &SendError))
		{
			bPumping = false;
			Fail(SendError);
			return;
		}
		BytesSent += Count;
		OnBytesSent.Broadcast(BytesSent, TotalBytes);
	}
	bPumping = false;

	if (Phase == EStarhermitGameUploadPhase::Streaming && BytesSent >= TotalBytes)
	{
		Reader = nullptr;
		if (bAutoComplete)
		{
			FStarhermitError Error;
			if (!SendComplete(&Error)) Fail(Error);
		}
		else
		{
			Phase = EStarhermitGameUploadPhase::AwaitingComplete;
		}
	}
}

bool FStarhermitGameUploadConnection::SendChunk(const TArray<uint8>& Bytes, FStarhermitError* OutError)
{
	if (Phase != EStarhermitGameUploadPhase::Streaming || Reader || !Ready.IsSet())
	{
		if (OutError) *OutError = MakeError(TEXT("Archive bytes can be sent only after the server's ready notice, before complete, and not while Upload() is streaming."));
		return false;
	}
	if (Ready->LimitBytes > 0 && BytesSent + Bytes.Num() > Ready->LimitBytes)
	{
		if (OutError)
		{
			*OutError = MakeError(TEXT("This chunk would take the archive past the upload's allowance."));
			OutError->Status = 413;
			OutError->ErrorCode = TEXT("upload_too_large");
			OutError->Limit = Ready->LimitBytes;
			OutError->Used = BytesSent + Bytes.Num();
		}
		return false;
	}
	if (!SendBinary(Bytes, OutError)) return false;
	BytesSent += Bytes.Num();
	return true;
}

bool FStarhermitGameUploadConnection::SendComplete(FStarhermitError* OutError)
{
	const bool bStreamingDone = Phase == EStarhermitGameUploadPhase::AwaitingComplete ||
		(Phase == EStarhermitGameUploadPhase::Streaming && (!Reader || BytesSent >= TotalBytes));
	if (!bStreamingDone || !Ready.IsSet())
	{
		if (OutError) *OutError = MakeError(TEXT("complete can be sent only after the ready notice, once every archive byte has been sent."));
		return false;
	}
	if (!SendText(TEXT("{\"type\":\"complete\"}"), OutError)) return false;
	Reader = nullptr;
	Phase = EStarhermitGameUploadPhase::Publishing;
	return true;
}

bool FStarhermitGameUploadConnection::Abort(FStarhermitError* OutError)
{
	if (Phase == EStarhermitGameUploadPhase::Publishing || Phase == EStarhermitGameUploadPhase::Succeeded)
	{
		if (OutError) *OutError = MakeError(TEXT("complete was already sent; the publish cannot be aborted."));
		return false;
	}
	if (IsConnected()) SendText(TEXT("{\"type\":\"abort\"}"));
	if (IsActive()) Phase = EStarhermitGameUploadPhase::Aborted;
	Reader = nullptr;
	Close();
	return true;
}

void FStarhermitGameUploadConnection::Fail(const FStarhermitError& Error)
{
	if (!IsActive()) return;
	Phase = EStarhermitGameUploadPhase::Failed;
	Reader = nullptr;
	bAutoReconnect = false;
	OnFailed.Broadcast(Error);
}

void FStarhermitGameUploadConnection::HandleStateChanged(EStarhermitConnectionState NewState)
{
	if (NewState != EStarhermitConnectionState::Disconnected && NewState != EStarhermitConnectionState::Faulted) return;
	if (!IsActive()) return;
	FStarhermitError Error = MakeError(Phase == EStarhermitGameUploadPhase::Publishing
		? TEXT("The upload socket closed after complete but before the result; check the game to learn whether it was published.")
		: TEXT("The upload socket closed before complete; nothing was published."));
	Error.Kind = EStarhermitErrorKind::Transport;
	Fail(Error);
}

void FStarhermitGameUploadConnection::HandleText(const FString& Text)
{
	FStarhermitJsonValue Frame;
	FString Type;
	if (!FStarhermitJsonValue::Parse(Text, Frame) || !Frame.IsObject() || !Frame[TEXT("type")].TryGetString(Type))
	{
		FStarhermitError Error = FStarhermitError::Make(EStarhermitErrorKind::Serialization, TEXT("The game-upload socket received a frame that is not a typed JSON object."));
		Error.OperationId = TEXT("gameUpload.receive");
		ReportError(Error);
		return;
	}
	auto Is = [&Type](const TCHAR* Name) { return Type.Equals(FString(Name), ESearchCase::CaseSensitive); };

	if (Is(TEXT("ready")))
	{
		HandleReady(Frame);
	}
	else if (Is(TEXT("ack")))
	{
		const int64 Received = Frame[TEXT("bytesReceived")].AsInt64();
		BytesAcknowledged = FMath::Max(BytesAcknowledged, Received);
		OnAcknowledged.Broadcast(Received);
		Pump();
	}
	else if (Is(TEXT("progress")))
	{
		FStarhermitGameUploadProgress Progress;
		StarhermitReadJson(Frame[TEXT("phase")], Progress.Phase);
		StarhermitReadJson(Frame[TEXT("bytesReceived")], Progress.BytesReceived);
		OnProgress.Broadcast(Progress);
	}
	else if (Is(TEXT("result")))
	{
		FStarhermitGameUploadResult Result;
		Result.Status = Frame[TEXT("status")].AsInt32();
		Result.bCreated = Frame.HasMember(TEXT("game")) || Result.Status == 201;
		if (Result.bCreated) StarhermitReadJson(Frame, Result.Created);
		else StarhermitReadJson(Frame, Result.Bundle);
		Result.Frame = Frame;
		Phase = EStarhermitGameUploadPhase::Succeeded;
		Reader = nullptr;
		bAutoReconnect = false;
		OnCompleted.Broadcast(Result);
	}
	else if (Is(TEXT("error")))
	{
		// The HTTP route's refusal, verbatim: status and error as that route would have answered.
		FStarhermitError Error;
		Error.Kind = EStarhermitErrorKind::Api;
		Error.Status = Frame[TEXT("status")].AsInt32(400);
		Error.Message = Frame[TEXT("error")].AsString(TEXT("The upload was refused."));
		Error.OperationId = TEXT("gameUpload.upload");
		Error.Path = TEXT("ws/v1/game-upload");
		int64 Limit = 0;
		if (Frame[TEXT("limitBytes")].TryGetInt64(Limit)) Error.Limit = Limit;
		Phase = EStarhermitGameUploadPhase::Failed;
		Reader = nullptr;
		bAutoReconnect = false;
		OnFailed.Broadcast(Error);
	}
	else
	{
		OnUnknownFrame.Broadcast(Type, Frame);
	}
}
