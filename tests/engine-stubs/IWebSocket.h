#pragma once
#include "EngineStubs.h"
class IWebSocket
{
public:
	virtual ~IWebSocket() = default;
	DECLARE_MULTICAST_DELEGATE(FWebSocketConnectedEvent);
	DECLARE_MULTICAST_DELEGATE_OneParam(FWebSocketConnectionErrorEvent, const FString&);
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FWebSocketClosedEvent, int32, const FString&, bool);
	DECLARE_MULTICAST_DELEGATE_OneParam(FWebSocketMessageEvent, const FString&);
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FWebSocketBinaryMessageEvent, const void*, SIZE_T, bool);
	virtual void Connect() = 0;
	virtual void Close(int32 Code = 1000, const FString& Reason = FString()) = 0;
	virtual bool IsConnected() = 0;
	virtual void Send(const FString& Data) = 0;
	virtual void Send(const void* Data, SIZE_T Size, bool bIsBinary = false) = 0;
	virtual FWebSocketConnectedEvent& OnConnected() = 0;
	virtual FWebSocketConnectionErrorEvent& OnConnectionError() = 0;
	virtual FWebSocketClosedEvent& OnClosed() = 0;
	virtual FWebSocketMessageEvent& OnMessage() = 0;
	virtual FWebSocketBinaryMessageEvent& OnBinaryMessage() = 0;
};
