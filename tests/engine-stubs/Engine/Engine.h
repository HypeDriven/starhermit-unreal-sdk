#pragma once
#include "EngineStubs.h"
#include "Engine/World.h"
enum class EGetWorldErrorMode { LogAndReturnNull };
class UEngine : public UObject { public: UWorld* GetWorldFromContextObject(const UObject*, EGetWorldErrorMode) const; };
extern UEngine* GEngine;
