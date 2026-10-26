#pragma once
#include "EngineStubs.h"
class UGameInstance;
class UWorld : public UObject { public: UGameInstance* GetGameInstance() const; };
