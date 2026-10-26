// Copyright (c) 2026 Starhermit. MIT License.
#include "Api/StarhermitAuthApi.h"

#include "Core/StarhermitText.h"

namespace
{
	void AppendRaw(FString& Out, const TCHAR* Name, const FString& Value)
	{
		Out += FString(TEXT("\"")) + Name + TEXT("\":\"") + Value + TEXT("\"");
	}

	void AppendEscaped(FString& Out, const TCHAR* Name, const FString& Value)
	{
		static const char* Hex = "0123456789ABCDEF";
		Out += FString(TEXT("\"")) + Name + TEXT("\":\"");
		for (int32 I = 0; I < Value.Len(); ++I)
		{
			const TCHAR C = Value[I];
			switch (C)
			{
			case '\\': Out.Append(TEXT("\\\\")); break;
			case 0x08: Out.Append(TEXT("\\b")); break;
			case 0x09: Out.Append(TEXT("\\t")); break;
			case 0x0A: Out.Append(TEXT("\\n")); break;
			case 0x0C: Out.Append(TEXT("\\f")); break;
			case 0x0D: Out.Append(TEXT("\\r")); break;
			default:
				if (C < 0x20 || C > 0x7E || C == '"' || C == '&' || C == '\'' || C == '+' || C == '<' || C == '>' || C == '`')
				{
					// UTF-16 code units, surrogate halves one at a time, exactly as the encoder writes them.
					const uint32 U = static_cast<uint32>(C);
					Out.Append(TEXT("\\u"));
					Out.AppendChar(static_cast<TCHAR>(Hex[(U >> 12) & 0xF]));
					Out.AppendChar(static_cast<TCHAR>(Hex[(U >> 8) & 0xF]));
					Out.AppendChar(static_cast<TCHAR>(Hex[(U >> 4) & 0xF]));
					Out.AppendChar(static_cast<TCHAR>(Hex[U & 0xF]));
				}
				else
				{
					Out.AppendChar(C);
				}
			}
		}
		Out.AppendChar('"');
	}

	FStarhermitError SignInError(const FString& Message)
	{
		FStarhermitError Error;
		Error.Kind = EStarhermitErrorKind::Api;
		Error.Status = 401;
		Error.OperationId = TEXT("auth.oauth");
		Error.Message = Message;
		return Error;
	}
}

TArray<uint8> FStarhermitAuthApi::CanonicalChallengePayload(const FStarhermitPublicKeyChallengePayload& Payload)
{
	// Member order and names mirror Platform.Application.Services.ChallengePayload; Guid and
	// DateTimeOffset members are written unescaped by System.Text.Json, so they are copied verbatim.
	FString Out(TEXT("{"));
	AppendRaw(Out, TEXT("ChallengeId"), Payload.ChallengeId);
	Out.AppendChar(',');
	AppendEscaped(Out, TEXT("Fingerprint"), Payload.Fingerprint);
	Out.AppendChar(',');
	AppendEscaped(Out, TEXT("Issuer"), Payload.Issuer);
	Out.AppendChar(',');
	AppendEscaped(Out, TEXT("Audience"), Payload.Audience);
	Out.AppendChar(',');
	AppendRaw(Out, TEXT("Expiry"), Payload.Expiry);
	Out.AppendChar(',');
	AppendEscaped(Out, TEXT("Nonce"), Payload.Nonce);
	Out.AppendChar(',');
	AppendRaw(Out, TEXT("ClientTimestamp"), Payload.ClientTimestamp);
	Out.AppendChar('}');
	return FStarhermitText::ToUtf8(Out);
}

FStarhermitSessionInfo FStarhermitAuthApi::DescribeSession(const FStarhermitSession& Session)
{
	FStarhermitSessionInfo Info;
	Info.UserId = Session.GetUserId();
	Info.AuthenticationMethod = Session.GetAuthenticationMethod();
	if (Session.GetExpiresAt().IsSet()) Info.ExpiresAt = Session.GetExpiresAt().GetValue();
	return Info;
}

bool FStarhermitAuthApi::IsSignedIn() const
{
	return Rest->GetSessions().IsSignedIn();
}

FStarhermitSessionInfo FStarhermitAuthApi::GetSessionInfo() const
{
	const FStarhermitSession* Session = Rest->GetSessions().GetCurrent();
	return Session ? DescribeSession(*Session) : FStarhermitSessionInfo();
}

FStarhermitSessionInfo FStarhermitAuthApi::AdoptSession(const FString& AccessToken, const FString& RefreshToken) const
{
	const FStarhermitSession Session(AccessToken, RefreshToken);
	Rest->GetSessions().Set(Session);
	return DescribeSession(Session);
}

FStarhermitRequestHandle FStarhermitAuthApi::SignInWithPublicKey(TStarhermitCallback<FStarhermitSessionInfo> OnComplete, TSharedPtr<IStarhermitSigner> Signer) const
{
	if (!Signer.IsValid()) Signer = Rest->GetOptions().Signer;
	if (!Signer.IsValid())
	{
		if (OnComplete)
		{
			OnComplete(TStarhermitResult<FStarhermitSessionInfo>::Failure(FStarhermitError::FeatureUnavailable(TEXT("auth.publicKey"),
				FStarhermitFeatureReasons::AdapterNotConfigured, TEXT("Public-key sign-in needs an IStarhermitSigner. Set FStarhermitOptions::Signer or pass one."))));
		}
		return FStarhermitRequestHandle();
	}

	FStarhermitPublicKeyChallengeRequest Request;
	Request.KeyType = Signer->GetKeyType();
	Request.KeyData = Signer->GetPublicKeyData();
	const FStarhermitAuthApi Self = *this;
	return RequestPublicKeyChallenge(Request, [Self, Signer, OnComplete](const TStarhermitResult<FStarhermitPublicKeyChallenge>& Challenge)
	{
		if (Challenge.IsError())
		{
			if (OnComplete) OnComplete(TStarhermitResult<FStarhermitSessionInfo>::Failure(Challenge.GetError()));
			return;
		}
		const FStarhermitPublicKeyChallenge Issued = Challenge.GetValue();
		Signer->Sign(CanonicalChallengePayload(Issued.Payload), [Self, Signer, OnComplete, Issued](bool bOk, const TArray<uint8>& Signature)
		{
			if (!bOk)
			{
				if (OnComplete)
				{
					OnComplete(TStarhermitResult<FStarhermitSessionInfo>::Failure(FStarhermitError::FeatureUnavailable(TEXT("auth.publicKey"),
						TEXT("signing_failed"), TEXT("The signer could not sign the challenge."))));
				}
				return;
			}
			FStarhermitPublicKeyChallengeCompletion Completion;
			Completion.ChallengeId = Issued.ChallengeId;
			Completion.Signature = FStarhermitText::Base64Encode(Signature);
			Completion.KeyType = Signer->GetKeyType();
			Completion.KeyData = Signer->GetPublicKeyData();
			Self.CompletePublicKeyChallenge(Completion, [Self, OnComplete](const TStarhermitResult<FStarhermitPublicKeySignIn>& SignIn)
			{
				if (SignIn.IsError())
				{
					if (OnComplete) OnComplete(TStarhermitResult<FStarhermitSessionInfo>::Failure(SignIn.GetError()));
					return;
				}
				const FStarhermitSession Session(SignIn.GetValue().AccessToken, SignIn.GetValue().RefreshToken, SignIn.GetValue().UserId);
				Self.GetRest().GetSessions().Set(Session);
				if (OnComplete) OnComplete(TStarhermitResult<FStarhermitSessionInfo>::Success(DescribeSession(Session), SignIn.GetInfo()));
			});
		});
	});
}

FStarhermitRequestHandle FStarhermitAuthApi::VerifyRegistrationAndSignIn(const FString& Token, TStarhermitCallback<FStarhermitSessionInfo> OnComplete) const
{
	const FStarhermitAuthApi Self = *this;
	return VerifyPublicKeyRegistration(Token, [Self, OnComplete](const TStarhermitResult<FStarhermitPublicKeyRegistrationVerified>& Result)
	{
		if (Result.IsError())
		{
			if (OnComplete) OnComplete(TStarhermitResult<FStarhermitSessionInfo>::Failure(Result.GetError()));
			return;
		}
		const FStarhermitSession Session(Result.GetValue().AccessToken, Result.GetValue().RefreshToken, Result.GetValue().UserId);
		Self.GetRest().GetSessions().Set(Session);
		if (OnComplete) OnComplete(TStarhermitResult<FStarhermitSessionInfo>::Success(DescribeSession(Session), Result.GetInfo()));
	});
}

void FStarhermitAuthApi::RefreshSession(TStarhermitCallback<FStarhermitSessionInfo> OnComplete) const
{
	FStarhermitSessionManager& Sessions = Rest->GetSessions();
	const FStarhermitSession* Current = Sessions.GetCurrent();
	if (!Current)
	{
		if (OnComplete) OnComplete(TStarhermitResult<FStarhermitSessionInfo>::Failure(SignInError(TEXT("Nobody is signed in."))));
		return;
	}
	const TSharedRef<FStarhermitSessionManager> SessionsRef = Rest->GetSessionsRef();
	Sessions.TryRefresh(Current->GetAccessToken(), [SessionsRef, OnComplete](bool bRefreshed)
	{
		if (!OnComplete) return;
		const FStarhermitSession* Now = SessionsRef->GetCurrent();
		if (bRefreshed && Now) OnComplete(TStarhermitResult<FStarhermitSessionInfo>::Success(DescribeSession(*Now)));
		else OnComplete(TStarhermitResult<FStarhermitSessionInfo>::Failure(SignInError(TEXT("The session could not be refreshed."))));
	});
}

FStarhermitRequestHandle FStarhermitAuthApi::SignOut(TStarhermitCallback<FStarhermitNoContent> OnComplete) const
{
	FStarhermitSessionManager& Sessions = Rest->GetSessions();
	const FStarhermitSession* Current = Sessions.GetCurrent();
	if (!Current)
	{
		if (OnComplete) OnComplete(TStarhermitResult<FStarhermitNoContent>::Success(FStarhermitNoContent()));
		return FStarhermitRequestHandle();
	}
	FStarhermitRefreshTokenRequest Body;
	Body.RefreshToken = Current->GetRefreshToken();
	// Cleared first: whatever the server says, this device is signed out from this moment, and a
	// request racing the revocation must not pick the old token up.
	Sessions.Clear();
	return RevokeRefreshToken(Body, [OnComplete](const TStarhermitResult<FStarhermitNoContent>&)
	{
		// An already-invalid token or an unreachable server leaves the state we wanted.
		if (OnComplete) OnComplete(TStarhermitResult<FStarhermitNoContent>::Success(FStarhermitNoContent()));
	});
}

FString FStarhermitAuthApi::BuildAuthorizeUrl(const FString& Provider, const FString& Client, bool bLink, const FString& GameId, const FString& ReturnUrl) const
{
	// Opened in a browser, never called: the coverage manifest classifies this route accordingly.
	FStarhermitRequest Request;
	Request.Path = FString(TEXT("auth/oauth/")) + FStarhermitText::UrlEncode(Provider) + TEXT("/authorize");
	if (bLink) Request.AddQuery(TEXT("link"), true);
	Request.AddQueryIfNotEmpty(TEXT("client"), Client);
	Request.AddQueryIfNotEmpty(TEXT("gameId"), GameId);
	Request.AddQueryIfNotEmpty(TEXT("returnUrl"), ReturnUrl);
	return Rest->BuildUrl(Request);
}

TStarhermitResult<FStarhermitSessionInfo> FStarhermitAuthApi::CompleteOAuthRedirect(const FString& RedirectUrl) const
{
	FString Parameters;
	int32 Hash;
	if (RedirectUrl.FindChar('#', Hash)) Parameters = RedirectUrl.RightChop(Hash + 1);
	int32 Question;
	if (Parameters.IsEmpty() && RedirectUrl.FindChar('?', Question)) Parameters = RedirectUrl.RightChop(Question + 1);

	FString Access, Refresh, ErrorText, ErrorDescription;
	TArray<FString> Pairs;
	Parameters.ParseIntoArray(Pairs, TEXT("&"), true);
	for (const FString& Pair : Pairs)
	{
		int32 Equals;
		if (!Pair.FindChar('=', Equals)) continue;
		const FString Name = FStarhermitText::UrlDecode(Pair.Left(Equals));
		const FString Value = FStarhermitText::UrlDecode(Pair.RightChop(Equals + 1));
		if (Name.Equals(TEXT("access_token"), ESearchCase::CaseSensitive)) Access = Value;
		else if (Name.Equals(TEXT("refresh_token"), ESearchCase::CaseSensitive)) Refresh = Value;
		else if (Name.Equals(TEXT("error"), ESearchCase::CaseSensitive)) ErrorText = Value;
		else if (Name.Equals(TEXT("error_description"), ESearchCase::CaseSensitive)) ErrorDescription = Value;
	}

	if (!ErrorText.IsEmpty())
	{
		FStarhermitError Error = SignInError(ErrorDescription.IsEmpty() ? ErrorText : ErrorDescription);
		Error.ErrorCode = ErrorText;
		return TStarhermitResult<FStarhermitSessionInfo>::Failure(Error);
	}
	if (Access.IsEmpty() || Refresh.IsEmpty())
		return TStarhermitResult<FStarhermitSessionInfo>::Failure(SignInError(TEXT("The OAuth redirect did not carry a token pair.")));
	return TStarhermitResult<FStarhermitSessionInfo>::Success(AdoptSession(Access, Refresh));
}
