#pragma once

#include "VersioningStruct.h"
#include "MemUtil.hpp"
#include "SiteText.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

// One byte-checked write inside a span both game builds name. The whole span must match the running build before
// anything is written, and nothing is written on a mismatch. The write goes through MemUtil::PreparedPatchSet.
class DetectionSitePatch {
public:
	static constexpr size_t kMaxBytes = 8;

	// False, with the reason logged, when the span does not match this build or the write was refused.
	bool Install(const char* tag, const char* name, const SeptSites::Span& september, const LnpSites::Span& learnAndPlay,
		size_t offset, std::span<const unsigned char> replacement) {
		if (faulted_)
			return false;
		if (set_)
			return true;
		if (replacement.empty() || replacement.size() > kMaxBytes)
			return false;

		std::vector<unsigned char> expectedStorage;
		const auto request = MemUtil::BytesRequest(tag, name, september, learnAndPlay, offset, replacement,
			expectedStorage);
		if (!request)
			return false;

		length_ = replacement.size();
		std::copy_n(expectedStorage.begin(), length_, expected_.begin());
		std::copy(replacement.begin(), replacement.end(), replacement_.begin());

		auto prepared = std::make_unique<MemUtil::PreparedPatchSet>();
		if (!prepared->Prepare(std::span(&*request, 1))) {
			prepared->Report(tag);
			return false;
		}

		const MemUtil::PatchResult result = prepared->Commit();
		if (result == MemUtil::PatchResult::RollbackIncomplete) {
			prepared->Report(tag);
			set_ = std::move(prepared);
			faulted_ = true;
			return false;
		}
		if (result != MemUtil::PatchResult::Installed) {
			prepared->Report(tag);
			return false;
		}

		set_ = std::move(prepared);
		return true;
	}

	// True when the game's bytes are back, or were never changed. A patch that could not be put back is kept and refuses
	// every later install, so nothing is written over it.
	bool Restore(const char* tag) {
		if (faulted_)
			return false;
		if (!set_)
			return true;
		if (set_->Rollback() != MemUtil::PatchResult::Original) {
			set_->Report(tag);
			faulted_ = true;
			return false;
		}
		set_.reset();
		return true;
	}

	bool Active() const { return set_ != nullptr && !faulted_; }

private:
	std::unique_ptr<MemUtil::PreparedPatchSet> set_;
	std::array<unsigned char, kMaxBytes> expected_{};
	std::array<unsigned char, kMaxBytes> replacement_{};
	size_t length_ = 0;
	bool faulted_ = false;
};
