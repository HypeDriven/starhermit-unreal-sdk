#pragma once
#include "EngineStubs.h"
#include "Sockets.h"
enum class EAddressInfoFlags { Default };
namespace ESocketType { enum Type { SOCKTYPE_Datagram }; }
using ESocketTypeStub = ESocketType::Type;
struct FAddressInfoResultData { TSharedRef<FInternetAddr> Address; };
struct FAddressInfoResult { int32 ReturnCode = 0; TArray<FAddressInfoResultData> Results; };
class ISocketSubsystem
{
public:
	static ISocketSubsystem* Get(const FName& Name);
	virtual FAddressInfoResult GetAddressInfo(const TCHAR* HostName, const TCHAR* ServiceName, EAddressInfoFlags Flags, const FName ProtocolTypeName, ESocketType::Type SocketType) = 0;
	virtual FSocket* CreateSocket(const FName& SocketType, const FString& Description, const FName& ProtocolType) = 0;
	virtual void DestroySocket(FSocket* Socket) = 0;
	virtual TSharedRef<FInternetAddr> CreateInternetAddr() = 0;
};
