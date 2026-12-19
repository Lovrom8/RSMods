// Runs every test case. Suites whose name ends in "Isolated" need a process of their own (static mod
// registrars, the framework's process-wide singletons, patched code), so a plain run starts this executable
// once per isolated suite with a filter for just that suite, runs the rest here meanwhile, then prints each
// child's output in suite order. Children share nothing with each other or with this process, so running
// them side by side changes only the wall-clock time.
// An explicit --gtest_filter runs exactly what it names, in this process.

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#define RSMODS_GETPID _getpid
#else
#include <unistd.h>
#define RSMODS_GETPID getpid
#endif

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

	struct ChildRun {
		std::string suite;
		std::filesystem::path log;
		std::future<int> exitCode;
	};

	ChildRun StartChildProcess(const std::string& self, const std::string& suite) {
		ChildRun run;
		run.suite = suite;
		run.log = std::filesystem::temp_directory_path()
			/ ("RSModsUnitTests-" + std::to_string(RSMODS_GETPID()) + "-" + suite + ".log");

		std::string command = "\"" + self + "\" --gtest_filter=" + suite + ".* > \"" + run.log.string() + "\" 2>&1";

		// cmd.exe strips the outermost quotes of the whole line, so give it a pair to strip.
#if defined(_WIN32)
		command = "\"" + command + "\"";
#endif

		run.exitCode = std::async(std::launch::async, [command] { return std::system(command.c_str()); });
		return run;
	}

	int FinishChildProcess(ChildRun& run) {
		const int exitCode = run.exitCode.get();
		std::cout << "\n[ ISOLATED ] " << run.suite << " (own process)\n";
		std::ifstream log(run.log, std::ios::binary);
		if (log)
			std::cout << log.rdbuf();
		else
			std::cout << "[  FAILED  ] could not read the output of " << run.suite << "\n";
		std::cout << std::flush;
		log.close();
		std::error_code ignored;
		std::filesystem::remove(run.log, ignored);
		return log ? exitCode : 1;
	}
}

int main(int argc, char** argv) {
	testing::InitGoogleTest(&argc, argv);

	const bool plainRun = GTEST_FLAG_GET(filter) == "*" && !GTEST_FLAG_GET(list_tests);
	if (!plainRun)
		return RUN_ALL_TESTS();

	std::vector<ChildRun> children;
	for (const std::string& suite : IsolatedSuites())
		children.push_back(StartChildProcess(argv[0], suite));

	GTEST_FLAG_SET(filter, "-*" + std::string(kIsolatedSuffix) + ".*");
	int result = RUN_ALL_TESTS();

	std::vector<std::string> failedSuites;
	for (ChildRun& child : children) {
		if (FinishChildProcess(child) != 0)
			failedSuites.push_back(child.suite);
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
