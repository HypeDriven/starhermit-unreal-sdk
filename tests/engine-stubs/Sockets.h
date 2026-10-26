#pragma once
#include "EngineStubs.h"
class FInternetAddr
{
public:
	virtual ~FInternetAddr() = default;
	virtual void SetPort(int32) = 0;
	virtual TSharedRef<FInternetAddr> Clone() const = 0;
	virtual FName GetProtocolType() const = 0;
	virtual bool CompareEndpoints(const FInternetAddr&) const = 0;
};
class FSocket
{
public:
	virtual ~FSocket() = default;
	virtual bool Close() = 0;
	virtual bool SetNonBlocking(bool bIsNonBlocking = true) = 0;
	virtual bool SendTo(const uint8* Data, int32 Count, int32& BytesSent, const FInternetAddr& Destination) = 0;
	virtual bool HasPendingData(uint32& PendingDataSize) = 0;
	virtual bool RecvFrom(uint8* Data, int32 BufferSize, int32& BytesRead, FInternetAddr& Source) = 0;
};
