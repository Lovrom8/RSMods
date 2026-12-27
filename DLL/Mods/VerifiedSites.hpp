#pragma once

#include "../LnpSites.hpp"
#include "../Log.hpp"
#include "../MemUtil.hpp"
#include "../VersioningStruct.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <memory>
#include <span>
#include <sstream>
#include <string>
#include <vector>

// Patch sites that are checked byte for byte before anything is written.
//
// A group is all or nothing: every site, including the ones that are only read (the places a
// hook returns or jumps to), must match the expected bytes of the running build, or nothing is
// written and each mismatch is logged. An unknown executable gets no patches.
//
// Expected bytes are hex text. September 2022 text is exact. Learn & Play text writes a
// relocated 32-bit operand as @RVA (see LnpSites.hpp); a missing Learn & Play text means the
// same bytes as September 2022.
namespace VerifiedSites {
	struct Bytes {
		const char* september2022;
		const char* learnAndPlay = nullptr;
	};

	class Group {
	public:
		explicit Group(const char* tag) : tag_(tag) {}

		// Replaces the checked bytes with a jump to the hook. The hook gets the whole span.
		void Hook(const char* name, uintptr_t address, const Bytes& expected, void* hook) {
			Add(Kind::Jump, name, address, Expand(expected), {}, hook, nullptr);
		}

		// Like Hook, and the game's original code for the span stays callable through the entry
		// written to original. The gateway lives as long as the process.
		void Gateway(const char* name, uintptr_t address, const Bytes& expected, void* hook, void*& original) {
			Add(Kind::Jump, name, address, Expand(expected), {}, hook, &original);
		}

		// Replaces the checked bytes with a call to the stub, which does their work and returns. The call
		// ends the span, so it returns to the first instruction that was left alone.
		void Call(const char* name, uintptr_t address, const Bytes& expected, void* stub) {
			Add(Kind::Call, name, address, Expand(expected), {}, stub, nullptr);
		}

		// Redirects the 32-bit offset of a 6 byte conditional jump to the target.
		void Branch(const char* name, uintptr_t address, const Bytes& expected, void* target) {
			std::vector<unsigned char> bytes = Expand(expected);
			Add(Kind::Branch, name, address, std::move(bytes), {}, target, nullptr);
		}

		// Writes the replacement over the checked bytes.
		void Patch(const char* name, uintptr_t address, const Bytes& expected, std::vector<unsigned char> replacement) {
			Add(Kind::Bytes, name, address, Expand(expected), std::move(replacement), nullptr, nullptr);
		}

		void PatchRaw(const char* name, uintptr_t address, std::vector<unsigned char> expected, std::vector<unsigned char> replacement) {
			Add(Kind::Bytes, name, address, std::move(expected), std::move(replacement), nullptr, nullptr);
		}

		// Checks the bytes of a place the patched code returns or jumps to, and writes nothing.
		void Check(const char* name, uintptr_t address, const Bytes& expected) {
			Add(Kind::Check, name, address, Expand(expected), {}, nullptr, nullptr);
		}

		// False, with nothing changed, if any site is missing or differs, or if the writes fail.
		bool Install(const char* action) {
			if (GameVersion::Current() == Framework::GameVersion::Build::Unknown) {
				LOG_WARNING("(" << tag_ << ") " << action << " left unchanged: unknown game executable" << std::endl);
				return false;
			}
			if (!AllSitesMatch(action))
				return false;

			std::vector<std::vector<unsigned char>> replacements;
			replacements.reserve(sites_.size());
			for (const Site& site : sites_)
				replacements.push_back(Replacement(site));

			// Each set holds up to MaxSites sites. A later set that fails undoes the earlier ones.
			std::vector<MemUtil::PreparedPatchSet*> committed;
			size_t first = 0;
			while (first < sites_.size()) {
				// Never freed: game threads can still be inside a gateway or a hook after a rollback.
				auto* set = new MemUtil::PreparedPatchSet();
				const size_t last = std::min(first + MemUtil::PreparedPatchSet::MaxSites, sites_.size());
				if (!Prepare(*set, first, last, replacements, action)) {
					// Nothing was written or exposed yet, so this one can go.
					delete set;
					Undo(committed, action);
					return false;
				}

				const auto result = set->Commit();
				if (result != MemUtil::PatchResult::Installed) {
					LOG_WARNING("(" << tag_ << ") " << action << " left unchanged at "
						<< (result == MemUtil::PatchResult::RollbackIncomplete ? "an indeterminate patch" : "a refused write")
						<< " near 0x" << std::hex << set->FailureAddress() << std::dec << std::endl);
					if (result == MemUtil::PatchResult::RollbackIncomplete)
						committed.push_back(set);
					Undo(committed, action);
					return false;
				}
				committed.push_back(set);
				first = last;
			}

			for (const Site& site : sites_)
				LogSite(site);
			LOG_INFO("(" << tag_ << ") " << action << " installed, " << sites_.size() << " sites verified" << std::endl);
			return true;
		}

	private:
		enum class Kind { Jump, Call, Branch, Bytes, Check };

		struct Site {
			Kind kind;
			const char* name;
			uintptr_t address;
			std::vector<unsigned char> expected;
			std::vector<unsigned char> replacement;
			void* target;
			void** original;
		};

		std::vector<unsigned char> Expand(const Bytes& text) const {
			const char* chosen = nullptr;
			if (GameVersion::IsSeptember2022())
				chosen = text.september2022;
			else if (GameVersion::IsLearnAndPlay())
				chosen = text.learnAndPlay ? text.learnAndPlay : text.september2022;

			std::vector<unsigned char> bytes;
			if (!chosen || !LnpSites::Expand(chosen, static_cast<uint32_t>(GameVersion::ModuleBase()), bytes))
				bytes.clear();
			return bytes;
		}

		void Add(Kind kind, const char* name, uintptr_t address, std::vector<unsigned char> expected,
			std::vector<unsigned char> replacement, void* target, void** original) {
			sites_.push_back({ kind, name, address, std::move(expected), std::move(replacement), target, original });
		}

		static std::string Hex(std::span<const unsigned char> bytes) {
			std::ostringstream text;
			text << std::hex << std::setfill('0');
			for (size_t i = 0; i < bytes.size(); i++)
				text << (i ? " " : "") << std::setw(2) << static_cast<unsigned int>(bytes[i]);
			return text.str();
		}

		bool AllSitesMatch(const char* action) const {
			bool allMatch = true;
			for (const Site& site : sites_) {
				const bool mapped = site.address != 0 && !site.expected.empty();
				if (!mapped) {
					LOG_WARNING("(" << tag_ << ") " << action << ": " << site.name
						<< " is not available on this build" << std::endl);
					allMatch = false;
					continue;
				}

				if (MemUtil::MatchesBytes(site.address, site.expected))
					continue;

				std::vector<unsigned char> actual(site.expected.size());
				const bool read = MemUtil::TryReadBytes(site.address, actual.data(), actual.size());
				LOG_WARNING("(" << tag_ << ") " << action << ": " << site.name << " at 0x" << std::hex << site.address
					<< std::dec << " expected " << Hex(site.expected) << ", found "
					<< (read ? Hex(actual) : std::string("unreadable memory")) << std::endl);
				allMatch = false;
			}

			if (!allMatch)
				LOG_WARNING("(" << tag_ << ") " << action << " left unchanged" << std::endl);
			return allMatch;
		}

		// Points the 32-bit offset that ends a jump or call at the site's target.
		static void WriteOffset(std::vector<unsigned char>& bytes, size_t position, const Site& site) {
			const uintptr_t nextInstruction = site.address + position + sizeof(uint32_t);
			const uint32_t offset = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(site.target) - nextInstruction);
			memcpy(bytes.data() + position, &offset, sizeof(offset));
		}

		static std::vector<unsigned char> Replacement(const Site& site) {
			constexpr unsigned char kNop = 0x90;
			constexpr size_t kCallLength = 5;
			const size_t length = site.expected.size();
			std::vector<unsigned char> bytes;

			switch (site.kind) {
			case Kind::Jump:
				bytes.assign(length, kNop);
				bytes[0] = 0xE9;
				WriteOffset(bytes, 1, site);
				break;

			case Kind::Call:
				// Left empty when the call doesn't fit, which the patch set refuses.
				if (length < kCallLength)
					break;

				bytes.assign(length, kNop);
				bytes[length - kCallLength] = 0xE8;
				WriteOffset(bytes, length - sizeof(uint32_t), site);
				break;

			case Kind::Branch:
				// A 6 byte conditional jump: keep the two opcode bytes, point the offset at the target.
				bytes = site.expected;
				WriteOffset(bytes, 2, site);
				break;

			case Kind::Bytes:
				bytes = site.replacement;
				break;

			case Kind::Check:
				// Only read, never written.
				break;
			}

			return bytes;
		}

		bool Prepare(MemUtil::PreparedPatchSet& set, size_t first, size_t last,
			const std::vector<std::vector<unsigned char>>& replacements, const char* action) {
			for (size_t i = first; i < last; i++) {
				const Site& site = sites_[i];
				if (site.kind == Kind::Check)
					continue;

				MemUtil::PreparedPatchRequest request{};
				request.address = reinterpret_cast<LPVOID>(site.address);
				request.expectedBytes = site.expected;
				request.length = site.expected.size();
				if (site.kind == Kind::Jump) {
					request.kind = MemUtil::PreparedPatchKind::Jump;
					request.replacementTarget = reinterpret_cast<uintptr_t>(site.target);
					request.captureNativeEntry = site.original != nullptr;
				}
				else {
					request.kind = MemUtil::PreparedPatchKind::Bytes;
					request.replacementBytes = replacements[i];
				}

				if (!set.Append(request)) {
					LOG_WARNING("(" << tag_ << ") " << action << " left unchanged: " << site.name
						<< " could not be prepared" << std::endl);
					return false;
				}
			}

			// Entries are numbered in the order the requests were appended, which skips the checks.
			size_t entry = 0;
			for (size_t i = first; i < last; i++) {
				if (sites_[i].kind == Kind::Check)
					continue;
				if (sites_[i].original)
					*sites_[i].original = set.NativeEntry(entry);
				entry++;
			}
			return true;
		}

		void Undo(const std::vector<MemUtil::PreparedPatchSet*>& committed, const char* action) const {
			for (auto it = committed.rbegin(); it != committed.rend(); ++it) {
				if ((*it)->Rollback() != MemUtil::PatchResult::Original)
					LOG_ERROR("(" << tag_ << ") " << action << " could not be undone completely" << std::endl);
			}
		}

		void LogSite(const Site& site) const {
			const char* verb = site.kind == Kind::Check ? "verified" : "patched";
			LOG_INFO("(" << tag_ << ") " << site.name << " at 0x" << std::hex << site.address << std::dec << " "
				<< verb << " (" << site.expected.size() << " bytes)" << std::endl);
		}

		const char* tag_;
		std::vector<Site> sites_;
	};
}
