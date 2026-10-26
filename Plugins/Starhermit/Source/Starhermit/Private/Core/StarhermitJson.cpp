// Copyright (c) 2026 Starhermit. MIT License.
#include "Core/StarhermitJson.h"

#include "Core/StarhermitText.h"

namespace
{
	const TArray<FStarhermitJsonValue>& EmptyItems()
	{
		static const TArray<FStarhermitJsonValue> Empty;
		return Empty;
	}

	const TArray<FStarhermitJsonValue::FMember>& EmptyMembers()
	{
		static const TArray<FStarhermitJsonValue::FMember> Empty;
		return Empty;
	}

	const FString& EmptyString()
	{
		static const FString Empty;
		return Empty;
	}

	/** Recursive-descent parser over UTF-16 text. Depth is capped so hostile input cannot overflow the stack. */
	class FParser
	{
	public:
		explicit FParser(const FString& InText) : Text(InText) {}

		bool Run(FStarhermitJsonValue& Out, FString* OutError)
		{
			SkipWhitespace();
			if (!ParseValue(Out, 0))
			{
				if (OutError) *OutError = Error;
				return false;
			}
			SkipWhitespace();
			if (Pos != Text.Len())
			{
				Fail(TEXT("unexpected text after the value"));
				if (OutError) *OutError = Error;
				return false;
			}
			return true;
		}

	private:
		static constexpr int32 MaxDepth = 128;

		const FString& Text;
		int32 Pos = 0;
		FString Error;

		bool Fail(const TCHAR* Message)
		{
			if (Error.IsEmpty())
				Error = FString(Message) + TEXT(" at offset ") + FStarhermitText::FromInt64(Pos);
			return false;
		}

		void SkipWhitespace()
		{
			while (Pos < Text.Len())
			{
				const TCHAR C = Text[Pos];
				if (C != ' ' && C != '\t' && C != '\r' && C != '\n') break;
				++Pos;
			}
		}

		bool Expect(const TCHAR* Literal)
		{
			for (const TCHAR* P = Literal; *P; ++P)
			{
				if (Pos >= Text.Len() || Text[Pos] != *P) return Fail(TEXT("invalid literal"));
				++Pos;
			}
			return true;
		}

		bool ParseValue(FStarhermitJsonValue& Out, int32 Depth)
		{
			if (Depth > MaxDepth) return Fail(TEXT("nesting too deep"));
			if (Pos >= Text.Len()) return Fail(TEXT("unexpected end of input"));

			const TCHAR C = Text[Pos];
			switch (C)
			{
			case '{': return ParseObject(Out, Depth);
			case '[': return ParseArray(Out, Depth);
			case '"':
			{
				FString Value;
				if (!ParseString(Value)) return false;
				Out = FStarhermitJsonValue::MakeString(Value);
				return true;
			}
			case 't':
				if (!Expect(TEXT("true"))) return false;
				Out = FStarhermitJsonValue::MakeBool(true);
				return true;
			case 'f':
				if (!Expect(TEXT("false"))) return false;
				Out = FStarhermitJsonValue::MakeBool(false);
				return true;
			case 'n':
				if (!Expect(TEXT("null"))) return false;
				Out = FStarhermitJsonValue::MakeNull();
				return true;
			default:
				if (C == '-' || (C >= '0' && C <= '9')) return ParseNumber(Out);
				return Fail(TEXT("unexpected character"));
			}
		}

		bool ParseNumber(FStarhermitJsonValue& Out)
		{
			const int32 Start = Pos;
			if (Text[Pos] == '-') ++Pos;
			if (Pos >= Text.Len()) return Fail(TEXT("invalid number"));
			if (Text[Pos] == '0')
			{
				++Pos;
			}
			else if (Text[Pos] >= '1' && Text[Pos] <= '9')
			{
				while (Pos < Text.Len() && Text[Pos] >= '0' && Text[Pos] <= '9') ++Pos;
			}
			else
			{
				return Fail(TEXT("invalid number"));
			}
			if (Pos < Text.Len() && Text[Pos] == '.')
			{
				++Pos;
				const int32 DigitsStart = Pos;
				while (Pos < Text.Len() && Text[Pos] >= '0' && Text[Pos] <= '9') ++Pos;
				if (Pos == DigitsStart) return Fail(TEXT("invalid number"));
			}
			if (Pos < Text.Len() && (Text[Pos] == 'e' || Text[Pos] == 'E'))
			{
				++Pos;
				if (Pos < Text.Len() && (Text[Pos] == '+' || Text[Pos] == '-')) ++Pos;
				const int32 DigitsStart = Pos;
				while (Pos < Text.Len() && Text[Pos] >= '0' && Text[Pos] <= '9') ++Pos;
				if (Pos == DigitsStart) return Fail(TEXT("invalid number"));
			}
			Out = FStarhermitJsonValue::MakeNumberText(Text.Mid(Start, Pos - Start));
			return true;
		}

		static int32 Hex(TCHAR C)
		{
			if (C >= '0' && C <= '9') return C - '0';
			if (C >= 'a' && C <= 'f') return C - 'a' + 10;
			if (C >= 'A' && C <= 'F') return C - 'A' + 10;
			return -1;
		}

		bool ReadHex4(uint32& Out)
		{
			Out = 0;
			for (int32 I = 0; I < 4; ++I)
			{
				if (Pos >= Text.Len()) return Fail(TEXT("truncated escape"));
				const int32 V = Hex(Text[Pos++]);
				if (V < 0) return Fail(TEXT("invalid escape"));
				Out = (Out << 4) | static_cast<uint32>(V);
			}
			return true;
		}

		void AppendUnit(FString& Out, uint32 Unit, uint32& PendingHigh)
		{
			// UTF-16 platforms keep code units as they are; a 32-bit TCHAR platform recombines pairs.
			if constexpr (sizeof(TCHAR) >= 4)
			{
				if (Unit >= 0xD800 && Unit <= 0xDBFF)
				{
					if (PendingHigh) Out.AppendChar(static_cast<TCHAR>(0xFFFD));
					PendingHigh = Unit;
					return;
				}
				if (Unit >= 0xDC00 && Unit <= 0xDFFF && PendingHigh)
				{
					Out.AppendChar(static_cast<TCHAR>(0x10000 + ((PendingHigh - 0xD800) << 10) + (Unit - 0xDC00)));
					PendingHigh = 0;
					return;
				}
				if (PendingHigh)
				{
					Out.AppendChar(static_cast<TCHAR>(0xFFFD));
					PendingHigh = 0;
				}
				Out.AppendChar(static_cast<TCHAR>(Unit));
			}
			else
			{
				Out.AppendChar(static_cast<TCHAR>(Unit));
			}
		}

		bool ParseString(FString& Out)
		{
			++Pos; // opening quote
			uint32 PendingHigh = 0;
			while (true)
			{
				if (Pos >= Text.Len()) return Fail(TEXT("unterminated string"));
				const TCHAR C = Text[Pos++];
				if (C == '"') break;
				if (C < 0x20) return Fail(TEXT("control character in string"));
				if (C != '\\')
				{
					AppendUnit(Out, static_cast<uint32>(C), PendingHigh);
					continue;
				}
				if (Pos >= Text.Len()) return Fail(TEXT("truncated escape"));
				const TCHAR E = Text[Pos++];
				switch (E)
				{
				case '"': AppendUnit(Out, '"', PendingHigh); break;
				case '\\': AppendUnit(Out, '\\', PendingHigh); break;
				case '/': AppendUnit(Out, '/', PendingHigh); break;
				case 'b': AppendUnit(Out, 0x08, PendingHigh); break;
				case 'f': AppendUnit(Out, 0x0C, PendingHigh); break;
				case 'n': AppendUnit(Out, 0x0A, PendingHigh); break;
				case 'r': AppendUnit(Out, 0x0D, PendingHigh); break;
				case 't': AppendUnit(Out, 0x09, PendingHigh); break;
				case 'u':
				{
					uint32 Unit;
					if (!ReadHex4(Unit)) return false;
					AppendUnit(Out, Unit, PendingHigh);
					break;
				}
				default:
					return Fail(TEXT("invalid escape"));
				}
			}
			if constexpr (sizeof(TCHAR) >= 4)
			{
				if (PendingHigh) Out.AppendChar(static_cast<TCHAR>(0xFFFD));
			}
			return true;
		}

		bool ParseArray(FStarhermitJsonValue& Out, int32 Depth)
		{
			++Pos;
			TArray<FStarhermitJsonValue> Items;
			SkipWhitespace();
			if (Pos < Text.Len() && Text[Pos] == ']')
			{
				++Pos;
				Out = FStarhermitJsonValue::MakeArray(MoveTemp(Items));
				return true;
			}
			while (true)
			{
				SkipWhitespace();
				FStarhermitJsonValue Item;
				if (!ParseValue(Item, Depth + 1)) return false;
				Items.Add(MoveTemp(Item));
				SkipWhitespace();
				if (Pos >= Text.Len()) return Fail(TEXT("unterminated array"));
				const TCHAR C = Text[Pos++];
				if (C == ']') break;
				if (C != ',') return Fail(TEXT("expected ',' or ']'"));
			}
			Out = FStarhermitJsonValue::MakeArray(MoveTemp(Items));
			return true;
		}

		bool ParseObject(FStarhermitJsonValue& Out, int32 Depth)
		{
			++Pos;
			TArray<FStarhermitJsonValue::FMember> Members;
			SkipWhitespace();
			if (Pos < Text.Len() && Text[Pos] == '}')
			{
				++Pos;
				Out = FStarhermitJsonValue::MakeObject(MoveTemp(Members));
				return true;
			}
			while (true)
			{
				SkipWhitespace();
				if (Pos >= Text.Len() || Text[Pos] != '"') return Fail(TEXT("expected a member name"));
				FString Name;
				if (!ParseString(Name)) return false;
				SkipWhitespace();
				if (Pos >= Text.Len() || Text[Pos] != ':') return Fail(TEXT("expected ':'"));
				++Pos;
				SkipWhitespace();
				FStarhermitJsonValue Value;
				if (!ParseValue(Value, Depth + 1)) return false;
				Members.Emplace(MoveTemp(Name), MoveTemp(Value));
				SkipWhitespace();
				if (Pos >= Text.Len()) return Fail(TEXT("unterminated object"));
				const TCHAR C = Text[Pos++];
				if (C == '}') break;
				if (C != ',') return Fail(TEXT("expected ',' or '}'"));
			}
			Out = FStarhermitJsonValue::MakeObject(MoveTemp(Members));
			return true;
		}
	};

	void WriteValue(FStarhermitJsonWriter& Writer, const FStarhermitJsonValue& Value)
	{
		switch (Value.GetKind())
		{
		case EStarhermitJsonKind::Missing:
		case EStarhermitJsonKind::Null:
			Writer.Null();
			break;
		case EStarhermitJsonKind::Bool:
			Writer.Value(Value.AsBool());
			break;
		case EStarhermitJsonKind::Number:
			Writer.RawValue(Value.GetNumberText());
			break;
		case EStarhermitJsonKind::String:
			Writer.Value(Value.AsString());
			break;
		case EStarhermitJsonKind::Array:
			Writer.BeginArray();
			for (const FStarhermitJsonValue& Item : Value.GetItems())
				WriteValue(Writer, Item);
			Writer.EndArray();
			break;
		case EStarhermitJsonKind::Object:
			Writer.BeginObject();
			for (const FStarhermitJsonValue::FMember& Member : Value.GetMembers())
			{
				Writer.Key(Member.Key);
				WriteValue(Writer, Member.Value);
			}
			Writer.EndObject();
			break;
		}
	}
}

// -----------------------------------------------------------------------------------------------
// FStarhermitJsonValue
// -----------------------------------------------------------------------------------------------

FStarhermitJsonValue FStarhermitJsonValue::MakeNull()
{
	FStarhermitJsonValue V;
	V.Kind = EStarhermitJsonKind::Null;
	return V;
}

FStarhermitJsonValue FStarhermitJsonValue::MakeBool(bool bValue)
{
	FStarhermitJsonValue V;
	V.Kind = EStarhermitJsonKind::Bool;
	V.bBool = bValue;
	return V;
}

FStarhermitJsonValue FStarhermitJsonValue::MakeNumber(int64 Value)
{
	return MakeNumberText(FStarhermitText::FromInt64(Value));
}

FStarhermitJsonValue FStarhermitJsonValue::MakeNumber(double Value)
{
	return MakeNumberText(FStarhermitText::FromDouble(Value));
}

FStarhermitJsonValue FStarhermitJsonValue::MakeNumberText(const FString& Text)
{
	FStarhermitJsonValue V;
	V.Kind = EStarhermitJsonKind::Number;
	V.Text = Text;
	return V;
}

FStarhermitJsonValue FStarhermitJsonValue::MakeString(const FString& Value)
{
	FStarhermitJsonValue V;
	V.Kind = EStarhermitJsonKind::String;
	V.Text = Value;
	return V;
}

FStarhermitJsonValue FStarhermitJsonValue::MakeArray(TArray<FStarhermitJsonValue> InItems)
{
	FStarhermitJsonValue V;
	V.Kind = EStarhermitJsonKind::Array;
	V.Items = MakeShared<TArray<FStarhermitJsonValue>>(MoveTemp(InItems));
	return V;
}

FStarhermitJsonValue FStarhermitJsonValue::MakeObject(TArray<FMember> InMembers)
{
	FStarhermitJsonValue V;
	V.Kind = EStarhermitJsonKind::Object;
	V.Members = MakeShared<TArray<FMember>>(MoveTemp(InMembers));
	return V;
}

const FStarhermitJsonValue& FStarhermitJsonValue::Missing()
{
	static const FStarhermitJsonValue Value;
	return Value;
}

const FStarhermitJsonValue& FStarhermitJsonValue::operator[](const TCHAR* Name) const
{
	return (*this)[FString(Name)];
}

const FStarhermitJsonValue& FStarhermitJsonValue::operator[](const FString& Name) const
{
	if (Kind != EStarhermitJsonKind::Object || !Members.IsValid()) return Missing();
	// Last occurrence wins, as System.Text.Json and most readers resolve duplicates.
	for (int32 I = Members->Num() - 1; I >= 0; --I)
	{
		const FMember& Member = (*Members)[I];
		if (Member.Key.Equals(Name, ESearchCase::CaseSensitive)) return Member.Value;
	}
	return Missing();
}

const FStarhermitJsonValue& FStarhermitJsonValue::operator[](int32 Index) const
{
	if (Kind != EStarhermitJsonKind::Array || !Items.IsValid() || !Items->IsValidIndex(Index)) return Missing();
	return (*Items)[Index];
}

int32 FStarhermitJsonValue::Num() const
{
	if (Kind == EStarhermitJsonKind::Array && Items.IsValid()) return Items->Num();
	if (Kind == EStarhermitJsonKind::Object && Members.IsValid()) return Members->Num();
	return 0;
}

const TArray<FStarhermitJsonValue>& FStarhermitJsonValue::GetItems() const
{
	return (Kind == EStarhermitJsonKind::Array && Items.IsValid()) ? *Items : EmptyItems();
}

const TArray<FStarhermitJsonValue::FMember>& FStarhermitJsonValue::GetMembers() const
{
	return (Kind == EStarhermitJsonKind::Object && Members.IsValid()) ? *Members : EmptyMembers();
}

bool FStarhermitJsonValue::HasMember(const FString& Name) const
{
	return !(*this)[Name].IsMissing();
}

FString FStarhermitJsonValue::AsString(const FString& Default) const
{
	return Kind == EStarhermitJsonKind::String ? Text : Default;
}

bool FStarhermitJsonValue::AsBool(bool bDefault) const
{
	return Kind == EStarhermitJsonKind::Bool ? bBool : bDefault;
}

int64 FStarhermitJsonValue::AsInt64(int64 Default) const
{
	int64 Value;
	return TryGetInt64(Value) ? Value : Default;
}

int32 FStarhermitJsonValue::AsInt32(int32 Default) const
{
	int64 Value;
	if (!TryGetInt64(Value) || Value < -2147483647LL - 1 || Value > 2147483647LL) return Default;
	return static_cast<int32>(Value);
}

double FStarhermitJsonValue::AsDouble(double Default) const
{
	double Value;
	return TryGetDouble(Value) ? Value : Default;
}

bool FStarhermitJsonValue::TryGetString(FString& Out) const
{
	if (Kind != EStarhermitJsonKind::String) return false;
	Out = Text;
	return true;
}

bool FStarhermitJsonValue::TryGetBool(bool& bOut) const
{
	if (Kind != EStarhermitJsonKind::Bool) return false;
	bOut = bBool;
	return true;
}

bool FStarhermitJsonValue::TryGetInt64(int64& Out) const
{
	if (Kind == EStarhermitJsonKind::Number || Kind == EStarhermitJsonKind::String)
	{
		if (FStarhermitText::TryParseInt64(Text, Out)) return true;
		if (Kind == EStarhermitJsonKind::Number)
		{
			// "3.0" or "1e3": accept when the value is whole and in range.
			double Value;
			if (FStarhermitText::TryParseDouble(Text, Value) && Value == static_cast<double>(static_cast<int64>(Value)) &&
				Value >= -9.2233720368547758e18 && Value < 9.2233720368547758e18)
			{
				Out = static_cast<int64>(Value);
				return true;
			}
		}
	}
	return false;
}

bool FStarhermitJsonValue::TryGetDouble(double& Out) const
{
	if (Kind == EStarhermitJsonKind::Number || Kind == EStarhermitJsonKind::String)
		return FStarhermitText::TryParseDouble(Text, Out);
	return false;
}

const FString& FStarhermitJsonValue::GetNumberText() const
{
	return Kind == EStarhermitJsonKind::Number ? Text : EmptyString();
}

FString FStarhermitJsonValue::ToJson() const
{
	FStarhermitJsonWriter Writer;
	WriteValue(Writer, *this);
	return Writer.Take();
}

bool FStarhermitJsonValue::Parse(const FString& Text, FStarhermitJsonValue& OutValue, FString* OutError)
{
	FParser Parser(Text);
	FStarhermitJsonValue Parsed;
	if (!Parser.Run(Parsed, OutError)) return false;
	OutValue = MoveTemp(Parsed);
	return true;
}

bool FStarhermitJsonValue::ParseUtf8(const uint8* Data, int32 Count, FStarhermitJsonValue& OutValue, FString* OutError)
{
	// A UTF-8 byte-order mark is tolerated; some proxies add one.
	if (Count >= 3 && Data[0] == 0xEF && Data[1] == 0xBB && Data[2] == 0xBF)
	{
		Data += 3;
		Count -= 3;
	}
	return Parse(FStarhermitText::FromUtf8(Data, Count), OutValue, OutError);
}

bool FStarhermitJsonValue::ParseUtf8(const TArray<uint8>& Bytes, FStarhermitJsonValue& OutValue, FString* OutError)
{
	return ParseUtf8(Bytes.GetData(), Bytes.Num(), OutValue, OutError);
}

bool FStarhermitJsonValue::operator==(const FStarhermitJsonValue& Other) const
{
	if (Kind != Other.Kind) return false;
	switch (Kind)
	{
	case EStarhermitJsonKind::Missing:
	case EStarhermitJsonKind::Null:
		return true;
	case EStarhermitJsonKind::Bool:
		return bBool == Other.bBool;
	case EStarhermitJsonKind::String:
		return Text.Equals(Other.Text, ESearchCase::CaseSensitive);
	case EStarhermitJsonKind::Number:
	{
		int64 A, B;
		if (TryGetInt64(A) && Other.TryGetInt64(B)) return A == B;
		double X, Y;
		if (TryGetDouble(X) && Other.TryGetDouble(Y)) return X == Y;
		return Text.Equals(Other.Text, ESearchCase::CaseSensitive);
	}
	case EStarhermitJsonKind::Array:
	{
		if (Num() != Other.Num()) return false;
		for (int32 I = 0; I < Num(); ++I)
			if (GetItems()[I] != Other.GetItems()[I]) return false;
		return true;
	}
	case EStarhermitJsonKind::Object:
	{
		if (Num() != Other.Num()) return false;
		for (const FMember& Member : GetMembers())
			if (Member.Value != Other[Member.Key]) return false;
		return true;
	}
	}
	return false;
}

// -----------------------------------------------------------------------------------------------
// FStarhermitJsonWriter
// -----------------------------------------------------------------------------------------------

void FStarhermitJsonWriter::BeforeValue()
{
	if (Scopes.Num() == 0) return;
	FScope& Scope = Scopes.Last();
	if (Scope.bObject)
	{
		check(Scope.bAwaitingValue);
		Scope.bAwaitingValue = false;
		return;
	}
	if (!Scope.bFirst) Out.AppendChar(',');
	Scope.bFirst = false;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::BeginObject()
{
	BeforeValue();
	Out.AppendChar('{');
	FScope Scope;
	Scope.bObject = true;
	Scopes.Add(Scope);
	return *this;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::EndObject()
{
	check(Scopes.Num() > 0 && Scopes.Last().bObject);
	Scopes.Pop();
	Out.AppendChar('}');
	return *this;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::BeginArray()
{
	BeforeValue();
	Out.AppendChar('[');
	Scopes.Add(FScope());
	return *this;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::EndArray()
{
	check(Scopes.Num() > 0 && !Scopes.Last().bObject);
	Scopes.Pop();
	Out.AppendChar(']');
	return *this;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::Key(const FString& Name)
{
	check(Scopes.Num() > 0 && Scopes.Last().bObject && !Scopes.Last().bAwaitingValue);
	FScope& Scope = Scopes.Last();
	if (!Scope.bFirst) Out.AppendChar(',');
	Scope.bFirst = false;
	AppendQuoted(Out, Name);
	Out.AppendChar(':');
	Scope.bAwaitingValue = true;
	return *this;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::Value(const FString& Value)
{
	BeforeValue();
	AppendQuoted(Out, Value);
	return *this;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::Value(const TCHAR* Value)
{
	return this->Value(FString(Value));
}

FStarhermitJsonWriter& FStarhermitJsonWriter::Value(bool bValue)
{
	BeforeValue();
	Out.Append(bValue ? TEXT("true") : TEXT("false"));
	return *this;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::Value(int32 Value)
{
	BeforeValue();
	Out.Append(FStarhermitText::FromInt64(Value));
	return *this;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::Value(int64 Value)
{
	BeforeValue();
	Out.Append(FStarhermitText::FromInt64(Value));
	return *this;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::Value(double Value)
{
	BeforeValue();
	Out.Append(FStarhermitText::FromDouble(Value));
	return *this;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::Value(float Value)
{
	return this->Value(static_cast<double>(Value));
}

FStarhermitJsonWriter& FStarhermitJsonWriter::Value(const FDateTime& Utc)
{
	return this->Value(FStarhermitText::ToIso8601(Utc));
}

FStarhermitJsonWriter& FStarhermitJsonWriter::Value(const FStarhermitJsonValue& Value)
{
	WriteValue(*this, Value);
	return *this;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::Null()
{
	BeforeValue();
	Out.Append(TEXT("null"));
	return *this;
}

FStarhermitJsonWriter& FStarhermitJsonWriter::RawValue(const FString& Json)
{
	BeforeValue();
	Out.Append(Json.IsEmpty() ? FString(TEXT("null")) : Json);
	return *this;
}

void FStarhermitJsonWriter::AppendQuoted(FString& Target, const FString& Value)
{
	static const char* Hex = "0123456789abcdef";
	Target.AppendChar('"');
	for (int32 I = 0; I < Value.Len(); ++I)
	{
		const TCHAR C = Value[I];
		switch (C)
		{
		case '"': Target.Append(TEXT("\\\"")); break;
		case '\\': Target.Append(TEXT("\\\\")); break;
		case 0x08: Target.Append(TEXT("\\b")); break;
		case 0x0C: Target.Append(TEXT("\\f")); break;
		case 0x0A: Target.Append(TEXT("\\n")); break;
		case 0x0D: Target.Append(TEXT("\\r")); break;
		case 0x09: Target.Append(TEXT("\\t")); break;
		default:
			if (C < 0x20 || C == 0x2028 || C == 0x2029)
			{
				Target.Append(TEXT("\\u"));
				Target.AppendChar(static_cast<TCHAR>(Hex[(C >> 12) & 0xF]));
				Target.AppendChar(static_cast<TCHAR>(Hex[(C >> 8) & 0xF]));
				Target.AppendChar(static_cast<TCHAR>(Hex[(C >> 4) & 0xF]));
				Target.AppendChar(static_cast<TCHAR>(Hex[C & 0xF]));
			}
			else
			{
				Target.AppendChar(C);
			}
		}
	}
	Target.AppendChar('"');
}

// -----------------------------------------------------------------------------------------------
// Primitive codecs
// -----------------------------------------------------------------------------------------------

void StarhermitReadJson(const FStarhermitJsonValue& Json, FString& Out)
{
	// Ids occasionally arrive as numbers; keep their exact text rather than dropping them.
	if (Json.IsNumber())
		Out = Json.GetNumberText();
	else
		Out = Json.AsString();
}

void StarhermitReadJson(const FStarhermitJsonValue& Json, bool& Out) { Out = Json.AsBool(false); }
void StarhermitReadJson(const FStarhermitJsonValue& Json, int32& Out) { Out = Json.AsInt32(0); }
void StarhermitReadJson(const FStarhermitJsonValue& Json, int64& Out) { Out = Json.AsInt64(0); }
void StarhermitReadJson(const FStarhermitJsonValue& Json, float& Out) { Out = static_cast<float>(Json.AsDouble(0.0)); }
void StarhermitReadJson(const FStarhermitJsonValue& Json, double& Out) { Out = Json.AsDouble(0.0); }

void StarhermitReadJson(const FStarhermitJsonValue& Json, FDateTime& Out)
{
	Out = FDateTime();
	FString Text;
	if (Json.TryGetString(Text))
	{
		FDateTime Parsed;
		if (FStarhermitText::TryParseIso8601(Text, Parsed)) Out = Parsed;
		return;
	}
	int64 Milliseconds;
	if (Json.IsNumber() && Json.TryGetInt64(Milliseconds))
		Out = FStarhermitText::FromUnixMilliseconds(Milliseconds);
}

void StarhermitReadJson(const FStarhermitJsonValue& Json, FStarhermitJsonValue& Out) { Out = Json; }

void StarhermitWriteJson(FStarhermitJsonWriter& Writer, const FString& Value) { Writer.Value(Value); }
void StarhermitWriteJson(FStarhermitJsonWriter& Writer, bool bValue) { Writer.Value(bValue); }
void StarhermitWriteJson(FStarhermitJsonWriter& Writer, int32 Value) { Writer.Value(Value); }
void StarhermitWriteJson(FStarhermitJsonWriter& Writer, int64 Value) { Writer.Value(Value); }
void StarhermitWriteJson(FStarhermitJsonWriter& Writer, float Value) { Writer.Value(Value); }
void StarhermitWriteJson(FStarhermitJsonWriter& Writer, double Value) { Writer.Value(Value); }
void StarhermitWriteJson(FStarhermitJsonWriter& Writer, const FDateTime& Value) { Writer.Value(Value); }
void StarhermitWriteJson(FStarhermitJsonWriter& Writer, const FStarhermitJsonValue& Value) { Writer.Value(Value); }
