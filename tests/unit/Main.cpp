#include "TestFramework.h"

#include <cmath>
#include <cstring>

int main(int Argc, char** Argv)
{
	const char* Filter = Argc > 1 ? Argv[1] : nullptr;
	int Ran = 0;
	for (const auto& Case : StarhermitTest::Registry())
	{
		const std::string Full = std::string(Case.Suite) + "." + Case.Name;
		if (Filter && Full.find(Filter) == std::string::npos) continue;
		StarhermitTest::Current() = &Case;
		const int Before = StarhermitTest::Failures();
		Case.Body();
		++Ran;
		if (StarhermitTest::Failures() == Before) std::printf("  ok   %s\n", Full.c_str());
	}
	std::printf("%d tests, %d failed checks\n", Ran, StarhermitTest::Failures());
	return StarhermitTest::Failures() == 0 && Ran > 0 ? 0 : 1;
}
