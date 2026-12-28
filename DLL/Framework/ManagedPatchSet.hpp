#pragma once

#include <memory>
#include <span>
#include <utility>

namespace Framework {
	// RAII owner for a PreparedPatchSet that tracks fault state when rollback is incomplete.
	// Once faulted, the set is retained and further Install/Restore calls are refused so the
	// game's bytes are never overwritten over an unknown state.
	template <typename PatchSetT, typename RequestT>
	class BasicManagedPatchSet {
	public:
		using Result = decltype(std::declval<PatchSetT&>().Commit());

		BasicManagedPatchSet() = default;
		~BasicManagedPatchSet() = default;

		BasicManagedPatchSet(const BasicManagedPatchSet&) = delete;
		BasicManagedPatchSet& operator=(const BasicManagedPatchSet&) = delete;

		Result Install(const char* tag, std::span<const RequestT> requests, bool requireThreadExclusion = false) {
			if (faulted_)
				return Result::RollbackIncomplete;
			if (patch_)
				return Result::Installed;

			auto set = std::make_unique<PatchSetT>();
			if (requireThreadExclusion)
				set->RequireThreadExclusion();

			if (!set->Prepare(requests)) {
				set->Report(tag);
				return Result::Original;
			}

			const Result result = set->Commit();
			set->Report(tag);

			if (result == Result::Installed) {
				patch_ = std::move(set);
				return Result::Installed;
			}

			if (result == Result::RollbackIncomplete) {
				patch_ = std::move(set);
				faulted_ = true;
				return Result::RollbackIncomplete;
			}

			return Result::Original;
		}

		Result Restore(const char* tag) {
			if (faulted_)
				return Result::RollbackIncomplete;
			if (!patch_)
				return Result::Original;

			const Result result = patch_->Rollback();
			if (result == Result::Original) {
				patch_.reset();
				return Result::Original;
			}

			patch_->Report(tag);
			faulted_ = true;
			return Result::RollbackIncomplete;
		}

		[[nodiscard]] bool IsInstalled() const noexcept { return patch_ != nullptr && !faulted_; }
		[[nodiscard]] bool IsFaulted() const noexcept { return faulted_; }

	private:
		std::unique_ptr<PatchSetT> patch_;
		bool faulted_ = false;
	};
}
