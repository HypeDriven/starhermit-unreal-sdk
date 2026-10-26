#pragma once
#include "EngineStubs.h"
#include "Interfaces/IHttpResponse.h"
class IHttpRequest;
using FHttpRequestPtr = TSharedPtr<IHttpRequest>;
class FHttpRequestCompleteDelegate
{
public:
	template <typename F> void BindLambda(F&&) {}
};
class IHttpRequest
{
public:
	virtual ~IHttpRequest() = default;
	virtual void SetVerb(const FString&) = 0;
	virtual void SetURL(const FString&) = 0;
	virtual void SetHeader(const FString&, const FString&) = 0;
	virtual void SetContent(const TArray<uint8>&) = 0;
	virtual void SetTimeout(float) = 0;
	virtual bool ProcessRequest() = 0;
	virtual void CancelRequest() = 0;
	virtual FHttpRequestCompleteDelegate& OnProcessRequestComplete() = 0;
};
template <typename T, ESPMode::Type Mode> using TSharedRefMode = TSharedRef<T>;
