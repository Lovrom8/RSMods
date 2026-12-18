// The RS_ASIO install rule: avrt.dll, RS_ASIO.dll and RS_ASIO.ini under exactly those names.

#include "../../RsAsioFiles.hpp"

#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
	int failures = 0;

	void Check(const char* name, const std::vector<std::string>& files, bool expected, const fs::path& root) {
		const fs::path folder = root / "case";
		std::error_code error;
		fs::remove_all(folder, error);
		fs::create_directories(folder);
		for (const auto& file : files)
			std::ofstream(folder / file).put('x');

		const bool actual = RsAsioFilesInstalled(folder);
		std::cout << (actual == expected ? "  PASS  " : "  FAIL  ") << name << '\n';
		if (actual != expected)
			++failures;
		fs::remove_all(folder, error);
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
}

int main() {
	std::cout << "RsAsioInstalled tests\n";
	const fs::path root = fs::temp_directory_path() / "rsmods_rsasio_installed_tests";
	Check("all three files present", { "avrt.dll", "RS_ASIO.dll", "RS_ASIO.ini" }, true, root);
	if (FolderIgnoresCase(root))
		Check("names match case-insensitively", { "AVRT.DLL", "rs_asio.dll", "rs_asio.INI" }, true, root);
	else
		std::cout << "  SKIP  names match case-insensitively (the temp folder is case-sensitive)\n";
	Check("ini alone is not installed", { "RS_ASIO.ini" }, false, root);
	Check("renamed disabled DLLs plus ini are not installed",
		{ "avrt.dll.rsasiodisabled", "RS_ASIO.dll.rsasiodisabled", "RS_ASIO.ini" }, false, root);
	Check("DLLs without the ini are not installed", { "avrt.dll", "RS_ASIO.dll" }, false, root);
	Check("avrt.dll alone (other software ships one) is not installed", { "avrt.dll" }, false, root);
	Check("RS_ASIO.dll missing", { "avrt.dll", "RS_ASIO.ini" }, false, root);
	Check("avrt.dll missing", { "RS_ASIO.dll", "RS_ASIO.ini" }, false, root);
	Check("empty folder", {}, false, root);

	std::error_code error;
	fs::remove_all(root, error);
	if (failures) {
		std::cout << failures << " RS_ASIO install check(s) failed\n";
		return 1;
	}
	std::cout << "RsAsioInstalled: all checks passed\n";
	return 0;
}
