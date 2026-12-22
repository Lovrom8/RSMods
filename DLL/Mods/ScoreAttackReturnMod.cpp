#include "../stdafx.h"
#include "ScoreAttackReturnMod.hpp"
#include "../ScoreAttackReturnPolicy.hpp"
#include "../GameReads/SongSessionReads.hpp"

namespace {
	MemUtil::PreparedPatchSet backStage;
	MemUtil::PatchResult result = MemUtil::PatchResult::Original;
	// The running build's sites, set by ResolveSites. The values are the September 2022 ones.
	std::uintptr_t kEntry = 0x76DD90;
	std::uintptr_t kResume = 0x76DD96;
	// Return addresses of the LAS to Score Attack call and of the Learn a Song button call.
	std::uintptr_t kLasCaller = 0x64497D;
	std::uintptr_t kScoreAttackCaller = 0x692FC5;
	std::uintptr_t kSetFlag = 0x41B9E0;
	std::uintptr_t kTransientRoot = 0x13604CC;

	using namespace ScoreAttackReturnPolicy;
	static_assert(sizeof(StageName) == 24);
	static_assert(offsetof(StageName, end) == 0x10);
	static_assert(offsetof(StageName, limit) == 0x14);
	thread_local State state{};

#ifdef _DEBUG
	struct Decision {
		std::atomic<bool> pending{};
		std::uintptr_t caller;
		char target[80];
		const char* action;
	};

	// The UI thread publishes transitions for the framework tick to log.
	Decision decisions[16]{};
	void Record(const Transition& transition, std::string_view target, const char* action) noexcept {
		static unsigned next = 0;
		auto& event = decisions[next % std::size(decisions)];
		if (event.pending.load()) return;

		event.caller = transition.caller;
		const auto count = target.copy(event.target, sizeof(event.target) - 1);
		event.target[count] = 0;
		event.action = action;
		event.pending.store(true);
		++next;
	}
#else
	void Record(const Transition&, std::string_view, const char*) noexcept {}
#endif

	void SetScoreAttackFlag(int value) noexcept {
		const auto transient = SongSessionReads::TransientDatabase(MemUtil::LiveMemory(), kTransientRoot);
		using SetFlag = void(__stdcall*)(std::uintptr_t, int, int);
		if (transient)
			reinterpret_cast<SetFlag>(kSetFlag)(*transient, 0, value);
	}

	// Mirror UIMenu_SA_SongOptions::SwitchToLas at 0x692F80.
	void ClearScoreAttackFlag() noexcept {
		SetScoreAttackFlag(0);
	}

	void __stdcall Route(Transition& transition, const StageName*& alias) noexcept {
		const auto target = alias->View();
		const auto route = state.Route(transition, target, kLasCaller, kScoreAttackCaller);
		switch (route.action) {
		case Action::RedirectLas:
		case Action::RedirectScoreAttack: {
			const auto& origin = *route.origin;
			transition.id = &origin.id.name;
			alias = &origin.alias.name;
			if (route.flag == 0) {
				ClearScoreAttackFlag();
				Record(transition, target, "return to LAS options");
			}
			else {
				SetScoreAttackFlag(route.flag);
				Record(transition, target, "return to Score Attack options");
			}
			return;
		}
		case Action::OpenLas:
			Record(transition, target, "entered Score Attack from LAS");
			return;
		case Action::CloseScoreAttack:
			Record(transition, target, "back in Score Attack from LAS");
			return;
		case Action::OpenScoreAttack:
			Record(transition, target, "entered LAS from Score Attack");
			return;
		case Action::CloseLas:
			Record(transition, target, "back in LAS from Score Attack");
			return;
		case Action::SaveLas:
			Record(transition, target, "saved LAS options");
			return;
		case Action::SaveScoreAttack:
			Record(transition, target, "saved Score Attack options");
			return;
		case Action::Leave:
			Record(transition, target, "leave");
			return;
		case Action::Pass:
			return;
		}
	}

	// pushad saves the alias (EAX) at +28 and leaves the return address at +32.
	__declspec(naked) void TransitionHook() {
		__asm {
			pushad
			lea eax, [esp + 28]
			lea ecx, [esp + 32]
			push eax
			push ecx
			call Route
			popad
			push ebp
			mov ebp, esp
			and esp, -8
			jmp dword ptr [kResume]
		}
	}
}

namespace {
	// Byte-checks every site of the running build and keeps their addresses. A mismatch is logged and leaves the
	// feature off.
	bool ResolveSites() {
		const auto entry = GameVersion::CheckedSite("SCORE ATTACK RETURN", "stage transition",
			SeptSites::kStageTransition, LnpSites::kStageTransition);
		const auto setFlag = GameVersion::CheckedSite("SCORE ATTACK RETURN", "set game section flag",
			SeptSites::kSetGameSectionFlag, LnpSites::kSetGameSectionFlag);
		const auto flagCall = GameVersion::CheckedSite("SCORE ATTACK RETURN", "Learn a Song flag clear",
			SeptSites::kSwitchToLasFlagCall, LnpSites::kSwitchToLasFlagCall);
		const auto lasCall = GameVersion::CheckedSite("SCORE ATTACK RETURN", "Learn a Song transition",
			SeptSites::kSwitchToLasCall, LnpSites::kSwitchToLasCall);
		const auto scoreAttackCall = GameVersion::CheckedSite("SCORE ATTACK RETURN", "Score Attack transition",
			SeptSites::kLasToScoreAttackCall, LnpSites::kLasToScoreAttackCall);
		if (!entry || !setFlag || !flagCall || !lasCall || !scoreAttackCall)
			return false;

		// The flag clear starts with mov eax,[root], the transient database root. Each call span ends at its
		// transition call, so the return address the hook sees is the span's length from its start.
		kEntry = entry;
		kResume = entry + 6;
		kSetFlag = setFlag;
		kTransientRoot = *reinterpret_cast<const std::uintptr_t*>(flagCall + 1);
		kLasCaller = scoreAttackCall + 34;
		kScoreAttackCaller = lasCall + 33;
		return true;
	}
}

bool ScoreAttackReturnMod::IsEnabled(const Framework::ModContext&) const {
	if (!GameVersion::IsSeptember2022() && !GameVersion::IsLearnAndPlay())
		return false;

	static const bool sitesMatch = ResolveSites();
	return sitesMatch;
}

void ScoreAttackReturnMod::OnEnabled(Framework::ModContext&) {
	static constexpr std::uint8_t original[]{ 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8 };
	MemUtil::PreparedPatchRequest request{};
	request.address = reinterpret_cast<LPVOID>(kEntry);
	request.kind = MemUtil::PreparedPatchKind::Jump;
	request.expectedBytes = original;
	request.replacementTarget = reinterpret_cast<std::uintptr_t>(TransitionHook);
	request.length = sizeof(original);

	backStage.RequireThreadExclusion();
	if (backStage.Prepare({ &request, 1 }))
		result = backStage.Commit();
	backStage.Report("Score Attack return");
	if (result != MemUtil::PatchResult::Installed)
		throw std::runtime_error("Score Attack return could not be installed");
}

void ScoreAttackReturnMod::OnDisabled(Framework::ModContext&) {
	if (result == MemUtil::PatchResult::Original) return;

	result = backStage.Rollback();
	if (result != MemUtil::PatchResult::Original) {
		backStage.Report("Score Attack return");
		return;
	}

	backStage.Reset();
}

#ifdef _DEBUG
void ScoreAttackReturnMod::OnTick(Framework::ModContext&) {
	static unsigned next = 0;
	for (size_t i = 0; i < std::size(decisions); ++i) {
		auto& event = decisions[next % std::size(decisions)];
		if (!event.pending.load()) break;

		LOG_INFO("(Score Attack) caller " << reinterpret_cast<void*>(event.caller - 5)
			<< " target " << event.target << " action " << event.action << std::endl);
		event.pending.store(false);
		++next;
	}
}
#endif

static Framework::ModRegistrar<ScoreAttackReturnMod> _scoreAttackReturnModReg;
