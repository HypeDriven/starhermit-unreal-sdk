// Copyright (c) 2026 Starhermit. MIT License.
#include "Modules/ModuleManager.h"

/** Loads the engine modules the adapters use, so the first request or socket never pays for it. */
class FStarhermitModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FModuleManager::Get().LoadModuleChecked(TEXT("HTTP"));
		FModuleManager::Get().LoadModuleChecked(TEXT("WebSockets"));
	}
};

IMPLEMENT_MODULE(FStarhermitModule, Starhermit)
