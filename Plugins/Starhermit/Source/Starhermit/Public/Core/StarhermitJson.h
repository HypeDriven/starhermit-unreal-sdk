// Copyright (c) 2026 Starhermit. MIT License.
#pragma once

#include "CoreMinimal.h"

/** What a JSON value is. Missing is a member that was not there at all, distinct from null. */
enum class EStarhermitJsonKind : uint8
{
	Missing,
	Null,
	Bool,
	Number,
	String,
	Array,
	Object
};

/**
 * An immutable JSON value.
 *
 * Why not the engine's FJsonValue: it stores every number as a double, so a 64-bit id above 2^53
 * comes back changed, and it cannot tell an absent member from an explicit null - which a PATCH body
 * and a forward-compatible reader both need. Numbers here keep their source text and are converted
 * only when read. Copies share their children, so passing values around is cheap.
 *
 * Indexing never fails: a missing member or out-of-range index yields a Missing value, so a reader
 * can walk a path without checking every step.
 */
class STARHERMIT_API FStarhermitJsonValue
{
public:
	using FMember = TPair<FString, FStarhermitJsonValue>;

	/** A Missing value. */
	FStarhermitJsonValue() = default;

	static FStarhermitJsonValue MakeNull();
	static FStarhermitJsonValue MakeBool(bool bValue);
	static FStarhermitJsonValue MakeNumber(int64 Value);
	static FStarhermitJsonValue MakeNumber(double Value);
	/** A number from its JSON text. The text is not validated; prefer the typed overloads. */
	static FStarhermitJsonValue MakeNumberText(const FString& Text);
	static FStarhermitJsonValue MakeString(const FString& Value);
	static FStarhermitJsonValue MakeArray(TArray<FStarhermitJsonValue> Items);
	static FStarhermitJsonValue MakeObject(TArray<FMember> Members);

	/** The shared Missing value that failed lookups return. */
	static const FStarhermitJsonValue& Missing();

	EStarhermitJsonKind GetKind() const { return Kind; }
	bool IsMissing() const { return Kind == EStarhermitJsonKind::Missing; }
	bool IsNull() const { return Kind == EStarhermitJsonKind::Null; }
	bool IsNullOrMissing() const { return Kind == EStarhermitJsonKind::Null || Kind == EStarhermitJsonKind::Missing; }
	bool IsBool() const { return Kind == EStarhermitJsonKind::Bool; }
	bool IsNumber() const { return Kind == EStarhermitJsonKind::Number; }
	bool IsString() const { return Kind == EStarhermitJsonKind::String; }
	bool IsArray() const { return Kind == EStarhermitJsonKind::Array; }
	bool IsObject() const { return Kind == EStarhermitJsonKind::Object; }

	/** Object member by exact (case-sensitive) name; Missing when absent or not an object. */
	const FStarhermitJsonValue& operator[](const TCHAR* Name) const;
	const FStarhermitJsonValue& operator[](const FString& Name) const;

	/** Array item; Missing when out of range or not an array. */
	const FStarhermitJsonValue& operator[](int32 Index) const;

	/** Item count for an array, member count for an object, otherwise zero. */
	int32 Num() const;

	/** Array items; empty for anything else. */
	const TArray<FStarhermitJsonValue>& GetItems() const;

	/** Object members in document order; empty for anything else. */
	const TArray<FMember>& GetMembers() const;

	bool HasMember(const FString& Name) const;

	/** The string; Default for anything that is not a string. */
	FString AsString(const FString& Default = FString()) const;

	/** True/false; Default for anything that is not a boolean. */
	bool AsBool(bool bDefault = false) const;

	/** A whole number. Also reads a numeric string, which some serializers use for 64-bit ids. */
	int64 AsInt64(int64 Default = 0) const;
	int32 AsInt32(int32 Default = 0) const;
	double AsDouble(double Default = 0.0) const;

	bool TryGetString(FString& Out) const;
	bool TryGetBool(bool& bOut) const;
	bool TryGetInt64(int64& Out) const;
	bool TryGetDouble(double& Out) const;

	/** The number's source text; empty for anything that is not a number. */
	const FString& GetNumberText() const;

	/** Compact JSON text. A Missing value serializes as null. */
	FString ToJson() const;

	/** Parses JSON text. On failure OutError (if given) names the position. */
	static bool Parse(const FString& Text, FStarhermitJsonValue& OutValue, FString* OutError = nullptr);

	/** Parses UTF-8 JSON bytes. */
	static bool ParseUtf8(const uint8* Data, int32 Count, FStarhermitJsonValue& OutValue, FString* OutError = nullptr);
	static bool ParseUtf8(const TArray<uint8>& Bytes, FStarhermitJsonValue& OutValue, FString* OutError = nullptr);

	/** Structural equality; numbers compare by value when both parse, else by text. */
	bool operator==(const FStarhermitJsonValue& Other) const;
	bool operator!=(const FStarhermitJsonValue& Other) const { return !(*this == Other); }

private:
	EStarhermitJsonKind Kind = EStarhermitJsonKind::Missing;
	bool bBool = false;
	FString Text;
	TSharedPtr<const TArray<FStarhermitJsonValue>> Items;
	TSharedPtr<const TArray<FMember>> Members;
};

/**
 * Streams compact JSON into a string. Separators are placed automatically; the caller only says
 * what comes next. Misuse (a value with no key inside an object) is a programming error and asserts.
 */
class STARHERMIT_API FStarhermitJsonWriter
{
public:
	FStarhermitJsonWriter& BeginObject();
	FStarhermitJsonWriter& EndObject();
	FStarhermitJsonWriter& BeginArray();
	FStarhermitJsonWriter& EndArray();

	/** Names the next value inside an object. */
	FStarhermitJsonWriter& Key(const FString& Name);

	FStarhermitJsonWriter& Value(const FString& Value);
	FStarhermitJsonWriter& Value(const TCHAR* Value);
	FStarhermitJsonWriter& Value(bool bValue);
	FStarhermitJsonWriter& Value(int32 Value);
	FStarhermitJsonWriter& Value(int64 Value);
	FStarhermitJsonWriter& Value(double Value);
	FStarhermitJsonWriter& Value(float Value);
	FStarhermitJsonWriter& Value(const FDateTime& Utc);
	FStarhermitJsonWriter& Value(const FStarhermitJsonValue& Value);
	FStarhermitJsonWriter& Null();

	/** Splices pre-serialized JSON in as one value. The text is trusted to be valid JSON. */
	FStarhermitJsonWriter& RawValue(const FString& Json);

	/** The text written so far. */
	const FString& GetText() const { return Out; }
	FString Take() { return MoveTemp(Out); }

	/** JSON string-literal escaping, quotes included. */
	static void AppendQuoted(FString& Target, const FString& Value);

private:
	void BeforeValue();

	struct FScope
	{
		bool bObject = false;
		bool bFirst = true;
		bool bAwaitingValue = false;
	};

	FString Out;
	TArray<FScope> Scopes;
};

// -----------------------------------------------------------------------------------------------
// Codec overloads. Generated model codecs add StarhermitReadJson / StarhermitWriteJson overloads for
// every model; the containers below find them through argument-dependent lookup.
// -----------------------------------------------------------------------------------------------

STARHERMIT_API void StarhermitReadJson(const FStarhermitJsonValue& Json, FString& Out);
STARHERMIT_API void StarhermitReadJson(const FStarhermitJsonValue& Json, bool& Out);
STARHERMIT_API void StarhermitReadJson(const FStarhermitJsonValue& Json, int32& Out);
STARHERMIT_API void StarhermitReadJson(const FStarhermitJsonValue& Json, int64& Out);
STARHERMIT_API void StarhermitReadJson(const FStarhermitJsonValue& Json, float& Out);
STARHERMIT_API void StarhermitReadJson(const FStarhermitJsonValue& Json, double& Out);
/** ISO 8601 text, or Unix milliseconds when the wire carries a number. */
STARHERMIT_API void StarhermitReadJson(const FStarhermitJsonValue& Json, FDateTime& Out);
STARHERMIT_API void StarhermitReadJson(const FStarhermitJsonValue& Json, FStarhermitJsonValue& Out);

template <typename T>
void StarhermitReadJson(const FStarhermitJsonValue& Json, TArray<T>& Out)
{
	Out.Reset();
	if (!Json.IsArray()) return;
	Out.Reserve(Json.Num());
	for (const FStarhermitJsonValue& Item : Json.GetItems())
		StarhermitReadJson(Item, Out.AddDefaulted_GetRef());
}

template <typename T>
void StarhermitReadJson(const FStarhermitJsonValue& Json, TMap<FString, T>& Out)
{
	Out.Reset();
	if (!Json.IsObject()) return;
	for (const FStarhermitJsonValue::FMember& Member : Json.GetMembers())
	{
		T Value{};
		StarhermitReadJson(Member.Value, Value);
		Out.Add(Member.Key, MoveTemp(Value));
	}
}

template <typename T>
void StarhermitReadJson(const FStarhermitJsonValue& Json, TOptional<T>& Out)
{
	if (Json.IsNullOrMissing())
	{
		Out.Reset();
		return;
	}
	T Value{};
	StarhermitReadJson(Json, Value);
	Out = MoveTemp(Value);
}

STARHERMIT_API void StarhermitWriteJson(FStarhermitJsonWriter& Writer, const FString& Value);
STARHERMIT_API void StarhermitWriteJson(FStarhermitJsonWriter& Writer, bool bValue);
STARHERMIT_API void StarhermitWriteJson(FStarhermitJsonWriter& Writer, int32 Value);
STARHERMIT_API void StarhermitWriteJson(FStarhermitJsonWriter& Writer, int64 Value);
STARHERMIT_API void StarhermitWriteJson(FStarhermitJsonWriter& Writer, float Value);
STARHERMIT_API void StarhermitWriteJson(FStarhermitJsonWriter& Writer, double Value);
STARHERMIT_API void StarhermitWriteJson(FStarhermitJsonWriter& Writer, const FDateTime& Value);
STARHERMIT_API void StarhermitWriteJson(FStarhermitJsonWriter& Writer, const FStarhermitJsonValue& Value);

template <typename T>
void StarhermitWriteJson(FStarhermitJsonWriter& Writer, const TArray<T>& Values)
{
	Writer.BeginArray();
	for (const T& Value : Values)
		StarhermitWriteJson(Writer, Value);
	Writer.EndArray();
}

template <typename T>
void StarhermitWriteJson(FStarhermitJsonWriter& Writer, const TMap<FString, T>& Values)
{
	Writer.BeginObject();
	for (const auto& Pair : Values)
	{
		Writer.Key(Pair.Key);
		StarhermitWriteJson(Writer, Pair.Value);
	}
	Writer.EndObject();
}

template <typename T>
void StarhermitWriteJson(FStarhermitJsonWriter& Writer, const TOptional<T>& Value)
{
	if (Value.IsSet())
		StarhermitWriteJson(Writer, Value.GetValue());
	else
		Writer.Null();
}

/** Serializes any codec-backed value (model, container or primitive) to compact JSON. */
template <typename T>
FString StarhermitToJson(const T& Value)
{
	FStarhermitJsonWriter Writer;
	StarhermitWriteJson(Writer, Value);
	return Writer.Take();
}

/** Parses JSON text into any codec-backed value. False when the text is not JSON. */
template <typename T>
bool StarhermitFromJson(const FString& Text, T& Out)
{
	FStarhermitJsonValue Json;
	if (!FStarhermitJsonValue::Parse(Text, Json)) return false;
	StarhermitReadJson(Json, Out);
	return true;
}
