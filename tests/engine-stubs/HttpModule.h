#pragma once
#include "EngineStubs.h"
#include "Interfaces/IHttpRequest.h"
// UE: TSharedRef<IHttpRequest, ESPMode::ThreadSafe>; the stub's TSharedRef has one parameter, so the
// check build maps the two-parameter spelling onto it (see check-integration.sh).
class FHttpModule
{
public:
	static FHttpModule& Get();
	TSharedRef<IHttpRequest> CreateRequest();
};
