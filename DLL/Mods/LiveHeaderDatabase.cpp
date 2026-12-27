#include "../stdafx.h"
#include "LiveHeaderDatabase.hpp"

#include "../GameJson.hpp"

using LiveHeaderEdits::Entries;
using LiveHeaderEdits::Session;

namespace {
	constexpr char kOwner[] = "LIVE HEADERS";

	// The JSON objects are reference counted; vtable slot 1 releases one reference.
	constexpr std::uintptr_t kReleaseSlot = 4;

	// Set by Resolve. The service global holds the DatabaseService pointer.
	std::uintptr_t g_serviceGlobal = 0;
	std::uintptr_t g_staticDataRoot = 0;
	std::uintptr_t g_internString = 0;
	std::uintptr_t g_releaseInternedString = 0;
	std::uintptr_t g_setString = 0;

	enum class Step { Done, Missing, Faulted };

	bool Resolve() {
		if (!GameVersion::IsSeptember2022() && !GameVersion::IsLearnAndPlay())
			return false;

		const auto serviceLoad = GameVersion::CheckedSite(kOwner, "database service",
			SeptSites::kSwitchToLasFlagCall, LnpSites::kSwitchToLasFlagCall);
		const auto staticDataRoot = GameVersion::CheckedSite(kOwner, "static data root",
			SeptSites::kStaticDataRoot, LnpSites::kStaticDataRoot);
		const auto internString = GameVersion::CheckedSite(kOwner, "intern string",
			SeptSites::kInternString, LnpSites::kInternString);
		const auto releaseInterned = GameVersion::CheckedSite(kOwner, "release interned string",
			SeptSites::kInternedStringRelease, LnpSites::kInternedStringRelease);
		const auto setString = GameVersion::CheckedSite(kOwner, "set string",
			SeptSites::kJsonSetString, LnpSites::kJsonSetString);
		if (!serviceLoad || !staticDataRoot || !internString || !releaseInterned || !setString)
			return false;

		// The Learn a Song flag clear starts with mov eax,[service global].
		std::uint32_t global = 0;
		if (!MemUtil::TryRead(serviceLoad + 1, global) || !global)
			return false;

		g_serviceGlobal = global;
		g_staticDataRoot = staticDataRoot;
		g_internString = internString;
		g_releaseInternedString = releaseInterned;
		g_setString = setString;
		return true;
	}

	void Release(std::uintptr_t object) {
		using ReleaseFn = void(__fastcall*)(std::uintptr_t, void*);
		const auto release = reinterpret_cast<ReleaseFn>(GameJson::Slot(object, kReleaseSlot));
		if (release)
			release(object, nullptr);
	}

	// The game passes the service in EAX and the result slot on the stack; the root comes back with a reference held.
	std::uintptr_t StaticDataRoot(std::uintptr_t service) {
		void* root = nullptr;
		const std::uintptr_t getRoot = g_staticDataRoot;

		__asm {
			lea ecx, root
			push ecx
			mov eax, service
			mov edx, getRoot
			call edx
		}

		return reinterpret_cast<std::uintptr_t>(root);
	}

	// Mirrors the game's own caller (AlphaGameBuiltins::GRMusicService_SetGame): intern the key, set the string,
	// release the value it returns, then destroy the interned key. The setter returns its value through EDI.
	bool SetString(std::uintptr_t object, const char* key, const char* value) {
		void* keySlot = nullptr;
		void* outSlot = nullptr;
		const std::uintptr_t internString = g_internString;
		const std::uintptr_t setString = g_setString;
		const std::uintptr_t releaseKey = g_releaseInternedString;

		__asm {
			lea eax, keySlot
			push eax
			mov ecx, key
			mov edx, internString
			call edx
			push value
			lea eax, keySlot
			push eax
			push object
			lea edi, outSlot
			mov edx, setString
			call edx
		}

		const bool written = outSlot != nullptr;
		Release(reinterpret_cast<std::uintptr_t>(outSlot));
		if (!keySlot)
			return written;

		__asm {
			mov esi, keySlot
			mov edx, releaseKey
			call edx
		}

		return written;
	}

	// Songs.Headers.<id>.Attributes of the static root, or zero.
	std::uintptr_t AttributesOf(std::uintptr_t root, const char* id) {
		const auto songs = GameJson::CallLookup(root, GameJson::kSlotObjectLookup, "Songs");
		const auto headers = GameJson::CallLookup(songs, GameJson::kSlotObjectLookup, "Headers");
		const auto entry = GameJson::CallLookup(headers, GameJson::kSlotObjectLookup, id);
		return GameJson::CallLookup(entry, GameJson::kSlotObjectLookup, "Attributes");
	}

	Step WriteAttributes(std::uintptr_t root, const char* id, const char* const* keys, const char* const* values,
		unsigned count) {
		const auto attributes = AttributesOf(root, id);
		if (!attributes)
			return Step::Missing;

		for (unsigned i = 0; i < count; ++i) {
			if (!SetString(attributes, keys[i], values[i]))
				return Step::Missing;
		}

		return Step::Done;
	}

	Step WriteEntry(const char* id, const char* const* keys, const char* const* values, unsigned count) {
		std::uint32_t service = 0;
		if (!MemUtil::TryRead(g_serviceGlobal, service) || !service)
			return Step::Missing;

		const auto root = StaticDataRoot(service);
		if (!root)
			return Step::Missing;

		const Step step = WriteAttributes(root, id, keys, values, count);
		Release(root);
		return step;
	}

	// A fault inside the game's setter can leave its own locks or references held, so a fault is a Failed write and
	// turns the session off rather than writing again.
	// No C++ objects in a function with __try (C2712): pointers in, a step out.
	Step GuardedWriteEntry(const char* id, const char* const* keys, const char* const* values, unsigned count) {
		__try {
			return WriteEntry(id, keys, values, count);
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return Step::Faulted;
		}
	}

	Session::Write ToWrite(Step step) {
		switch (step) {
		case Step::Done:
			return Session::Write::Done;
		case Step::Missing:
			return Session::Write::Retry;
		default:
			return Session::Write::Failed;
		}
	}

	// A write that finds its entry gone after the preflight is not a retry: the database changed under us.
	Step WriteFields(const std::string& id, const LiveHeaderEdits::Attributes& fields) {
		std::vector<const char*> keys;
		std::vector<const char*> values;
		for (const auto& field : fields) {
			keys.push_back(field.first.c_str());
			values.push_back(field.second.c_str());
		}

		const Step step = GuardedWriteEntry(id.c_str(), keys.data(), values.data(), static_cast<unsigned>(keys.size()));
		return step == Step::Missing ? Step::Faulted : step;
	}
}

bool LiveHeaderDatabase::Available() {
	static const bool available = Resolve();
	return available;
}

Session::Write LiveHeaderDatabase::Write(const Entries& changes) {
	for (const auto& entry : changes) {
		const Step step = GuardedWriteEntry(entry.first.c_str(), nullptr, nullptr, 0);
		if (step != Step::Done)
			return ToWrite(step);
	}

	for (const auto& entry : changes) {
		const Step step = WriteFields(entry.first, entry.second);
		if (step != Step::Done)
			return Session::Write::Failed;
	}

	return Session::Write::Done;
}
