// Runs every test case. Suites whose name ends in "Isolated" need a process of their own (static mod
// registrars, the framework's process-wide singletons, patched code), so a plain run starts this executable
// once per isolated suite with a filter for just that suite, runs the rest here meanwhile, then prints each
// child's output in suite order. Children share nothing with each other or with this process, so running
// them side by side changes only the wall-clock time. A child still running at kChildTimeout is stopped and
// fails its suite, so one hang can't hold the whole run.
// An explicit --gtest_filter runs exactly what it names, in this process.

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <process.h>
#define RSMODS_GETPID _getpid
#else
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#define RSMODS_GETPID getpid
#endif

namespace {
	constexpr std::string_view kIsolatedSuffix = "Isolated";

	// Every isolated suite finishes in about a second; one still running after this is hung.
	constexpr auto kChildTimeout = std::chrono::seconds(30);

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
		std::chrono::steady_clock::time_point deadline;
		bool started = false;
#if defined(_WIN32)
		HANDLE process = nullptr;
#else
		pid_t process = -1;
#endif
	};

#if defined(_WIN32)
	bool Spawn(ChildRun& run, const std::string& self) {
		SECURITY_ATTRIBUTES inheritable{ sizeof(inheritable), nullptr, TRUE };
		const HANDLE log = CreateFileW(run.log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inheritable, CREATE_ALWAYS,
			FILE_ATTRIBUTE_NORMAL, nullptr);
		if (log == INVALID_HANDLE_VALUE)
			return false;

		STARTUPINFOW startup{};
		startup.cb = sizeof(startup);
		startup.dwFlags = STARTF_USESTDHANDLES;
		startup.hStdOutput = log;
		startup.hStdError = log;
		std::wstring command = L"\"" + std::filesystem::path(self).wstring() + L"\" --gtest_filter="
			+ std::filesystem::path(run.suite + ".*").wstring();

		// Children start one at a time and each log is closed right after, so a child inherits only its own.
		PROCESS_INFORMATION process{};
		const bool started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr,
			&startup, &process) != FALSE;
		CloseHandle(log);
		if (!started)
			return false;

		CloseHandle(process.hThread);
		run.process = process.hProcess;
		return true;
	}

	// The child's exit code, or nullopt when it was still running at its deadline and has been stopped.
	std::optional<int> WaitOrStop(ChildRun& run) {
		const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(run.deadline - std::chrono::steady_clock::now());
		const auto waitMs = static_cast<DWORD>(std::max<long long>(left.count(), 0));
		const bool exited = WaitForSingleObject(run.process, waitMs) == WAIT_OBJECT_0;
		if (!exited) {
			TerminateProcess(run.process, 1);
			WaitForSingleObject(run.process, INFINITE);
		}

		DWORD exitCode = 1;
		GetExitCodeProcess(run.process, &exitCode);
		CloseHandle(run.process);
		if (!exited)
			return std::nullopt;

		return static_cast<int>(exitCode);
	}
#else
	bool Spawn(ChildRun& run, const std::string& self) {
		// Built before fork: until exec the child may only make async-signal-safe calls.
		const std::string filter = "--gtest_filter=" + run.suite + ".*";
		const std::string log = run.log.string();

		const pid_t pid = fork();
		if (pid < 0)
			return false;

		if (pid == 0) {
			const int output = open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
			if (output >= 0) {
				dup2(output, STDOUT_FILENO);
				dup2(output, STDERR_FILENO);
			}
			execl(self.c_str(), self.c_str(), filter.c_str(), static_cast<char*>(nullptr));
			_exit(127);
		}

		run.process = pid;
		return true;
	}

	// The child's exit code, or nullopt when it was still running at its deadline and has been stopped.
	std::optional<int> WaitOrStop(ChildRun& run) {
		int status = 0;
		pid_t done = 0;
		while ((done = waitpid(run.process, &status, WNOHANG)) == 0) {
			if (std::chrono::steady_clock::now() >= run.deadline) {
				kill(run.process, SIGKILL);
				waitpid(run.process, &status, 0);
				return std::nullopt;
			}

			std::this_thread::sleep_for(std::chrono::milliseconds(50));
		}

		const bool exitedNormally = done == run.process && WIFEXITED(status);
		return exitedNormally ? WEXITSTATUS(status) : 1;
	}
#endif

	ChildRun StartChildProcess(const std::string& self, const std::string& suite) {
		ChildRun run;
		run.suite = suite;
		run.log = std::filesystem::temp_directory_path()
			/ ("RSModsUnitTests-" + std::to_string(RSMODS_GETPID()) + "-" + suite + ".log");
		run.deadline = std::chrono::steady_clock::now() + kChildTimeout;
		run.started = Spawn(run, self);
		return run;
	}

	int FinishChildProcess(ChildRun& run) {
		std::cout << "\n[ ISOLATED ] " << run.suite << " (own process)\n";
		if (!run.started) {
			std::cout << "[  FAILED  ] could not start " << run.suite << "\n" << std::flush;
			return 1;
		}

		const std::optional<int> exitCode = WaitOrStop(run);
		std::ifstream log(run.log, std::ios::binary);
		if (log)
			std::cout << log.rdbuf();
		else
			std::cout << "[  FAILED  ] could not read the output of " << run.suite << "\n";

		if (!exitCode) {
			const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(kChildTimeout).count();
			std::cout << "\n[  FAILED  ] " << run.suite << " was still running after " << seconds << " s and was stopped\n";
		}

		std::cout << std::flush;
		log.close();
		std::error_code ignored;
		std::filesystem::remove(run.log, ignored);
		return log && exitCode ? *exitCode : 1;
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
