#pragma once
#include "EngineStubs.h"
struct FPlatformTime { static double Seconds() { return 0; } };
inline FDateTime StubUtcNow() { return FDateTime(); }
