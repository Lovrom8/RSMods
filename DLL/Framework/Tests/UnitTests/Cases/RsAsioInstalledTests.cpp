// The RS_ASIO install rule: avrt.dll, RS_ASIO.dll and RS_ASIO.ini under exactly those names.

#include "RsAsioFiles.hpp"
#include "Framework/Tests/UnitTests/TestHelpers.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

namespace {
	namespace fs = std::filesystem;

	testing::AssertionResult Installed(const std::vector<std::string>& files, bool expected, const fs::path& root) {
		const fs::path folder = root / "case";
		std::error_code error;
		fs::remove_all(folder, error);
		fs::create_directories(folder);
		for (const auto& file : files)
			std::ofstream(folder / file).put('x');

		const bool actual = RsAsioFilesInstalled(folder);
		fs::remove_all(folder, error);
		if (actual == expected)
			return testing::AssertionSuccess();
		return testing::AssertionFailure() << "expected " << (expected ? "installed" : "not installed") << ", got "
			<< (actual ? "installed" : "not installed");
	}

	// Windows ignores case in file names, and so does macOS by default; Linux does not.
	bool FolderIgnoresCase(const fs::path& root) {
		const fs::path folder = root / "probe";
		std::error_code error;
		fs::remove_all(folder, error);
		fs::create_directories(folder);
		std::ofstream(folder / "probe.txt").put('x');

		const bool ignoresCase = fs::exists(folder / "PROBE.TXT", error);
		fs::remove_all(folder, error);
		return ignoresCase;
	}

	// One temp folder per process, so parallel runs don't share it.
	class RsAsioInstalled : public testing::Test {
	protected:
		TestHelpers::TempDir dir{ "rsmods_rsasio_installed_tests_" };
		const fs::path& root = dir.Path();
	};

}

TEST_F(RsAsioInstalled, InstallRule) {
	EXPECT_TRUE(Installed({ "avrt.dll", "RS_ASIO.dll", "RS_ASIO.ini" }, true, root)) << "all three files present";
	if (FolderIgnoresCase(root)) {
		EXPECT_TRUE(Installed({ "AVRT.DLL", "rs_asio.dll", "rs_asio.INI" }, true, root)) << "names match case-insensitively";
	}
	else {
		std::cout << "  SKIP  names match case-insensitively (the temp folder is case-sensitive)\n";
	}
	EXPECT_TRUE(Installed({ "RS_ASIO.ini" }, false, root)) << "ini alone is not installed";
	EXPECT_TRUE(Installed({ "avrt.dll.rsasiodisabled", "RS_ASIO.dll.rsasiodisabled", "RS_ASIO.ini" }, false, root))
		<< "renamed disabled DLLs plus ini are not installed";
	EXPECT_TRUE(Installed({ "avrt.dll", "RS_ASIO.dll" }, false, root)) << "DLLs without the ini are not installed";
	EXPECT_TRUE(Installed({ "avrt.dll" }, false, root)) << "avrt.dll alone (other software ships one) is not installed";
	EXPECT_TRUE(Installed({ "avrt.dll", "RS_ASIO.ini" }, false, root)) << "RS_ASIO.dll missing";
	EXPECT_TRUE(Installed({ "RS_ASIO.dll", "RS_ASIO.ini" }, false, root)) << "avrt.dll missing";
	EXPECT_TRUE(Installed({}, false, root)) << "empty folder";
}
