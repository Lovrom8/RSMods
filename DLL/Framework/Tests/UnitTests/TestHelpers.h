#pragma once

// Stand-ins and fixtures more than one case needs. Each case used to carry its own copy.

#include "Framework/CommandTypes.hpp"
#include "Framework/IMod.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace TestHelpers {
	// Stands in for CSimpleIniA: "section|name" -> value. Numbers parse as decimal; text that isn't one reads as 0.
	struct FakeIni {
		std::map<std::string, std::string> entries;

		const char* GetValue(const char* section, const char* name, const char* def) const {
			const auto it = entries.find(std::string(section) + "|" + name);
			return it != entries.end() ? it->second.c_str() : def;
		}

		long GetLongValue(const char* section, const char* name, long def) const {
			const auto it = entries.find(std::string(section) + "|" + name);
			return it != entries.end() ? std::strtol(it->second.c_str(), nullptr, 10) : def;
		}
	};

	// A mod that is nothing but its Id.
	class NamedMod final : public Framework::IMod {
	public:
		explicit NamedMod(std::string id) : id(std::move(id)) {}
		std::string_view Id() const override { return id; }

	private:
		std::string id;
	};

	// A distinct owner pointer that is never dereferenced. Each case keeps its own base, so owners from different
	// cases never compare equal.
	inline const Framework::IMod* FakeOwner(std::uintptr_t base, int n) {
		return reinterpret_cast<const Framework::IMod*>(base + static_cast<std::uintptr_t>(n));
	}

	inline Framework::KeyEvent MakeKeyEvent(unsigned int virtualKey, Framework::KeyEdge edge = Framework::KeyEdge::Up,
		bool control = false, bool repeat = false) {
		Framework::KeyEvent event;
		event.virtualKey = virtualKey;
		event.edge = edge;
		event.control = control;
		event.repeat = repeat;
		return event;
	}

	inline long ProcessId() {
#if defined(_WIN32)
		return static_cast<long>(_getpid());
#else
		return static_cast<long>(getpid());
#endif
	}

	// A fresh, empty folder under the temp folder, named per process so parallel runs don't share it. Deleted with
	// everything in it when the object goes.
	class TempDir {
	public:
		explicit TempDir(const std::string& prefix)
			: path(std::filesystem::temp_directory_path() / (prefix + std::to_string(ProcessId()))) {
			std::error_code error;
			std::filesystem::remove_all(path, error);
			std::filesystem::create_directories(path, error);
		}

		~TempDir() {
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}

		TempDir(const TempDir&) = delete;
		TempDir& operator=(const TempDir&) = delete;

		const std::filesystem::path& Path() const { return path; }

	private:
		std::filesystem::path path;
	};

	// Replaces the file's contents with bytes.
	inline testing::AssertionResult WriteBytes(const std::filesystem::path& file, const std::vector<unsigned char>& bytes) {
		std::ofstream out(file, std::ios::binary | std::ios::trunc);
		out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
		out.close();
		if (!out)
			return testing::AssertionFailure() << "could not write " << file.string();
		return testing::AssertionSuccess();
	}

	// Collects what is written to std::cerr while it lives.
	class CerrCapture {
	public:
		CerrCapture() : previous(std::cerr.rdbuf(captured.rdbuf())) {}
		~CerrCapture() { std::cerr.rdbuf(previous); }

		CerrCapture(const CerrCapture&) = delete;
		CerrCapture& operator=(const CerrCapture&) = delete;

		// The text written so far, which is then forgotten.
		std::string Take() {
			std::string text = captured.str();
			captured.str({});
			captured.clear();
			return text;
		}

	private:
		std::ostringstream captured;
		std::streambuf* previous;
	};
}
