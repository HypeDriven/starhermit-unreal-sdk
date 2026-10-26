// Copyright (c) 2026 Starhermit. MIT License.
#include "Core/StarhermitText.h"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
	constexpr int64 TicksPerSecond = 10000000LL;
	constexpr int64 TicksPerDay = 864000000000LL;
	constexpr int64 UnixEpochTicks = 621355968000000000LL;

	void AppendCodePoint(FString& Out, uint32 CodePoint)
	{
		if (CodePoint > 0x10FFFF || (CodePoint >= 0xD800 && CodePoint <= 0xDFFF))
			CodePoint = 0xFFFD;

		if constexpr (sizeof(TCHAR) >= 4)
		{
			Out.AppendChar(static_cast<TCHAR>(CodePoint));
		}
		else
		{
			if (CodePoint >= 0x10000)
			{
				const uint32 V = CodePoint - 0x10000;
				Out.AppendChar(static_cast<TCHAR>(0xD800 + (V >> 10)));
				Out.AppendChar(static_cast<TCHAR>(0xDC00 + (V & 0x3FF)));
			}
			else
			{
				Out.AppendChar(static_cast<TCHAR>(CodePoint));
			}
		}
	}

	void AppendUtf8(TArray<uint8>& Out, uint32 C)
	{
		if (C < 0x80)
		{
			Out.Add(static_cast<uint8>(C));
		}
		else if (C < 0x800)
		{
			Out.Add(static_cast<uint8>(0xC0 | (C >> 6)));
			Out.Add(static_cast<uint8>(0x80 | (C & 0x3F)));
		}
		else if (C < 0x10000)
		{
			Out.Add(static_cast<uint8>(0xE0 | (C >> 12)));
			Out.Add(static_cast<uint8>(0x80 | ((C >> 6) & 0x3F)));
			Out.Add(static_cast<uint8>(0x80 | (C & 0x3F)));
		}
		else
		{
			Out.Add(static_cast<uint8>(0xF0 | (C >> 18)));
			Out.Add(static_cast<uint8>(0x80 | ((C >> 12) & 0x3F)));
			Out.Add(static_cast<uint8>(0x80 | ((C >> 6) & 0x3F)));
			Out.Add(static_cast<uint8>(0x80 | (C & 0x3F)));
		}
	}

	std::string ToAscii(const FString& Text, bool& bOk)
	{
		std::string Out;
		Out.reserve(static_cast<size_t>(Text.Len()));
		bOk = true;
		for (int32 I = 0; I < Text.Len(); ++I)
		{
			const TCHAR C = Text[I];
			if (C > 0x7F)
			{
				bOk = false;
				return std::string();
			}
			Out.push_back(static_cast<char>(C));
		}
		return Out;
	}

	FString FromAscii(const char* Text)
	{
		FString Out;
		for (const char* P = Text; *P; ++P)
			Out.AppendChar(static_cast<TCHAR>(*P));
		return Out;
	}

	int32 HexValue(TCHAR C)
	{
		if (C >= '0' && C <= '9') return C - '0';
		if (C >= 'a' && C <= 'f') return C - 'a' + 10;
		if (C >= 'A' && C <= 'F') return C - 'A' + 10;
		return -1;
	}

	// Days since 0001-01-01 for a proleptic Gregorian date.
	int64 DaysFromCivil(int64 Year, int64 Month, int64 Day)
	{
		static const int32 CumulativeDays[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
		const int64 Y = Year - 1;
		int64 Days = Y * 365 + Y / 4 - Y / 100 + Y / 400 + CumulativeDays[Month - 1] + (Day - 1);
		const bool bLeap = (Year % 4 == 0 && Year % 100 != 0) || Year % 400 == 0;
		if (bLeap && Month > 2) ++Days;
		return Days;
	}

	void CivilFromDays(int64 Days, int32& Year, int32& Month, int32& Day)
	{
		// Shift to the 0000-03-01 era algorithm (Howard Hinnant's), from day 0 = 0001-01-01.
		int64 Z = Days + 306; // days since 0000-03-01
		const int64 Era = Z / 146097;
		const int64 Doe = Z - Era * 146097;
		const int64 Yoe = (Doe - Doe / 1460 + Doe / 36524 - Doe / 146096) / 365;
		const int64 Doy = Doe - (365 * Yoe + Yoe / 4 - Yoe / 100);
		const int64 Mp = (5 * Doy + 2) / 153;
		Day = static_cast<int32>(Doy - (153 * Mp + 2) / 5 + 1);
		Month = static_cast<int32>(Mp < 10 ? Mp + 3 : Mp - 9);
		Year = static_cast<int32>(Yoe + Era * 400 + (Month <= 2 ? 1 : 0));
	}

	bool ReadDigits(const FString& Text, int32& Pos, int32 Count, int32& Out)
	{
		Out = 0;
		for (int32 I = 0; I < Count; ++I)
		{
			if (Pos >= Text.Len()) return false;
			const TCHAR C = Text[Pos];
			if (C < '0' || C > '9') return false;
			Out = Out * 10 + (C - '0');
			++Pos;
		}
		return true;
	}

	void AppendPadded(FString& Out, int64 Value, int32 Width)
	{
		char Buffer[32];
		std::snprintf(Buffer, sizeof(Buffer), "%0*lld", Width, static_cast<long long>(Value));
		Out.Append(FromAscii(Buffer));
	}
}

TArray<uint8> FStarhermitText::ToUtf8(const FString& Text)
{
	TArray<uint8> Out;
	Out.Reserve(Text.Len());
	for (int32 I = 0; I < Text.Len(); ++I)
	{
		uint32 C = static_cast<uint32>(Text[I]);
		if constexpr (sizeof(TCHAR) == 2)
		{
			if (C >= 0xD800 && C <= 0xDBFF)
			{
				if (I + 1 < Text.Len() && Text[I + 1] >= 0xDC00 && Text[I + 1] <= 0xDFFF)
				{
					C = 0x10000 + ((C - 0xD800) << 10) + (static_cast<uint32>(Text[I + 1]) - 0xDC00);
					++I;
				}
				else
				{
					C = 0xFFFD;
				}
			}
			else if (C >= 0xDC00 && C <= 0xDFFF)
			{
				C = 0xFFFD;
			}
		}
		AppendUtf8(Out, C);
	}
	return Out;
}

FString FStarhermitText::FromUtf8(const uint8* Data, int32 Count)
{
	FString Out;
	Out.Reserve(Count);
	int32 I = 0;
	while (I < Count)
	{
		const uint8 B0 = Data[I];
		if (B0 < 0x80)
		{
			Out.AppendChar(static_cast<TCHAR>(B0));
			++I;
			continue;
		}

		int32 Extra;
		uint32 C;
		uint32 Min;
		if ((B0 & 0xE0) == 0xC0) { Extra = 1; C = B0 & 0x1F; Min = 0x80; }
		else if ((B0 & 0xF0) == 0xE0) { Extra = 2; C = B0 & 0x0F; Min = 0x800; }
		else if ((B0 & 0xF8) == 0xF0) { Extra = 3; C = B0 & 0x07; Min = 0x10000; }
		else
		{
			AppendCodePoint(Out, 0xFFFD);
			++I;
			continue;
		}

		if (I + Extra >= Count)
		{
			AppendCodePoint(Out, 0xFFFD);
			break;
		}

		bool bValid = true;
		for (int32 K = 1; K <= Extra; ++K)
		{
			const uint8 B = Data[I + K];
			if ((B & 0xC0) != 0x80)
			{
				bValid = false;
				break;
			}
			C = (C << 6) | (B & 0x3F);
		}

		if (!bValid || C < Min)
		{
			AppendCodePoint(Out, 0xFFFD);
			++I;
			continue;
		}

		AppendCodePoint(Out, C);
		I += Extra + 1;
	}
	return Out;
}

FString FStarhermitText::FromUtf8(const TArray<uint8>& Bytes)
{
	return FromUtf8(Bytes.GetData(), Bytes.Num());
}

FString FStarhermitText::FromInt64(int64 Value)
{
	char Buffer[32];
	std::snprintf(Buffer, sizeof(Buffer), "%lld", static_cast<long long>(Value));
	return FromAscii(Buffer);
}

FString FStarhermitText::FromDouble(double Value)
{
	if (!std::isfinite(Value))
		return FromAscii("0");

	if (Value == std::floor(Value) && std::fabs(Value) < 9007199254740992.0)
		return FromInt64(static_cast<int64>(Value));

	char Buffer[40];
	for (int32 Precision = 15; Precision <= 17; ++Precision)
	{
		std::snprintf(Buffer, sizeof(Buffer), "%.*g", Precision, Value);
		if (std::strtod(Buffer, nullptr) == Value)
			break;
	}
	return FromAscii(Buffer);
}

bool FStarhermitText::TryParseInt64(const FString& Text, int64& OutValue)
{
	OutValue = 0;
	if (Text.IsEmpty()) return false;

	int32 Pos = 0;
	bool bNegative = false;
	if (Text[0] == '-')
	{
		bNegative = true;
		Pos = 1;
	}
	if (Pos >= Text.Len()) return false;

	uint64 Magnitude = 0;
	const uint64 Limit = bNegative ? 9223372036854775808ULL : 9223372036854775807ULL;
	for (; Pos < Text.Len(); ++Pos)
	{
		const TCHAR C = Text[Pos];
		if (C < '0' || C > '9') return false;
		const uint64 Digit = static_cast<uint64>(C - '0');
		if (Magnitude > (Limit - Digit) / 10) return false;
		Magnitude = Magnitude * 10 + Digit;
	}

	OutValue = bNegative ? static_cast<int64>(0 - Magnitude) : static_cast<int64>(Magnitude);
	return true;
}

bool FStarhermitText::TryParseDouble(const FString& Text, double& OutValue)
{
	OutValue = 0;
	bool bAscii = false;
	const std::string Ascii = ToAscii(Text, bAscii);
	if (!bAscii || Ascii.empty()) return false;

	for (const char C : Ascii)
	{
		if (!((C >= '0' && C <= '9') || C == '-' || C == '+' || C == '.' || C == 'e' || C == 'E'))
			return false;
	}

	char* End = nullptr;
	errno = 0;
	const double Parsed = std::strtod(Ascii.c_str(), &End);
	if (End != Ascii.c_str() + Ascii.size()) return false;
	OutValue = Parsed;
	return true;
}

FString FStarhermitText::UrlEncode(const FString& Text)
{
	static const char* Hex = "0123456789ABCDEF";
	const TArray<uint8> Bytes = ToUtf8(Text);
	FString Out;
	Out.Reserve(Bytes.Num() * 3);
	for (const uint8 B : Bytes)
	{
		const bool bUnreserved = (B >= 'A' && B <= 'Z') || (B >= 'a' && B <= 'z') || (B >= '0' && B <= '9') ||
			B == '-' || B == '_' || B == '.' || B == '~';
		if (bUnreserved)
		{
			Out.AppendChar(static_cast<TCHAR>(B));
		}
		else
		{
			Out.AppendChar('%');
			Out.AppendChar(static_cast<TCHAR>(Hex[B >> 4]));
			Out.AppendChar(static_cast<TCHAR>(Hex[B & 0x0F]));
		}
	}
	return Out;
}

FString FStarhermitText::UrlDecode(const FString& Text)
{
	TArray<uint8> Bytes;
	Bytes.Reserve(Text.Len());
	for (int32 I = 0; I < Text.Len(); ++I)
	{
		const TCHAR C = Text[I];
		if (C == '%' && I + 2 < Text.Len() && HexValue(Text[I + 1]) >= 0 && HexValue(Text[I + 2]) >= 0)
		{
			Bytes.Add(static_cast<uint8>(HexValue(Text[I + 1]) * 16 + HexValue(Text[I + 2])));
			I += 2;
		}
		else if (C == '+')
		{
			Bytes.Add(' ');
		}
		else
		{
			const TArray<uint8> Encoded = ToUtf8(FString::Chr(C));
			Bytes.Append(Encoded);
		}
	}
	return FromUtf8(Bytes);
}

FString FStarhermitText::Base64Encode(const uint8* Data, int32 Count)
{
	static const char* Alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	FString Out;
	Out.Reserve(((Count + 2) / 3) * 4);
	int32 I = 0;
	for (; I + 2 < Count; I += 3)
	{
		const uint32 V = (Data[I] << 16) | (Data[I + 1] << 8) | Data[I + 2];
		Out.AppendChar(Alphabet[(V >> 18) & 63]);
		Out.AppendChar(Alphabet[(V >> 12) & 63]);
		Out.AppendChar(Alphabet[(V >> 6) & 63]);
		Out.AppendChar(Alphabet[V & 63]);
	}
	if (I < Count)
	{
		uint32 V = Data[I] << 16;
		if (I + 1 < Count) V |= Data[I + 1] << 8;
		Out.AppendChar(Alphabet[(V >> 18) & 63]);
		Out.AppendChar(Alphabet[(V >> 12) & 63]);
		Out.AppendChar(I + 1 < Count ? static_cast<TCHAR>(Alphabet[(V >> 6) & 63]) : static_cast<TCHAR>('='));
		Out.AppendChar('=');
	}
	return Out;
}

FString FStarhermitText::Base64Encode(const TArray<uint8>& Bytes)
{
	return Base64Encode(Bytes.GetData(), Bytes.Num());
}

bool FStarhermitText::Base64Decode(const FString& Text, TArray<uint8>& OutBytes)
{
	OutBytes.Reset();
	uint32 Buffer = 0;
	int32 Bits = 0;
	int32 Padding = 0;
	for (int32 I = 0; I < Text.Len(); ++I)
	{
		const TCHAR C = Text[I];
		int32 V;
		if (C >= 'A' && C <= 'Z') V = C - 'A';
		else if (C >= 'a' && C <= 'z') V = C - 'a' + 26;
		else if (C >= '0' && C <= '9') V = C - '0' + 52;
		else if (C == '+' || C == '-') V = 62;
		else if (C == '/' || C == '_') V = 63;
		else if (C == '=')
		{
			++Padding;
			continue;
		}
		else if (C == '\r' || C == '\n' || C == ' ')
		{
			continue;
		}
		else
		{
			return false;
		}

		if (Padding > 0) return false; // data after padding
		Buffer = (Buffer << 6) | static_cast<uint32>(V);
		Bits += 6;
		if (Bits >= 8)
		{
			Bits -= 8;
			OutBytes.Add(static_cast<uint8>((Buffer >> Bits) & 0xFF));
		}
	}
	return Padding <= 2;
}

FString FStarhermitText::HexEncode(const uint8* Data, int32 Count, bool bUpperCase)
{
	const char* Hex = bUpperCase ? "0123456789ABCDEF" : "0123456789abcdef";
	FString Out;
	Out.Reserve(Count * 2);
	for (int32 I = 0; I < Count; ++I)
	{
		Out.AppendChar(static_cast<TCHAR>(Hex[Data[I] >> 4]));
		Out.AppendChar(static_cast<TCHAR>(Hex[Data[I] & 0x0F]));
	}
	return Out;
}

bool FStarhermitText::TryParseIso8601(const FString& Text, FDateTime& OutUtc)
{
	int32 Pos = 0;
	int32 Year, Month, Day, Hour = 0, Minute = 0, Second = 0;
	if (!ReadDigits(Text, Pos, 4, Year)) return false;
	if (Pos >= Text.Len() || Text[Pos++] != '-') return false;
	if (!ReadDigits(Text, Pos, 2, Month)) return false;
	if (Pos >= Text.Len() || Text[Pos++] != '-') return false;
	if (!ReadDigits(Text, Pos, 2, Day)) return false;

	int64 Fraction = 0;
	int64 OffsetMinutes = 0;
	if (Pos < Text.Len())
	{
		if (Text[Pos] != 'T' && Text[Pos] != 't' && Text[Pos] != ' ') return false;
		++Pos;
		if (!ReadDigits(Text, Pos, 2, Hour)) return false;
		if (Pos >= Text.Len() || Text[Pos++] != ':') return false;
		if (!ReadDigits(Text, Pos, 2, Minute)) return false;
		if (Pos < Text.Len() && Text[Pos] == ':')
		{
			++Pos;
			if (!ReadDigits(Text, Pos, 2, Second)) return false;
		}
		if (Pos < Text.Len() && (Text[Pos] == '.' || Text[Pos] == ','))
		{
			++Pos;
			int32 Digits = 0;
			while (Pos < Text.Len() && Text[Pos] >= '0' && Text[Pos] <= '9')
			{
				if (Digits < 7)
				{
					Fraction = Fraction * 10 + (Text[Pos] - '0');
					++Digits;
				}
				++Pos;
			}
			if (Digits == 0) return false;
			for (; Digits < 7; ++Digits) Fraction *= 10;
		}
		if (Pos < Text.Len())
		{
			const TCHAR Zone = Text[Pos++];
			if (Zone == 'Z' || Zone == 'z')
			{
				// UTC.
			}
			else if (Zone == '+' || Zone == '-')
			{
				int32 OffsetHours, OffsetMins = 0;
				if (!ReadDigits(Text, Pos, 2, OffsetHours)) return false;
				if (Pos < Text.Len() && Text[Pos] == ':') ++Pos;
				if (Pos < Text.Len() && !ReadDigits(Text, Pos, 2, OffsetMins)) return false;
				OffsetMinutes = (OffsetHours * 60 + OffsetMins) * (Zone == '-' ? -1 : 1);
			}
			else
			{
				return false;
			}
		}
		if (Pos != Text.Len()) return false;
	}

	if (Year < 1 || Month < 1 || Month > 12 || Day < 1 || Hour > 23 || Minute > 59 || Second > 60)
		return false;
	const bool bLeap = (Year % 4 == 0 && Year % 100 != 0) || Year % 400 == 0;
	static const int32 MonthDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	if (Day > MonthDays[Month - 1] + ((Month == 2 && bLeap) ? 1 : 0))
		return false;
	if (Second == 60) Second = 59; // leap second: clamp rather than fail

	int64 Ticks = DaysFromCivil(Year, Month, Day) * TicksPerDay + (Hour * 3600LL + Minute * 60LL + Second) * TicksPerSecond + Fraction;
	Ticks -= OffsetMinutes * 60LL * TicksPerSecond;
	if (Ticks < 0) return false;
	OutUtc = FDateTime(Ticks);
	return true;
}

FString FStarhermitText::ToIso8601(const FDateTime& Utc)
{
	const int64 Ticks = Utc.GetTicks();
	const int64 Days = Ticks / TicksPerDay;
	int64 Remainder = Ticks % TicksPerDay;
	int32 Year, Month, Day;
	CivilFromDays(Days, Year, Month, Day);

	const int64 Hour = Remainder / (3600LL * TicksPerSecond);
	Remainder %= 3600LL * TicksPerSecond;
	const int64 Minute = Remainder / (60LL * TicksPerSecond);
	Remainder %= 60LL * TicksPerSecond;
	const int64 Second = Remainder / TicksPerSecond;
	int64 Fraction = Remainder % TicksPerSecond;

	FString Out;
	AppendPadded(Out, Year, 4);
	Out.AppendChar('-');
	AppendPadded(Out, Month, 2);
	Out.AppendChar('-');
	AppendPadded(Out, Day, 2);
	Out.AppendChar('T');
	AppendPadded(Out, Hour, 2);
	Out.AppendChar(':');
	AppendPadded(Out, Minute, 2);
	Out.AppendChar(':');
	AppendPadded(Out, Second, 2);
	if (Fraction != 0)
	{
		FString Digits;
		AppendPadded(Digits, Fraction, 7);
		int32 Length = Digits.Len();
		while (Length > 0 && Digits[Length - 1] == '0') --Length;
		Out.AppendChar('.');
		Out.Append(Digits.Left(Length));
	}
	Out.AppendChar('Z');
	return Out;
}

FDateTime FStarhermitText::FromUnixSeconds(int64 Seconds)
{
	return FDateTime(UnixEpochTicks + Seconds * TicksPerSecond);
}

FDateTime FStarhermitText::FromUnixMilliseconds(int64 Milliseconds)
{
	return FDateTime(UnixEpochTicks + Milliseconds * 10000LL);
}

int64 FStarhermitText::ToUnixMilliseconds(const FDateTime& Utc)
{
	return (Utc.GetTicks() - UnixEpochTicks) / 10000LL;
}

FString FStarhermitText::GuidFromDotNetBytes(const uint8* B)
{
	// .NET writes Data1 (uint32), Data2 and Data3 (uint16) little-endian, then 8 bytes as-is.
	const uint8 Ordered[16] = {B[3], B[2], B[1], B[0], B[5], B[4], B[7], B[6], B[8], B[9], B[10], B[11], B[12], B[13], B[14], B[15]};
	const FString Hex = HexEncode(Ordered, 16);
	return Hex.Mid(0, 8) + TEXT("-") + Hex.Mid(8, 4) + TEXT("-") + Hex.Mid(12, 4) + TEXT("-") + Hex.Mid(16, 4) + TEXT("-") + Hex.Mid(20, 12);
}

bool FStarhermitText::GuidToDotNetBytes(const FString& Guid, uint8* OutBytes16)
{
	if (!IsGuid(Guid)) return false;
	uint8 Ordered[16];
	int32 Index = 0;
	for (int32 I = 0; I < Guid.Len(); ++I)
	{
		if (Guid[I] == '-') continue;
		const int32 Hi = HexValue(Guid[I]);
		const int32 Lo = HexValue(Guid[I + 1]);
		Ordered[Index++] = static_cast<uint8>(Hi * 16 + Lo);
		++I;
	}
	const uint8 Layout[16] = {Ordered[3], Ordered[2], Ordered[1], Ordered[0], Ordered[5], Ordered[4], Ordered[7], Ordered[6],
		Ordered[8], Ordered[9], Ordered[10], Ordered[11], Ordered[12], Ordered[13], Ordered[14], Ordered[15]};
	for (int32 I = 0; I < 16; ++I) OutBytes16[I] = Layout[I];
	return true;
}

bool FStarhermitText::IsGuid(const FString& Text)
{
	if (Text.Len() != 36) return false;
	for (int32 I = 0; I < 36; ++I)
	{
		const bool bDash = I == 8 || I == 13 || I == 18 || I == 23;
		if (bDash ? Text[I] != '-' : HexValue(Text[I]) < 0) return false;
	}
	return true;
}

bool FStarhermitText::EqualsIgnoreCase(const FString& A, const FString& B)
{
	return A.Equals(B, ESearchCase::IgnoreCase);
}
