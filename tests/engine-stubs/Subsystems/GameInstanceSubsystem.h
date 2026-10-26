#pragma once
#include "EngineStubs.h"
class FSubsystemCollectionBase {};
class UGameInstanceSubsystem : public UObject
{
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) {}
	virtual void Deinitialize() {}
};
