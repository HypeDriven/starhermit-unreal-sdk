#include "TestFramework.h"
#include "Fakes.h"

#include "Core/StarhermitJson.h"
#include "Core/StarhermitRedactor.h"
#include "Core/StarhermitRetry.h"
#include "Core/StarhermitText.h"

// ---------------------------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------------------------

TEST(Text, Utf8RoundTripIncludingSurrogatePairs)
{
	const FString Text = FString(TEXT("café 中 ")) + FString(u"\U0001F600");
	const TArray<uint8> Bytes = FStarhermitText::ToUtf8(Text);
	CHECK_EQ(Bytes.Num(), 3 + 2 + 1 + 3 + 1 + 4);
	CHECK_EQ(FStarhermitText::FromUtf8(Bytes), Text);
}

TEST(Text, MalformedUtf8BecomesReplacementCharacter)
{
	const uint8 Bad[] = {'a', 0xC3, 'b', 0xFF};
	const FString Decoded = FStarhermitText::FromUtf8(Bad, 4);
	CHECK_EQ(Decoded.Len(), 4);
	CHECK_EQ(static_cast<int32>(Decoded[1]), 0xFFFD);
	CHECK_EQ(static_cast<int32>(Decoded[3]), 0xFFFD);
}

TEST(Text, Int64KeepsFullRange)
{
	int64 Value;
	CHECK(FStarhermitText::TryParseInt64(TEXT("9223372036854775807"), Value));
	CHECK_EQ(Value, 9223372036854775807LL);
	CHECK(FStarhermitText::TryParseInt64(TEXT("-9223372036854775808"), Value));
	CHECK(Value == (-9223372036854775807LL - 1));
	CHECK(!FStarhermitText::TryParseInt64(TEXT("9223372036854775808"), Value));
	CHECK(!FStarhermitText::TryParseInt64(TEXT("12a"), Value));
	CHECK_EQ(FStarhermitText::FromInt64(-42), TEXT("-42"));
}

TEST(Text, DoubleRoundTrips)
{
	CHECK_EQ(FStarhermitText::FromDouble(1500.0), TEXT("1500"));
	CHECK_EQ(FStarhermitText::FromDouble(0.1), TEXT("0.1"));
	double Parsed;
	CHECK(FStarhermitText::TryParseDouble(FStarhermitText::FromDouble(1234.5678901234567), Parsed));
	CHECK(Parsed == 1234.5678901234567);
}

TEST(Text, UrlEncodingUsesUtf8AndKeepsUnreserved)
{
	CHECK_EQ(FStarhermitText::UrlEncode(TEXT("a b/c?d=e&f~_.-")), TEXT("a%20b%2Fc%3Fd%3De%26f~_.-"));
	CHECK_EQ(FStarhermitText::UrlEncode(TEXT("é")), TEXT("%C3%A9"));
	CHECK_EQ(FStarhermitText::UrlDecode(TEXT("%C3%A9+x")), TEXT("é x"));
}

TEST(Text, Base64BothAlphabets)
{
	const uint8 Data[] = {0xFB, 0xFF, 0x01};
	CHECK_EQ(FStarhermitText::Base64Encode(Data, 3), TEXT("+/8B"));
	CHECK_EQ(FStarhermitText::Base64Encode(Data, 2), TEXT("+/8="));
	TArray<uint8> Out;
	CHECK(FStarhermitText::Base64Decode(TEXT("-_8B"), Out));
	CHECK_EQ(Out.Num(), 3);
	CHECK_EQ(Out[0], 0xFB);
	CHECK(FStarhermitText::Base64Decode(TEXT("+/8"), Out));
	CHECK_EQ(Out.Num(), 2);
	CHECK(!FStarhermitText::Base64Decode(TEXT("ab$c"), Out));
}

TEST(Text, Iso8601ParsesOffsetsAndFractions)
{
	FDateTime A, B, C;
	CHECK(FStarhermitText::TryParseIso8601(TEXT("2026-10-26T12:00:00Z"), A));
	CHECK(FStarhermitText::TryParseIso8601(TEXT("2026-10-26T14:00:00+02:00"), B));
	CHECK(A == B);
	CHECK(A == FDateTime(2026, 10, 26, 12, 0, 0));
	CHECK(FStarhermitText::TryParseIso8601(TEXT("2026-10-26T12:00:00.1234567Z"), C));
	CHECK_EQ(C.GetTicks() - A.GetTicks(), 1234567LL);
	CHECK_EQ(FStarhermitText::ToIso8601(C), TEXT("2026-10-26T12:00:00.1234567Z"));
	CHECK_EQ(FStarhermitText::ToIso8601(A), TEXT("2026-10-26T12:00:00Z"));
	CHECK(!FStarhermitText::TryParseIso8601(TEXT("2026-02-30T00:00:00Z"), A));
	CHECK(!FStarhermitText::TryParseIso8601(TEXT("not a date"), A));
	FDateTime Leap;
	CHECK(FStarhermitText::TryParseIso8601(TEXT("2024-02-29"), Leap));
	CHECK_EQ(FStarhermitText::ToIso8601(Leap), TEXT("2024-02-29T00:00:00Z"));
	CHECK_EQ(FStarhermitText::ToUnixMilliseconds(FStarhermitText::FromUnixSeconds(1700000000)), 1700000000000LL);
}

TEST(Text, DotNetGuidByteLayout)
{
	// Guid.TryWriteBytes writes the first three groups little-endian.
	const uint8 Bytes[16] = {0x33, 0x22, 0x11, 0x00, 0x55, 0x44, 0x77, 0x66, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
	const FString Guid = FStarhermitText::GuidFromDotNetBytes(Bytes);
	CHECK_EQ(Guid, TEXT("00112233-4455-6677-8899-aabbccddeeff"));
	uint8 Back[16];
	CHECK(FStarhermitText::GuidToDotNetBytes(Guid, Back));
	CHECK(std::memcmp(Back, Bytes, 16) == 0);
	CHECK(!FStarhermitText::GuidToDotNetBytes(TEXT("nope"), Back));
}

// ---------------------------------------------------------------------------------------------
// JSON
// ---------------------------------------------------------------------------------------------

TEST(Json, MissingIsNotNull)
{
	FStarhermitJsonValue Json;
	REQUIRE(FStarhermitJsonValue::Parse(TEXT("{\"a\":null}"), Json));
	CHECK(Json[TEXT("a")].IsNull());
	CHECK(Json[TEXT("b")].IsMissing());
	CHECK(Json[TEXT("b")][TEXT("c")][3].IsMissing());
}

TEST(Json, LargeIntegersKeepEveryDigit)
{
	FStarhermitJsonValue Json;
	REQUIRE(FStarhermitJsonValue::Parse(TEXT("{\"id\":9007199254740993,\"neg\":-5}"), Json));
	CHECK_EQ(Json[TEXT("id")].AsInt64(), 9007199254740993LL);
	CHECK_EQ(Json[TEXT("id")].GetNumberText(), TEXT("9007199254740993"));
	CHECK_EQ(Json.ToJson(), TEXT("{\"id\":9007199254740993,\"neg\":-5}"));
}

TEST(Json, StringEscapesAndSurrogates)
{
	FStarhermitJsonValue Json;
	REQUIRE(FStarhermitJsonValue::Parse(TEXT("\"a\\\"b\\\\c\\n\\u00e9\\ud83d\\ude00\""), Json));
	CHECK_EQ(Json.AsString(), FString(TEXT("a\"b\\c\né")) + FString(u"\U0001F600"));
	CHECK_EQ(FStarhermitJsonValue::MakeString(TEXT("x\"\n\u0001")).ToJson(), TEXT("\"x\\\"\\n\\u0001\""));
}

TEST(Json, RejectsMalformedInput)
{
	FStarhermitJsonValue Json;
	FString Error;
	CHECK(!FStarhermitJsonValue::Parse(TEXT("{\"a\":}"), Json, &Error));
	CHECK(!Error.IsEmpty());
	CHECK(!FStarhermitJsonValue::Parse(TEXT("[1,]"), Json));
	CHECK(!FStarhermitJsonValue::Parse(TEXT("01"), Json));
	CHECK(!FStarhermitJsonValue::Parse(TEXT("{} x"), Json));
	CHECK(!FStarhermitJsonValue::Parse(TEXT("\"unterminated"), Json));
	FString Deep;
	for (int I = 0; I < 200; ++I) Deep += TEXT("[");
	CHECK(!FStarhermitJsonValue::Parse(Deep, Json));
}

TEST(Json, MemberLookupIsCaseSensitiveAndOrderPreserved)
{
	FStarhermitJsonValue Json;
	REQUIRE(FStarhermitJsonValue::Parse(TEXT("{\"b\":1,\"a\":2,\"A\":3}"), Json));
	CHECK_EQ(Json[TEXT("a")].AsInt32(), 2);
	CHECK_EQ(Json[TEXT("A")].AsInt32(), 3);
	CHECK_EQ(Json.GetMembers()[0].Key, TEXT("b"));
}

TEST(Json, WriterPlacesSeparators)
{
	FStarhermitJsonWriter Writer;
	Writer.BeginObject().Key(TEXT("a")).Value(1).Key(TEXT("b")).BeginArray().Value(true).Null().Value(TEXT("x")).EndArray().Key(TEXT("c")).BeginObject().EndObject().EndObject();
	CHECK_EQ(Writer.GetText(), TEXT("{\"a\":1,\"b\":[true,null,\"x\"],\"c\":{}}"));
}

TEST(Json, Utf8BomTolerated)
{
	const uint8 Bytes[] = {0xEF, 0xBB, 0xBF, '{', '}'};
	FStarhermitJsonValue Json;
	CHECK(FStarhermitJsonValue::ParseUtf8(Bytes, 5, Json));
	CHECK(Json.IsObject());
}

TEST(Json, ContainerCodecs)
{
	TArray<int64> Ids;
	FStarhermitJsonValue Json;
	REQUIRE(FStarhermitJsonValue::Parse(TEXT("[1,2,9007199254740993]"), Json));
	StarhermitReadJson(Json, Ids);
	CHECK_EQ(Ids.Num(), 3);
	CHECK_EQ(Ids[2], 9007199254740993LL);
	CHECK_EQ(StarhermitToJson(Ids), TEXT("[1,2,9007199254740993]"));

	TMap<FString, FString> Map;
	REQUIRE(FStarhermitJsonValue::Parse(TEXT("{\"k\":\"v\"}"), Json));
	StarhermitReadJson(Json, Map);
	CHECK_EQ(Map.FindRef(TEXT("k")), TEXT("v"));

	TOptional<int32> Opt;
	StarhermitReadJson(FStarhermitJsonValue::MakeNull(), Opt);
	CHECK(!Opt.IsSet());
	StarhermitReadJson(FStarhermitJsonValue::MakeNumber(static_cast<int64>(7)), Opt);
	CHECK(Opt.IsSet() && Opt.GetValue() == 7);

	FDateTime When;
	StarhermitReadJson(FStarhermitJsonValue::MakeString(TEXT("2026-01-02T03:04:05Z")), When);
	CHECK(When == FDateTime(2026, 1, 2, 3, 4, 5));
}

// ---------------------------------------------------------------------------------------------
// Redaction
// ---------------------------------------------------------------------------------------------

TEST(Redactor, QueryParametersByName)
{
	CHECK_EQ(FStarhermitRedactor::RedactUrl(TEXT("wss://h/ws/v1/chat?ticket=abc&roomId=1#frag")), TEXT("wss://h/ws/v1/chat?ticket=***&roomId=1"));
	CHECK_EQ(FStarhermitRedactor::RedactUrl(TEXT("https://h/x?Access_Token=a&page=2")), TEXT("https://h/x?Access_Token=***&page=2"));
}

TEST(Redactor, JsonMembersAtEveryDepth)
{
	FStarhermitJsonValue Json;
	REQUIRE(FStarhermitJsonValue::Parse(TEXT("{\"user\":{\"refreshToken\":\"r\",\"name\":\"n\"},\"list\":[{\"joinCode\":\"J\"}],\"udp\":{\"key\":\"k\"}}"), Json));
	const FString Out = FStarhermitRedactor::RedactJson(Json).ToJson();
	CHECK(!Out.Contains(TEXT("\"r\""), ESearchCase::CaseSensitive));
	CHECK(!Out.Contains(TEXT("\"J\""), ESearchCase::CaseSensitive));
	CHECK(!Out.Contains(TEXT("\"k\""), ESearchCase::CaseSensitive));
	CHECK(Out.Contains(TEXT("\"n\""), ESearchCase::CaseSensitive));
}

TEST(Redactor, QrSignInSecrets)
{
	const FString Out = FStarhermitRedactor::RedactBody(TEXT("{\"requestId\":\"claim-me\",\"pollSecret\":\"poll-me\",\"matchNumber\":42}"), 1000);
	CHECK(!Out.Contains(TEXT("claim-me"), ESearchCase::CaseSensitive));
	CHECK(!Out.Contains(TEXT("poll-me"), ESearchCase::CaseSensitive));
	CHECK(Out.Contains(TEXT("42")));
}

TEST(Redactor, BodyIsCapped)
{
	FString Long;
	for (int I = 0; I < 100; ++I) Long += TEXT("x");
	const FString Out = FStarhermitRedactor::RedactBody(Long, 10);
	CHECK(Out.StartsWith(TEXT("xxxxxxxxxx...")));
	CHECK(Out.Contains(TEXT("90 more characters")));
	CHECK_EQ(FStarhermitRedactor::RedactHeader(TEXT("Authorization"), TEXT("Bearer x")), TEXT("***"));
}

// ---------------------------------------------------------------------------------------------
// Retry
// ---------------------------------------------------------------------------------------------

TEST(Retry, OnlyTransientAndReplayable)
{
	FStarhermitRetrySettings Settings;
	FStarhermitRandom Random;
	FStarhermitRetryBudget Budget(100, 0);
	double Delay;
	FStarhermitAttemptOutcome Outcome;
	Outcome.bReplayable = true;
	for (int32 Status : {408, 429, 500, 502, 503, 504})
	{
		Outcome.Status = Status;
		CHECK(FStarhermitRetryPolicy::ShouldRetry(Settings, 1, Outcome, Random, Budget, 0, Delay));
	}
	for (int32 Status : {400, 401, 403, 404, 409, 412, 413, 422, 507})
	{
		Outcome.Status = Status;
		CHECK(!FStarhermitRetryPolicy::ShouldRetry(Settings, 1, Outcome, Random, Budget, 0, Delay));
	}
	Outcome.Status = 503;
	Outcome.bReplayable = false;
	CHECK(!FStarhermitRetryPolicy::ShouldRetry(Settings, 1, Outcome, Random, Budget, 0, Delay));
	Outcome.bReplayable = true;
	CHECK(!FStarhermitRetryPolicy::ShouldRetry(Settings, Settings.MaxAttempts, Outcome, Random, Budget, 0, Delay));
}

TEST(Retry, HonoursRetryAfterUpToCap)
{
	FStarhermitRetrySettings Settings;
	FStarhermitRandom Random;
	FStarhermitRetryBudget Budget(100, 0);
	FStarhermitAttemptOutcome Outcome;
	Outcome.Status = 429;
	Outcome.bReplayable = true;
	Outcome.RetryAfterSeconds = 2.0;
	double Delay;
	CHECK(FStarhermitRetryPolicy::ShouldRetry(Settings, 1, Outcome, Random, Budget, 0, Delay));
	CHECK(Delay == 2.0);
	Outcome.RetryAfterSeconds = 120.0;
	CHECK(!FStarhermitRetryPolicy::ShouldRetry(Settings, 1, Outcome, Random, Budget, 0, Delay));
}

TEST(Retry, JitterStaysInBounds)
{
	FStarhermitRetrySettings Settings;
	FStarhermitRandom Random(42);
	for (int32 Attempt = 1; Attempt < 10; ++Attempt)
	{
		const double Delay = FStarhermitRetryPolicy::ComputeBackoff(Settings, Attempt, Random);
		const double Nominal = std::min(Settings.BaseDelaySeconds * std::pow(2.0, Attempt - 1), Settings.MaxDelaySeconds);
		CHECK(Delay >= Nominal * (1 - Settings.JitterFactor) - 1e-9);
		CHECK(Delay <= Nominal * (1 + Settings.JitterFactor) + 1e-9);
	}
}

TEST(Retry, BudgetRefills)
{
	FStarhermitRetryBudget Budget(2, 1);
	CHECK(Budget.TryConsume(0));
	CHECK(Budget.TryConsume(0));
	CHECK(!Budget.TryConsume(0));
	CHECK(Budget.TryConsume(1.5));
}

TEST(Retry, ParsesRetryAfterForms)
{
	const FDateTime Now(2015, 10, 21, 7, 28, 0);
	TOptional<double> Seconds = FStarhermitRetryPolicy::ParseRetryAfter(TEXT("5"), Now);
	CHECK(Seconds.IsSet() && Seconds.GetValue() == 5.0);
	TOptional<double> FromDate = FStarhermitRetryPolicy::ParseRetryAfter(TEXT("Wed, 21 Oct 2015 07:28:30 GMT"), Now);
	CHECK(FromDate.IsSet() && FromDate.GetValue() == 30.0);
	CHECK(!FStarhermitRetryPolicy::ParseRetryAfter(TEXT("soon"), Now).IsSet());
}
