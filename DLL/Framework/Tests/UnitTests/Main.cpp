// Runs every test case. Suites whose name ends in "Isolated" need a process of their own (static mod
// registrars, the framework's process-wide singletons, patched code), so a plain run executes the rest
// here and then starts this executable once per isolated suite with a filter for just that suite.
// An explicit --gtest_filter runs exactly what it names, in this process.

#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace {
	constexpr std::string_view kIsolatedSuffix = "Isolated";

	bool IsIsolated(std::string_view suite) {
		return suite.ends_with(kIsolatedSuffix);
	}

	std::vector<std::string> IsolatedSuites() {
		std::vector<std::string> suites;
		const auto& unitTest = *testing::UnitTest::GetInstance();
		for (int i = 0; i < unitTest.total_test_suite_count(); ++i) {
			const std::string_view name = unitTest.GetTestSuite(i)->name();
			if (IsIsolated(name))
				suites.emplace_back(name);
		}
		return suites;
	}

	int RunInChildProcess(const std::string& self, const std::string& suite) {
		std::string command = "\"" + self + "\" --gtest_filter=" + suite + ".*";

		// cmd.exe strips the outermost quotes of the whole line, so give it a pair to strip.
#if defined(_WIN32)
		command = "\"" + command + "\"";
#endif

		std::cout << "\n[ ISOLATED ] " << suite << " (own process)\n" << std::flush;
		return std::system(command.c_str());
	}
}

int main(int argc, char** argv) {
	testing::InitGoogleTest(&argc, argv);

	const bool plainRun = GTEST_FLAG_GET(filter) == "*" && !GTEST_FLAG_GET(list_tests);
	if (!plainRun)
		return RUN_ALL_TESTS();

	const std::vector<std::string> isolated = IsolatedSuites();
	GTEST_FLAG_SET(filter, "-*" + std::string(kIsolatedSuffix) + ".*");
	int result = RUN_ALL_TESTS();

	std::vector<std::string> failedSuites;
	for (const std::string& suite : isolated) {
		if (RunInChildProcess(argv[0], suite) != 0)
			failedSuites.push_back(suite);
	}

	if (!failedSuites.empty()) {
		std::cout << "\n[  FAILED  ] isolated suites:";
		for (const std::string& suite : failedSuites)
			std::cout << " " << suite;
		std::cout << "\n";
		result = 1;
	}
	return result;
}
