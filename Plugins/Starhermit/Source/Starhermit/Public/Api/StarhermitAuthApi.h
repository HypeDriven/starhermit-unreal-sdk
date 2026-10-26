// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitSession.h"
#include "Generated/StarhermitAuthApi.h"

/**
 * Sign-in flows on top of the generated auth operations. Every flow that produces tokens hands them
 * to the session manager (which persists them through the token store) and reports only an
 * FStarhermitSessionInfo: tokens never travel through game code.
 */
class STARHERMIT_API FStarhermitAuthApi : public FStarhermitAuthApiBase
{
public:
	explicit FStarhermitAuthApi(TSharedRef<FStarhermitRestClient> InRest) : FStarhermitAuthApiBase(MoveTemp(InRest)) {}

	/** The signed-in account, if any. */
	bool IsSignedIn() const;
	FStarhermitSessionInfo GetSessionInfo() const;

	/**
	 * Public-key sign-in: requests a challenge for the signer's key, signs the canonical payload
	 * bytes, completes the challenge and adopts the session. Signer defaults to Options.Signer.
	 */
	FStarhermitRequestHandle SignInWithPublicKey(TStarhermitCallback<FStarhermitSessionInfo> OnComplete, TSharedPtr<IStarhermitSigner> Signer = nullptr) const;

	/** Redeems an emailed registration link's token (POST) and adopts the session it returns. */
	FStarhermitRequestHandle VerifyRegistrationAndSignIn(const FString& Token, TStarhermitCallback<FStarhermitSessionInfo> OnComplete) const;

	/** Rotates the token pair now (normally automatic before expiry and after a 401). */
	void RefreshSession(TStarhermitCallback<FStarhermitSessionInfo> OnComplete) const;

	/**
	 * Revokes the refresh token server-side and forgets the session locally - locally even when the
	 * server cannot be reached, because signing out on this device must always work.
	 */
	FStarhermitRequestHandle SignOut(TStarhermitCallback<FStarhermitNoContent> OnComplete = nullptr) const;

	/**
	 * The URL to open in a browser for OAuth sign-in. The platform redirects to the client's redirect
	 * URI with the token pair in the URL fragment; pass that URL to CompleteOAuthRedirect.
	 */
	FString BuildAuthorizeUrl(const FString& Provider, const FString& Client = FString(), bool bLink = false, const FString& GameId = FString(), const FString& ReturnUrl = FString()) const;

	/**
	 * Completes an OAuth sign-in from the URL the browser was redirected to
	 * (...#access_token=...&refresh_token=...&token_type=Bearer). Fails with the provider's error
	 * when the redirect carries one.
	 */
	TStarhermitResult<FStarhermitSessionInfo> CompleteOAuthRedirect(const FString& RedirectUrl) const;

	/** Adopts a token pair obtained elsewhere (a launcher handing over a session). */
	FStarhermitSessionInfo AdoptSession(const FString& AccessToken, const FString& RefreshToken) const;

	/**
	 * The exact bytes the server verifies a challenge signature against: its own .NET serialisation
	 * of the payload - PascalCase members in declaration order, timestamps as received, strings escaped
	 * the way System.Text.Json's default encoder escapes them (+ < > & ' ` " and anything outside
	 * printable ASCII as upper-case \uXXXX). Signing the camelCase JSON the client received never
	 * verifies; about three nonces in ten contain a '+'.
	 */
	static TArray<uint8> CanonicalChallengePayload(const FStarhermitPublicKeyChallengePayload& Payload);

	static FStarhermitSessionInfo DescribeSession(const FStarhermitSession& Session);
};
