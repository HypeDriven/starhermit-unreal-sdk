#pragma once
#include "EngineStubs.h"
class UDeveloperSettings : public UObject { public: virtual FName GetCategoryName() const { return FName(); } };
