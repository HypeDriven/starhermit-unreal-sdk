// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"

/**
 * Encoding helpers the wire format needs, written without engine converters so they behave the
 * same on every platform and are unit-tested outside the editor: UTF-8, invariant number text,
 * ISO 8601 timestamps, base64, URL escaping and the .NET GUID byte layout the realtime and voice
 * protocols stamp frames with.
 */
struct STARHERMIT_API FStarhermitText
{
	/** Encodes text as UTF-8. Unpaired surrogates become U+FFFD. */
	static TArray<uint8> ToUtf8(const FString& Text);

	/** Decodes UTF-8. Malformed sequences become U+FFFD rather than failing. */
	static FString FromUtf8(const uint8* Data, int32 Count);
	static FString FromUtf8(const TArray<uint8>& Bytes);

	/** Invariant decimal text of an integer. */
	static FString FromInt64(int64 Value);

	/** Shortest invariant text that reads back as the same double. */
	static FString FromDouble(double Value);

	/** Parses a whole JSON-style integer ("-12"); false on anything else or on overflow. */
	static bool TryParseInt64(const FString& Text, int64& OutValue);

	/** Parses a JSON-style number; false on anything else. */
	static bool TryParseDouble(const FString& Text, double& OutValue);

	/** Percent-encodes everything except RFC 3986 unreserved characters, over UTF-8. */
	static FString UrlEncode(const FString& Text);

	/** Reverses UrlEncode; '+' is read as a space, as form encoding writes it. */
	static FString UrlDecode(const FString& Text);

	static FString Base64Encode(const uint8* Data, int32 Count);
	static FString Base64Encode(const TArray<uint8>& Bytes);

	/** Accepts the standard and URL-safe alphabets, with or without padding. */
	static bool Base64Decode(const FString& Text, TArray<uint8>& OutBytes);

	static FString HexEncode(const uint8* Data, int32 Count, bool bUpperCase = false);

	/**
	 * Parses an ISO 8601 timestamp ("2026-10-26T12:00:00.1234567+02:00", "...Z", or with no zone,
	 * read as UTC) into UTC ticks. Fractions keep 100 ns resolution.
	 */
	static bool TryParseIso8601(const FString& Text, FDateTime& OutUtc);

	/** Writes UTC as "yyyy-MM-ddTHH:mm:ss[.fffffff]Z", the fraction only when there is one. */
	static FString ToIso8601(const FDateTime& Utc);

	/** UTC from Unix seconds or milliseconds. */
	static FDateTime FromUnixSeconds(int64 Seconds);
	static FDateTime FromUnixMilliseconds(int64 Milliseconds);
	static int64 ToUnixMilliseconds(const FDateTime& Utc);

	/**
	 * Reads 16 bytes in .NET's Guid.TryWriteBytes layout (the first three groups little-endian) as
	 * the canonical lower-case "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx" form.
	 */
	static FString GuidFromDotNetBytes(const uint8* Bytes);

	/** Writes a canonical GUID string in .NET byte layout. False when the text is not a GUID. */
	static bool GuidToDotNetBytes(const FString& Guid, uint8* OutBytes16);

	/** True for the canonical 8-4-4-4-12 hex form. */
	static bool IsGuid(const FString& Text);

	/** ASCII-only case-insensitive comparison, independent of locale. */
	static bool EqualsIgnoreCase(const FString& A, const FString& B);
};
