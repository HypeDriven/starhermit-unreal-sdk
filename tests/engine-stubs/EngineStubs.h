// Declarations of the engine APIs Plugins/Starhermit/.../Integration uses, for tools/check-integration.sh.
// A syntax-only check: these mirror the UE 5.x signatures the adapters call, written from the engine
// headers' documented API. They are weaker evidence than a real engine build - an engine signature
// that differs from what is written here is not caught - and they ship with nothing.
#pragma once
#include "CoreMinimal.h"

using SIZE_T = std::size_t;
#define PLATFORM_SOCKETSUBSYSTEM FName()
#define SE_NO_ERROR 0
#define UE_BUILD_SHIPPING 0
#define PURE_VIRTUAL(Func, ...) { __VA_ARGS__ }

class FName
{
public:
	FName() = default;
	FName(const TCHAR*) {}
};
#define NAME_None FName()
#define NAME_DGram FName(TEXT("DGram"))

enum ELogVerbosityStub { Log, Verbose, Warning, Error, All };
#define DECLARE_LOG_CATEGORY_EXTERN(Name, Default, Compile) extern int Name
#define DEFINE_LOG_CATEGORY(Name) int Name = 0
#define UE_LOG(Category, Verbosity, Format, ...) do { (void)Category; (void)sizeof(Format); } while (0)

template <typename... P> class TStubDynamicMulticast { public: template <typename... A> void Broadcast(A&&...) const {} };
#define DECLARE_DYNAMIC_MULTICAST_DELEGATE(Name) using Name = TStubDynamicMulticast<>
#define DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(Name, T1, N1) using Name = TStubDynamicMulticast<T1>

namespace ESPMode { enum class Type { ThreadSafe }; constexpr Type ThreadSafe = Type::ThreadSafe; }

// --- UObject ---
class UObject { public: virtual ~UObject() = default; };
template <typename T> class TWeakObjectPtr
{
public:
	TWeakObjectPtr() = default;
	TWeakObjectPtr(T* In) : Ptr(In) {}
	template <typename U> TWeakObjectPtr(U* In) : Ptr(In) {}
	T* Get() const { return Ptr; }
	bool IsValid() const { return Ptr != nullptr; }
	T* operator->() const { return Ptr; }
private:
	T* Ptr = nullptr;
};
template <typename T> T* NewObject() { return new T(); }
template <typename T> const T* GetDefault() { static T Value; return &Value; }
