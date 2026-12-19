// Every .ini file name in the DLL goes through PathNextToGame (GameFolderPath.hpp), so no site falls back to a path
// relative to the working folder or builds the game folder path its own way.

#include "../TestPaths.h"

#include <exception>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
	namespace fs = std::filesystem;

	void ScanIniNames() {
		const fs::path dll = TestPaths::DllDir();
		const fs::path helper = dll / "GameFolderPath.hpp";
		if (!fs::exists(helper)) {
			ADD_FAILURE() << "DLL folder not found from " << TestPaths::UnitTestsDir().string();
			return;
		}

		int failures = 0;
		int files = 0;
		for (const auto& entry : fs::recursive_directory_iterator(dll)) {
			const fs::path& path = entry.path();
			const std::string relative = path.lexically_relative(dll).generic_string();
			if (!entry.is_regular_file() || (path.extension() != ".cpp" && path.extension() != ".hpp" && path.extension() != ".h")
				|| relative.starts_with("Lib/") || relative.starts_with("Framework/Tests/") || relative.starts_with("ExternalMods/")
				|| relative == "GameFolderPath.hpp" || relative == "RsAsioFiles.hpp")
				continue;

			++files;
			std::ifstream in(path, std::ios::binary);
			std::string line;
			for (int number = 1; std::getline(in, line); ++number) {
				// A literal file name such as "RSMods.ini" or L"RS_ASIO.ini": no spaces, so log text doesn't count.
				for (size_t end = line.find(".ini\""); end != std::string::npos; end = line.find(".ini\"", end + 1)) {
					const size_t open = line.find_last_of("\" \t", end);
					if (open == std::string::npos || line[open] != '"')
						continue;
					const size_t start = open > 0 && line[open - 1] == 'L' ? open - 1 : open;
					const std::string before = line.substr(0, start);
					const std::string call = "PathNextToGame(";
					if (before.size() >= call.size() && before.compare(before.size() - call.size(), call.size(), call) == 0)
						continue;
					++failures;
					ADD_FAILURE() << relative << ":" << number << " uses " << line.substr(start, end + 5 - start)
						<< " directly; pass it to PathNextToGame";
				}
			}
		}

		if (files < 50) {
			ADD_FAILURE() << "scanned only " << files << " files under " << dll.string();
			return;
		}
		EXPECT_EQ(failures, 0) << files << " files name .ini files only through PathNextToGame";
	}
}

TEST(GameFolderPath, IniNamesGoThroughPathNextToGame) {
	try {
		ScanIniNames();
	}
	catch (const std::exception& e) {
		ADD_FAILURE() << e.what();
	}
}
