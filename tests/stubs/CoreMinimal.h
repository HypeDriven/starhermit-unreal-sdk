// Minimal stand-ins for the Unreal Engine core types the Starhermit plugin's engine-independent code
// uses. They exist so that code compiles and is unit-tested with g++/clang on a machine with no
// engine. They ship with nothing.
//
// Rules for these stubs:
//  - Expose only names and signatures that exist in UE 5.x. A method the engine does not have must
//    not appear here, or code that compiles against the stubs will not compile in the editor.
//  - Mirror the engine's semantics where code could depend on them: FString's operator== and
//    TMap<FString, ...> keys are case-INSENSITIVE in UE, so they are here too.
//  - If plugin code needs a new UE API, add its real signature here.
#pragma once

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------------------------
// Primitive types and macros
// ---------------------------------------------------------------------------------------------

using uint8 = std::uint8_t;
using int8 = std::int8_t;
using uint16 = std::uint16_t;
using int16 = std::int16_t;
using uint32 = std::uint32_t;
using int32 = std::int32_t;
using uint64 = std::uint64_t;
using int64 = std::int64_t;
using ANSICHAR = char;
using TCHAR = char16_t;
using UTF8CHAR = unsigned char;

#define TEXT(x) u##x
#define INDEX_NONE (-1)
#define STARHERMIT_API
#define FORCEINLINE inline

#define check(expr) assert(expr)
#define checkf(expr, ...) assert(expr)
#define checkNoEntry() assert(false)
#define ensure(expr) (expr)
#define ensureMsgf(expr, ...) (expr)

// Reflection macros vanish: UHT is what gives them meaning, and the stub build has no UHT.
#define USTRUCT(...)
#define UCLASS(...)
#define UENUM(...)
#define UPROPERTY(...)
#define UFUNCTION(...)
#define UMETA(...)
#define GENERATED_BODY(...)
#define GENERATED_USTRUCT_BODY(...)

template <typename T>
constexpr std::remove_reference_t<T>&& MoveTemp(T&& Value) { return static_cast<std::remove_reference_t<T>&&>(Value); }
template <typename T>
constexpr T&& Forward(std::remove_reference_t<T>& Value) { return static_cast<T&&>(Value); }
template <typename T>
constexpr T&& Forward(std::remove_reference_t<T>&& Value) { return static_cast<T&&>(Value); }

namespace ESearchCase { enum Type { CaseSensitive, IgnoreCase }; }
namespace ESearchDir { enum Type { FromStart, FromEnd }; }

namespace StubDetail
{
	inline TCHAR Lower(TCHAR C) { return (C >= u'A' && C <= u'Z') ? static_cast<TCHAR>(C + 32) : C; }
	inline TCHAR Upper(TCHAR C) { return (C >= u'a' && C <= u'z') ? static_cast<TCHAR>(C - 32) : C; }
	inline std::size_t Length(const TCHAR* S) { std::size_t N = 0; if (S) while (S[N]) ++N; return N; }
}

// ---------------------------------------------------------------------------------------------
// TArray
// ---------------------------------------------------------------------------------------------

template <typename T>
class TArray
{
public:
	using ElementType = T;
	TArray() = default;
	TArray(std::initializer_list<T> Items) : Data(Items) {}
	TArray(const T* Ptr, int32 Count) : Data(Ptr, Ptr + Count) {}

	int32 Num() const { return static_cast<int32>(Data.size()); }
	bool IsEmpty() const { return Data.empty(); }
	bool IsValidIndex(int32 Index) const { return Index >= 0 && Index < Num(); }
	T* GetData() { return Data.data(); }
	const T* GetData() const { return Data.data(); }

	T& operator[](int32 Index) { check(IsValidIndex(Index)); return Data[static_cast<std::size_t>(Index)]; }
	const T& operator[](int32 Index) const { check(IsValidIndex(Index)); return Data[static_cast<std::size_t>(Index)]; }
	T& Last(int32 IndexFromEnd = 0) { return (*this)[Num() - 1 - IndexFromEnd]; }
	const T& Last(int32 IndexFromEnd = 0) const { return (*this)[Num() - 1 - IndexFromEnd]; }

	int32 Add(const T& Item) { Data.push_back(Item); return Num() - 1; }
	int32 Add(T&& Item) { Data.push_back(std::move(Item)); return Num() - 1; }
	template <typename... A> int32 Emplace(A&&... Args) { Data.emplace_back(std::forward<A>(Args)...); return Num() - 1; }
	T& AddDefaulted_GetRef() { Data.emplace_back(); return Data.back(); }
	int32 AddUninitialized(int32 Count = 1) { const int32 Index = Num(); Data.resize(Data.size() + Count); return Index; }
	int32 AddZeroed(int32 Count = 1) { const int32 Index = Num(); Data.resize(Data.size() + Count); return Index; }
	void Append(const TArray& Other) { Data.insert(Data.end(), Other.Data.begin(), Other.Data.end()); }
	void Append(const T* Ptr, int32 Count) { Data.insert(Data.end(), Ptr, Ptr + Count); }
	int32 Insert(const T& Item, int32 Index) { Data.insert(Data.begin() + Index, Item); return Index; }
	void RemoveAt(int32 Index, int32 Count = 1) { check(Index >= 0 && Index + Count <= Num()); Data.erase(Data.begin() + Index, Data.begin() + Index + Count); }
	template <typename P> int32 RemoveAll(P Predicate)
	{
		const int32 Before = Num();
		Data.erase(std::remove_if(Data.begin(), Data.end(), Predicate), Data.end());
		return Before - Num();
	}
	T Pop() { T Item = std::move(Data.back()); Data.pop_back(); return Item; }
	void Reserve(int32 Count) { Data.reserve(static_cast<std::size_t>(Count)); }
	void Reset(int32 NewSize = 0) { Data.clear(); Data.reserve(static_cast<std::size_t>(NewSize)); }
	void Empty(int32 Slack = 0) { Data.clear(); Data.shrink_to_fit(); Data.reserve(static_cast<std::size_t>(Slack)); }
	void SetNum(int32 Count) { Data.resize(static_cast<std::size_t>(Count)); }
	void SetNumUninitialized(int32 Count) { Data.resize(static_cast<std::size_t>(Count)); }
	void Init(const T& Element, int32 Count) { Data.assign(static_cast<std::size_t>(Count), Element); }
	void SetNumZeroed(int32 Count) { Data.assign(static_cast<std::size_t>(Count), T{}); }
	bool Contains(const T& Item) const { return std::find(Data.begin(), Data.end(), Item) != Data.end(); }
	int32 Find(const T& Item) const
	{
		auto It = std::find(Data.begin(), Data.end(), Item);
		return It == Data.end() ? INDEX_NONE : static_cast<int32>(It - Data.begin());
	}
	template <typename P> T* FindByPredicate(P Predicate)
	{
		auto It = std::find_if(Data.begin(), Data.end(), Predicate);
		return It == Data.end() ? nullptr : &*It;
	}
	template <typename P> const T* FindByPredicate(P Predicate) const
	{
		auto It = std::find_if(Data.begin(), Data.end(), Predicate);
		return It == Data.end() ? nullptr : &*It;
	}
	template <typename P> void Sort(P Predicate) { std::sort(Data.begin(), Data.end(), Predicate); }

	bool operator==(const TArray& Other) const { return Data == Other.Data; }
	bool operator!=(const TArray& Other) const { return Data != Other.Data; }

	auto begin() { return Data.begin(); }
	auto end() { return Data.end(); }
	auto begin() const { return Data.begin(); }
	auto end() const { return Data.end(); }

private:
	std::vector<T> Data;
};

// ---------------------------------------------------------------------------------------------
// FString - UTF-16 code units, case-insensitive ==, like the engine's
// ---------------------------------------------------------------------------------------------

class FString
{
public:
	FString() = default;
	FString(const TCHAR* Text) : Data(Text ? Text : u"") {}
	FString(int32 Count, const TCHAR* Text) : Data(Text, static_cast<std::size_t>(Count)) {}
	explicit FString(const std::u16string& Text) : Data(Text) {}

	int32 Len() const { return static_cast<int32>(Data.size()); }
	bool IsEmpty() const { return Data.empty(); }
	const TCHAR* operator*() const { return Data.c_str(); }
	TCHAR& operator[](int32 Index) { check(Index >= 0 && Index < Len()); return Data[static_cast<std::size_t>(Index)]; }
	const TCHAR& operator[](int32 Index) const { check(Index >= 0 && Index < Len()); return Data[static_cast<std::size_t>(Index)]; }
	bool IsValidIndex(int32 Index) const { return Index >= 0 && Index < Len(); }

	void Reserve(int32 Count) { Data.reserve(static_cast<std::size_t>(Count)); }
	void Empty() { Data.clear(); }
	void Reset() { Data.clear(); }

	FString& Append(const FString& Text) { Data += Text.Data; return *this; }
	FString& Append(const TCHAR* Text) { Data += (Text ? Text : u""); return *this; }
	FString& Append(const TCHAR* Text, int32 Count) { Data.append(Text, static_cast<std::size_t>(Count)); return *this; }
	FString& AppendChar(TCHAR C) { Data.push_back(C); return *this; }
	FString& operator+=(const FString& Text) { return Append(Text); }
	FString& operator+=(const TCHAR* Text) { return Append(Text); }

	FString Left(int32 Count) const { return FString(Data.substr(0, Clamp(Count))); }
	FString LeftChop(int32 Count) const { return Left(Len() - Count); }
	FString Right(int32 Count) const { const int32 N = Clamp(Count); return FString(Data.substr(Data.size() - N)); }
	FString RightChop(int32 Count) const { const int32 N = Clamp(Count); return FString(Data.substr(static_cast<std::size_t>(N))); }
	FString Mid(int32 Start, int32 Count = 0x7fffffff) const
	{
		const int32 S = Clamp(Start);
		const int32 Available = Len() - S;
		const int32 N = Count < 0 ? 0 : (Count > Available ? Available : Count);
		return FString(Data.substr(static_cast<std::size_t>(S), static_cast<std::size_t>(N)));
	}

	bool Equals(const FString& Other, ESearchCase::Type Case = ESearchCase::CaseSensitive) const
	{
		if (Case == ESearchCase::CaseSensitive) return Data == Other.Data;
		if (Data.size() != Other.Data.size()) return false;
		for (std::size_t I = 0; I < Data.size(); ++I)
			if (StubDetail::Lower(Data[I]) != StubDetail::Lower(Other.Data[I])) return false;
		return true;
	}
	int32 Compare(const FString& Other, ESearchCase::Type Case = ESearchCase::CaseSensitive) const
	{
		const std::u16string A = Case == ESearchCase::IgnoreCase ? ToLower().Data : Data;
		const std::u16string B = Case == ESearchCase::IgnoreCase ? Other.ToLower().Data : Other.Data;
		return A.compare(B);
	}
	bool StartsWith(const FString& Prefix, ESearchCase::Type Case = ESearchCase::IgnoreCase) const
	{
		return Prefix.Len() <= Len() && Left(Prefix.Len()).Equals(Prefix, Case);
	}
	bool EndsWith(const FString& Suffix, ESearchCase::Type Case = ESearchCase::IgnoreCase) const
	{
		return Suffix.Len() <= Len() && Right(Suffix.Len()).Equals(Suffix, Case);
	}
	int32 Find(const FString& Sub, ESearchCase::Type Case = ESearchCase::IgnoreCase, ESearchDir::Type Dir = ESearchDir::FromStart, int32 StartPosition = INDEX_NONE) const
	{
		const std::u16string Hay = Case == ESearchCase::IgnoreCase ? ToLower().Data : Data;
		const std::u16string Needle = Case == ESearchCase::IgnoreCase ? Sub.ToLower().Data : Sub.Data;
		std::size_t Pos;
		if (Dir == ESearchDir::FromStart)
			Pos = Hay.find(Needle, StartPosition == INDEX_NONE ? 0 : static_cast<std::size_t>(StartPosition));
		else
			Pos = Hay.rfind(Needle, StartPosition == INDEX_NONE ? std::u16string::npos : static_cast<std::size_t>(StartPosition));
		return Pos == std::u16string::npos ? INDEX_NONE : static_cast<int32>(Pos);
	}
	bool Contains(const FString& Sub, ESearchCase::Type Case = ESearchCase::IgnoreCase) const { return Find(Sub, Case) != INDEX_NONE; }
	bool FindChar(TCHAR C, int32& Index) const
	{
		const std::size_t Pos = Data.find(C);
		Index = Pos == std::u16string::npos ? INDEX_NONE : static_cast<int32>(Pos);
		return Index != INDEX_NONE;
	}
	FString ToLower() const { FString R(*this); for (auto& C : R.Data) C = StubDetail::Lower(C); return R; }
	FString ToUpper() const { FString R(*this); for (auto& C : R.Data) C = StubDetail::Upper(C); return R; }
	FString TrimStartAndEnd() const
	{
		std::size_t B = 0, E = Data.size();
		while (B < E && (Data[B] == u' ' || Data[B] == u'\t' || Data[B] == u'\r' || Data[B] == u'\n')) ++B;
		while (E > B && (Data[E - 1] == u' ' || Data[E - 1] == u'\t' || Data[E - 1] == u'\r' || Data[E - 1] == u'\n')) --E;
		return FString(Data.substr(B, E - B));
	}
	bool Split(const FString& InS, FString* LeftS, FString* RightS, ESearchCase::Type Case = ESearchCase::IgnoreCase, ESearchDir::Type Dir = ESearchDir::FromStart) const
	{
		const int32 Index = Find(InS, Case, Dir);
		if (Index == INDEX_NONE) return false;
		if (LeftS) *LeftS = Left(Index);
		if (RightS) *RightS = Mid(Index + InS.Len());
		return true;
	}
	int32 ParseIntoArray(TArray<FString>& Out, const TCHAR* Delimiter, bool bCullEmpty = true) const
	{
		Out.Reset();
		const std::u16string Delim(Delimiter);
		std::size_t Start = 0;
		while (true)
		{
			const std::size_t Pos = Data.find(Delim, Start);
			const std::u16string Piece = Data.substr(Start, Pos == std::u16string::npos ? std::u16string::npos : Pos - Start);
			if (!bCullEmpty || !Piece.empty()) Out.Add(FString(Piece));
			if (Pos == std::u16string::npos) break;
			Start = Pos + Delim.size();
		}
		return Out.Num();
	}

	static FString FromInt(int32 Value)
	{
		const std::string S = std::to_string(Value);
		return FString(std::u16string(S.begin(), S.end()));
	}
	static FString Chr(TCHAR C) { FString R; R.Data.push_back(C); return R; }

	friend bool operator==(const FString& A, const FString& B) { return A.Equals(B, ESearchCase::IgnoreCase); }
	friend bool operator!=(const FString& A, const FString& B) { return !(A == B); }
	friend bool operator==(const FString& A, const TCHAR* B) { return A.Equals(FString(B), ESearchCase::IgnoreCase); }
	friend bool operator!=(const FString& A, const TCHAR* B) { return !(A == B); }
	friend bool operator<(const FString& A, const FString& B) { return A.Compare(B, ESearchCase::IgnoreCase) < 0; }

	friend FString operator+(const FString& A, const FString& B) { FString R(A); R.Data += B.Data; return R; }
	friend FString operator+(const FString& A, const TCHAR* B) { FString R(A); R.Data += B; return R; }
	friend FString operator+(const TCHAR* A, const FString& B) { FString R(A); R.Data += B.Data; return R; }
	friend FString operator+(FString&& A, const FString& B) { A.Data += B.Data; return std::move(A); }
	friend FString operator+(FString&& A, const TCHAR* B) { A.Data += B; return std::move(A); }

	// Stub-only helpers for tests (not engine API): never call these from plugin code.
	std::string StubToUtf8() const
	{
		std::string Out;
		for (std::size_t I = 0; I < Data.size(); ++I)
		{
			uint32 C = Data[I];
			if (C >= 0xD800 && C <= 0xDBFF && I + 1 < Data.size()) { C = 0x10000 + ((C - 0xD800) << 10) + (Data[++I] - 0xDC00); }
			if (C < 0x80) Out.push_back(static_cast<char>(C));
			else if (C < 0x800) { Out.push_back(static_cast<char>(0xC0 | (C >> 6))); Out.push_back(static_cast<char>(0x80 | (C & 0x3F))); }
			else if (C < 0x10000) { Out.push_back(static_cast<char>(0xE0 | (C >> 12))); Out.push_back(static_cast<char>(0x80 | ((C >> 6) & 0x3F))); Out.push_back(static_cast<char>(0x80 | (C & 0x3F))); }
			else { Out.push_back(static_cast<char>(0xF0 | (C >> 18))); Out.push_back(static_cast<char>(0x80 | ((C >> 12) & 0x3F))); Out.push_back(static_cast<char>(0x80 | ((C >> 6) & 0x3F))); Out.push_back(static_cast<char>(0x80 | (C & 0x3F))); }
		}
		return Out;
	}
	const std::u16string& StubData() const { return Data; }

private:
	int32 Clamp(int32 Count) const { return Count < 0 ? 0 : (Count > Len() ? Len() : Count); }
	std::u16string Data;
};

inline uint32 GetTypeHash(const FString& S)
{
	return static_cast<uint32>(std::hash<std::u16string>()(S.ToLower().StubData()));
}
inline uint32 GetTypeHash(int32 V) { return static_cast<uint32>(V); }
inline uint32 GetTypeHash(int64 V) { return static_cast<uint32>(V ^ (V >> 32)); }

namespace StubDetail
{
	struct FHash { template <typename K> std::size_t operator()(const K& Key) const { return GetTypeHash(Key); } };
	struct FEq { template <typename K> bool operator()(const K& A, const K& B) const { return A == B; } };
}

// ---------------------------------------------------------------------------------------------
// TPair, TMap, TSet
// ---------------------------------------------------------------------------------------------

template <typename K, typename V>
struct TPair
{
	TPair() = default;
	TPair(K InKey, V InValue) : Key(std::move(InKey)), Value(std::move(InValue)) {}
	K Key;
	V Value;
	bool operator==(const TPair& O) const { return Key == O.Key && Value == O.Value; }
};

template <typename K, typename V>
class TMap
{
public:
	using ElementType = TPair<K, V>;
	int32 Num() const { return Pairs.Num(); }
	bool IsEmpty() const { return Pairs.IsEmpty(); }
	V& Add(const K& Key, const V& Value)
	{
		if (V* Existing = Find(Key)) { *Existing = Value; return *Existing; }
		Pairs.Add(TPair<K, V>(Key, Value));
		return Pairs.Last().Value;
	}
	V& Add(const K& Key, V&& Value)
	{
		if (V* Existing = Find(Key)) { *Existing = std::move(Value); return *Existing; }
		Pairs.Add(TPair<K, V>(Key, std::move(Value)));
		return Pairs.Last().Value;
	}
	V& Add(const K& Key) { return Add(Key, V{}); }
	V& FindOrAdd(const K& Key) { if (V* E = Find(Key)) return *E; return Add(Key, V{}); }
	V* Find(const K& Key)
	{
		for (auto& P : Pairs) if (StubDetail::FEq()(P.Key, Key)) return &P.Value;
		return nullptr;
	}
	const V* Find(const K& Key) const
	{
		for (const auto& P : Pairs) if (StubDetail::FEq()(P.Key, Key)) return &P.Value;
		return nullptr;
	}
	V FindRef(const K& Key) const { const V* F = Find(Key); return F ? *F : V{}; }
	V& FindChecked(const K& Key) { V* F = Find(Key); check(F); return *F; }
	bool Contains(const K& Key) const { return Find(Key) != nullptr; }
	int32 Remove(const K& Key) { return Pairs.RemoveAll([&](const TPair<K, V>& P) { return StubDetail::FEq()(P.Key, Key); }); }
	void Empty() { Pairs.Empty(); }
	void Reset() { Pairs.Reset(); }
	bool operator==(const TMap& O) const { return Pairs == O.Pairs; }
	auto begin() { return Pairs.begin(); }
	auto end() { return Pairs.end(); }
	auto begin() const { return Pairs.begin(); }
	auto end() const { return Pairs.end(); }
private:
	TArray<TPair<K, V>> Pairs;
};

template <typename T>
class TSet
{
public:
	TSet() = default;
	TSet(std::initializer_list<T> Items) { for (const T& I : Items) Add(I); }
	void Add(const T& Item) { if (!Contains(Item)) Items.Add(Item); }
	bool Contains(const T& Item) const
	{
		for (const T& I : Items) if (StubDetail::FEq()(I, Item)) return true;
		return false;
	}
	int32 Num() const { return Items.Num(); }
	auto begin() const { return Items.begin(); }
	auto end() const { return Items.end(); }
private:
	TArray<T> Items;
};

// ---------------------------------------------------------------------------------------------
// TOptional
// ---------------------------------------------------------------------------------------------

template <typename T>
class TOptional
{
public:
	TOptional() = default;
	TOptional(const T& Value) : Value(Value) {}
	TOptional(T&& Value) : Value(std::move(Value)) {}
	bool IsSet() const { return Value.has_value(); }
	explicit operator bool() const { return IsSet(); }
	const T& GetValue() const { check(IsSet()); return *Value; }
	T& GetValue() { check(IsSet()); return *Value; }
	T Get(const T& Default) const { return IsSet() ? *Value : Default; }
	const T* GetPtrOrNull() const { return IsSet() ? &*Value : nullptr; }
	T* GetPtrOrNull() { return IsSet() ? &*Value : nullptr; }
	const T& operator*() const { return GetValue(); }
	T& operator*() { return GetValue(); }
	const T* operator->() const { return &GetValue(); }
	T* operator->() { return &GetValue(); }
	void Reset() { Value.reset(); }
	template <typename... A> T& Emplace(A&&... Args) { Value.emplace(std::forward<A>(Args)...); return *Value; }
	bool operator==(const TOptional& O) const { return Value == O.Value; }
	bool operator!=(const TOptional& O) const { return Value != O.Value; }
private:
	std::optional<T> Value;
};

// ---------------------------------------------------------------------------------------------
// Smart pointers
// ---------------------------------------------------------------------------------------------

template <typename T> class TSharedRef;
template <typename T> class TWeakPtr;

template <typename T>
class TSharedPtr
{
public:
	TSharedPtr() = default;
	TSharedPtr(std::nullptr_t) {}
	explicit TSharedPtr(std::shared_ptr<T> P) : Ptr(std::move(P)) {}
	template <typename U, typename = std::enable_if_t<std::is_convertible_v<U*, T*>>>
	TSharedPtr(const TSharedPtr<U>& O) : Ptr(O.StubGet()) {}
	template <typename U, typename = std::enable_if_t<std::is_convertible_v<U*, T*>>>
	TSharedPtr(const TSharedRef<U>& O) : Ptr(O.StubGet()) {}
	bool IsValid() const { return Ptr != nullptr; }
	explicit operator bool() const { return IsValid(); }
	T* Get() const { return Ptr.get(); }
	T* operator->() const { check(Ptr); return Ptr.get(); }
	T& operator*() const { check(Ptr); return *Ptr; }
	void Reset() { Ptr.reset(); }
	TSharedRef<T> ToSharedRef() const;
	bool operator==(const TSharedPtr& O) const { return Ptr == O.Ptr; }
	bool operator!=(const TSharedPtr& O) const { return Ptr != O.Ptr; }
	bool operator==(std::nullptr_t) const { return Ptr == nullptr; }
	bool operator!=(std::nullptr_t) const { return Ptr != nullptr; }
	const std::shared_ptr<T>& StubGet() const { return Ptr; }
private:
	std::shared_ptr<T> Ptr;
};

template <typename T>
class TSharedRef
{
public:
	explicit TSharedRef(std::shared_ptr<T> P) : Ptr(std::move(P)) { check(Ptr); }
	template <typename U, typename = std::enable_if_t<std::is_convertible_v<U*, T*>>>
	TSharedRef(const TSharedRef<U>& O) : Ptr(O.StubGet()) {}
	T* operator->() const { return Ptr.get(); }
	T& operator*() const { return *Ptr; }
	T& Get() const { return *Ptr; }
	TSharedPtr<T> ToSharedPtr() const { return TSharedPtr<T>(Ptr); }
	bool operator==(const TSharedRef& O) const { return Ptr == O.Ptr; }
	const std::shared_ptr<T>& StubGet() const { return Ptr; }
private:
	std::shared_ptr<T> Ptr;
};

template <typename T>
TSharedRef<T> TSharedPtr<T>::ToSharedRef() const { check(Ptr); return TSharedRef<T>(Ptr); }

template <typename T>
class TWeakPtr
{
public:
	TWeakPtr() = default;
	TWeakPtr(const TSharedPtr<T>& P) : Ptr(P.StubGet()) {}
	TWeakPtr(const TSharedRef<T>& P) : Ptr(P.StubGet()) {}
	template <typename U, typename = std::enable_if_t<std::is_convertible_v<U*, T*>>>
	TWeakPtr(const TSharedRef<U>& P) : Ptr(std::shared_ptr<T>(P.StubGet())) {}
	template <typename U, typename = std::enable_if_t<std::is_convertible_v<U*, T*>>>
	TWeakPtr(const TSharedPtr<U>& P) : Ptr(std::shared_ptr<T>(P.StubGet())) {}
	TSharedPtr<T> Pin() const { return TSharedPtr<T>(Ptr.lock()); }
	bool IsValid() const { return !Ptr.expired(); }
	void Reset() { Ptr.reset(); }
private:
	std::weak_ptr<T> Ptr;
};

template <typename T>
class TSharedFromThis : public std::enable_shared_from_this<T>
{
public:
	TSharedRef<T> AsShared() { return TSharedRef<T>(this->shared_from_this()); }
	TSharedRef<const T> AsShared() const { return TSharedRef<const T>(this->shared_from_this()); }
};

template <typename T, typename... A>
TSharedRef<T> MakeShared(A&&... Args) { return TSharedRef<T>(std::make_shared<T>(std::forward<A>(Args)...)); }

template <typename T>
TSharedRef<T> MakeShareable(T* Raw) { return TSharedRef<T>(std::shared_ptr<T>(Raw)); }

template <typename T, typename U>
TSharedPtr<T> StaticCastSharedPtr(const TSharedPtr<U>& P) { return TSharedPtr<T>(std::static_pointer_cast<T>(P.StubGet())); }

template <typename T, typename U>
TSharedRef<T> StaticCastSharedRef(const TSharedRef<U>& P) { return TSharedRef<T>(std::static_pointer_cast<T>(P.StubGet())); }

template <typename T>
using TUniquePtr = std::unique_ptr<T>;
template <typename T, typename... A>
TUniquePtr<T> MakeUnique(A&&... Args) { return std::make_unique<T>(std::forward<A>(Args)...); }

// ---------------------------------------------------------------------------------------------
// TFunction and delegates
// ---------------------------------------------------------------------------------------------

template <typename Sig>
class TFunction : public std::function<Sig>
{
public:
	using std::function<Sig>::function;
	TFunction() = default;
	TFunction(std::nullptr_t) {}
};

/** Non-owning in the engine; the stub owns, which only matters for lifetime, not for compiling. */
template <typename Sig>
class TFunctionRef : public std::function<Sig>
{
public:
	using std::function<Sig>::function;
};

class FDelegateHandle
{
public:
	FDelegateHandle() = default;
	explicit FDelegateHandle(uint64 InId) : Id(InId) {}
	bool IsValid() const { return Id != 0; }
	void Reset() { Id = 0; }
	bool operator==(const FDelegateHandle& O) const { return Id == O.Id; }
	uint64 StubId() const { return Id; }
private:
	uint64 Id = 0;
};

template <typename... Params>
class TMulticastDelegate
{
public:
	template <typename F>
	FDelegateHandle AddLambda(F&& Fn) { const uint64 Id = ++NextId; Bindings.push_back({Id, std::function<void(Params...)>(std::forward<F>(Fn))}); return FDelegateHandle(Id); }
	template <typename U, typename M>
	FDelegateHandle AddRaw(U* Object, M Method) { return AddLambda([Object, Method](Params... Args) { (Object->*Method)(Args...); }); }
	bool Remove(FDelegateHandle Handle)
	{
		const auto Before = Bindings.size();
		Bindings.erase(std::remove_if(Bindings.begin(), Bindings.end(), [&](const auto& B) { return B.first == Handle.StubId(); }), Bindings.end());
		return Bindings.size() != Before;
	}
	void Clear() { Bindings.clear(); }
	bool IsBound() const { return !Bindings.empty(); }
	template <typename... A>
	void Broadcast(A&&... Args) const
	{
		const auto Copy = Bindings;
		for (const auto& B : Copy) B.second(Args...);
	}
private:
	uint64 NextId = 0;
	std::vector<std::pair<uint64, std::function<void(Params...)>>> Bindings;
};

#define DECLARE_MULTICAST_DELEGATE(Name) using Name = TMulticastDelegate<>
#define DECLARE_MULTICAST_DELEGATE_OneParam(Name, P1) using Name = TMulticastDelegate<P1>
#define DECLARE_MULTICAST_DELEGATE_TwoParams(Name, P1, P2) using Name = TMulticastDelegate<P1, P2>
#define DECLARE_MULTICAST_DELEGATE_ThreeParams(Name, P1, P2, P3) using Name = TMulticastDelegate<P1, P2, P3>

// ---------------------------------------------------------------------------------------------
// FDateTime - 100 ns ticks since 0001-01-01, like the engine's
// ---------------------------------------------------------------------------------------------

class FDateTime
{
public:
	FDateTime() = default;
	explicit FDateTime(int64 InTicks) : Ticks(InTicks) {}
	FDateTime(int32 Year, int32 Month, int32 Day, int32 Hour = 0, int32 Minute = 0, int32 Second = 0, int32 Millisecond = 0)
	{
		check(Validate(Year, Month, Day, Hour, Minute, Second, Millisecond));
		int64 TotalDays = 0;
		for (int32 Y = 1; Y < Year; ++Y) TotalDays += IsLeapYear(Y) ? 366 : 365;
		for (int32 M = 1; M < Month; ++M) TotalDays += DaysInMonth(Year, M);
		TotalDays += Day - 1;
		Ticks = TotalDays * 864000000000LL + Hour * 36000000000LL + Minute * 600000000LL + Second * 10000000LL + Millisecond * 10000LL;
	}
	int64 GetTicks() const { return Ticks; }
	int64 ToUnixTimestamp() const { return (Ticks - UnixEpochTicks()) / 10000000LL; }
	static FDateTime FromUnixTimestamp(int64 Seconds) { return FDateTime(UnixEpochTicks() + Seconds * 10000000LL); }
	static FDateTime MinValue() { return FDateTime(0); }
	static FDateTime UtcNow() { return FDateTime(621355968000000000LL); }
	static bool IsLeapYear(int32 Year) { return (Year % 4 == 0 && Year % 100 != 0) || Year % 400 == 0; }
	static int32 DaysInMonth(int32 Year, int32 Month)
	{
		static const int32 Days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
		return (Month == 2 && IsLeapYear(Year)) ? 29 : Days[Month - 1];
	}
	static bool Validate(int32 Year, int32 Month, int32 Day, int32 Hour, int32 Minute, int32 Second, int32 Millisecond)
	{
		return Year >= 1 && Year <= 9999 && Month >= 1 && Month <= 12 && Day >= 1 && Day <= DaysInMonth(Year, Month) &&
			Hour >= 0 && Hour <= 23 && Minute >= 0 && Minute <= 59 && Second >= 0 && Second <= 59 && Millisecond >= 0 && Millisecond <= 999;
	}
	bool operator==(const FDateTime& O) const { return Ticks == O.Ticks; }
	bool operator!=(const FDateTime& O) const { return Ticks != O.Ticks; }
	bool operator<(const FDateTime& O) const { return Ticks < O.Ticks; }
	bool operator<=(const FDateTime& O) const { return Ticks <= O.Ticks; }
	bool operator>(const FDateTime& O) const { return Ticks > O.Ticks; }
	bool operator>=(const FDateTime& O) const { return Ticks >= O.Ticks; }
private:
	static int64 UnixEpochTicks() { return 621355968000000000LL; }
	int64 Ticks = 0;
};

// ---------------------------------------------------------------------------------------------
// FMath (the handful used)
// ---------------------------------------------------------------------------------------------

struct FMath
{
	template <typename T> static constexpr T Min(T A, T B) { return A < B ? A : B; }
	template <typename T> static constexpr T Max(T A, T B) { return A < B ? B : A; }
	template <typename T> static constexpr T Clamp(T X, T Lo, T Hi) { return X < Lo ? Lo : (X > Hi ? Hi : X); }
	template <typename T> static constexpr T Abs(T A) { return A < 0 ? -A : A; }
};
