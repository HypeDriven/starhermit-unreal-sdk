#pragma once
#include "EngineStubs.h"
class IModuleInterface { public: virtual ~IModuleInterface() = default; virtual void StartupModule() {} virtual void ShutdownModule() {} };
class FModuleManager { public: static FModuleManager& Get(); IModuleInterface& LoadModuleChecked(const FName&); };
#define IMPLEMENT_MODULE(Class, Name) static Class* StubModule_##Name = nullptr;
