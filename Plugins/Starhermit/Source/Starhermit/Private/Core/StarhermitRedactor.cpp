// Copyright (c) 2026 Starhermit. MIT License.
#include "Core/StarhermitRedactor.h"

#include "Core/StarhermitText.h"

const TCHAR* FStarhermitRedactor::Placeholder = TEXT("***");

namespace
{
	bool InList(const FString& Name, const TCHAR* const* List)
	{
		for (const TCHAR* const* Entry = List; *Entry; ++Entry)
			if (Name.Equals(*Entry, ESearchCase::IgnoreCase)) return true;
		return false;
	}

	const TCHAR* const SecretHeaders[] = {
		TEXT("authorization"), TEXT("proxy-authorization"), TEXT("cookie"), TEXT("set-cookie"),
		TEXT("x-invoke-key"), TEXT("x-starhermit-invoke-key"), TEXT("x-api-key"), TEXT("idempotency-key"), TEXT("x-starhermit-refresh-key"),
		nullptr};

	const TCHAR* const SecretQuery[] = {
		TEXT("access_token"), TEXT("accesstoken"), TEXT("refresh_token"), TEXT("token"), TEXT("code"),
		TEXT("id_token"), TEXT("state"), TEXT("signature"), TEXT("sig"), TEXT("x-amz-signature"),
		TEXT("x-amz-credential"), TEXT("x-amz-security-token"), TEXT("se"), TEXT("sp"), TEXT("sv"),
		TEXT("invoke_key"), TEXT("key"), TEXT("ticket"),
		// A disabled game's owner-pass handoff (/_starhermit/owner-pass?t=...).
		TEXT("t"),
		nullptr};

	const TCHAR* const SecretMembers[] = {
		TEXT("accesstoken"), TEXT("access_token"), TEXT("refreshtoken"), TEXT("refresh_token"), TEXT("token"),
		TEXT("launchtoken"), TEXT("servertoken"), TEXT("idtoken"), TEXT("id_token"),
		// OAuth authorization codes travel as "code"; the API's own error codes are read from the raw body.
		TEXT("code"),
		TEXT("clientsecret"), TEXT("client_secret"), TEXT("secret"), TEXT("signingsecret"), TEXT("password"),
		TEXT("privatekey"), TEXT("private_key"), TEXT("keydata"), TEXT("invokekey"), TEXT("invoke_key"),
		TEXT("refreshkey"), TEXT("signedurl"), TEXT("signed_url"), TEXT("signature"), TEXT("uploadurl"),
		TEXT("upload_url"), TEXT("downloadurl"), TEXT("download_url"), TEXT("url"), TEXT("ticket"),
		TEXT("joincode"), TEXT("join_code"), TEXT("pass"), TEXT("ownerpass"),
		// A QR sign-in: the request id lets whoever holds it claim the request, the poll secret reads it.
		TEXT("requestid"), TEXT("pollsecret"),
		// Voice protocol v2 hands each connection its UDP transport key as udp.key.
		TEXT("key"),
		nullptr};
}

bool FStarhermitRedactor::IsSecretHeader(const FString& Name) { return InList(Name, SecretHeaders); }
bool FStarhermitRedactor::IsSecretQueryParameter(const FString& Name) { return InList(Name, SecretQuery); }
bool FStarhermitRedactor::IsSecretJsonMember(const FString& Name) { return InList(Name, SecretMembers); }

FString FStarhermitRedactor::RedactUrl(const FString& Url)
{
	FString Text = Url;
	int32 Hash;
	if (Text.FindChar('#', Hash)) Text = Text.Left(Hash);

	int32 Question;
	if (!Text.FindChar('?', Question)) return Text;

	FString Result = Text.Left(Question + 1);
	TArray<FString> Pairs;
	Text.RightChop(Question + 1).ParseIntoArray(Pairs, TEXT("&"), true);
	for (int32 I = 0; I < Pairs.Num(); ++I)
	{
		if (I > 0) Result.AppendChar('&');
		const FString& Pair = Pairs[I];
		int32 Equals;
		if (!Pair.FindChar('=', Equals))
		{
			Result.Append(Pair);
			continue;
		}
		const FString Name = Pair.Left(Equals);
		Result.Append(Name);
		Result.AppendChar('=');
		Result.Append(IsSecretQueryParameter(FStarhermitText::UrlDecode(Name)) ? FString(Placeholder) : Pair.RightChop(Equals + 1));
	}
	return Result;
}

FString FStarhermitRedactor::RedactHeader(const FString& Name, const FString& Value)
{
	return IsSecretHeader(Name) ? FString(Placeholder) : Value;
}

FStarhermitJsonValue FStarhermitRedactor::RedactJson(const FStarhermitJsonValue& Json)
{
	if (Json.IsObject())
	{
		TArray<FStarhermitJsonValue::FMember> Members;
		Members.Reserve(Json.Num());
		for (const FStarhermitJsonValue::FMember& Member : Json.GetMembers())
		{
			Members.Emplace(Member.Key, IsSecretJsonMember(Member.Key)
				? FStarhermitJsonValue::MakeString(Placeholder)
				: RedactJson(Member.Value));
		}
		return FStarhermitJsonValue::MakeObject(MoveTemp(Members));
	}
	if (Json.IsArray())
	{
		TArray<FStarhermitJsonValue> Items;
		Items.Reserve(Json.Num());
		for (const FStarhermitJsonValue& Item : Json.GetItems())
			Items.Add(RedactJson(Item));
		return FStarhermitJsonValue::MakeArray(MoveTemp(Items));
	}
	return Json;
}

FString FStarhermitRedactor::RedactBody(const FString& Body, int32 MaxCharacters)
{
	if (Body.IsEmpty()) return FString();

	FString Text = Body;
	FStarhermitJsonValue Json;
	if (FStarhermitJsonValue::Parse(Body, Json))
		Text = RedactJson(Json).ToJson();

	if (MaxCharacters >= 0 && Text.Len() > MaxCharacters)
		return Text.Left(MaxCharacters) + TEXT("... [") + FStarhermitText::FromInt64(Text.Len() - MaxCharacters) + TEXT(" more characters]");
	return Text;
}
