#pragma once

#include <filesystem>

// Folders of the checkout, found from this header's own path so the result doesn't depend on the
// current directory or on how deep a case file sits. MSBuild passes full paths, so __FILE__ is absolute.
namespace TestPaths {
	inline std::filesystem::path UnitTestsDir() {
		return std::filesystem::path(__FILE__).parent_path();
	}

	// ...\DLL
	inline std::filesystem::path DllDir() {
		return (UnitTestsDir() / ".." / ".." / "..").lexically_normal();
	}

	// The repository root, holding mods.manifest.json.
	inline std::filesystem::path RepoRoot() {
		return (DllDir() / "..").lexically_normal();
	}
}
