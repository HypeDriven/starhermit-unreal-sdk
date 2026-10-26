// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"
#include "Core/StarhermitJson.h"

/**
 * Removes secrets from anything that might be logged or kept for diagnostics. Redaction is
 * structural - by header name, query-parameter name and JSON member name at every depth - so a
 * credential the SDK has never seen is still removed. Extend the name lists rather than filtering
 * values at call sites.
 */
struct STARHERMIT_API FStarhermitRedactor
{
	static const TCHAR* Placeholder;

	static bool IsSecretHeader(const FString& Name);
	static bool IsSecretQueryParameter(const FString& Name);
	static bool IsSecretJsonMember(const FString& Name);

	/** Redacts secret query values and drops any fragment. */
	static FString RedactUrl(const FString& Url);

	static FString RedactHeader(const FString& Name, const FString& Value);

	static FStarhermitJsonValue RedactJson(const FStarhermitJsonValue& Json);

	/** Redacts a body (JSON by member name; anything else kept as text) and caps its length. */
	static FString RedactBody(const FString& Body, int32 MaxCharacters);
};
