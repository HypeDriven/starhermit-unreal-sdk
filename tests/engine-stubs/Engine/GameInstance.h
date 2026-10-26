#pragma once
#include "EngineStubs.h"
class UGameInstance : public UObject { public: template <typename T> T* GetSubsystem() const { return nullptr; } };
