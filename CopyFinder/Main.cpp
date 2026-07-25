#include <iostream>

import CopyFinderModule;

int ResultRunTests();

auto main([[maybe_unused]] int nargs, [[maybe_unused]] char** args) -> int
{
	if (ResultRunTests())
	{
		std::cout << "Tests failed!" << std::endl;
		return 1;
	}
	// StartProgram(args);
	return 0;
}