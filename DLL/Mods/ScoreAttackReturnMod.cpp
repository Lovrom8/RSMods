#include "../stdafx.h"
#include "ScoreAttackReturnMod.hpp"
#include "../GameReads/SongSessionReads.hpp"

namespace {
	MemUtil::PreparedPatchSet backStage;
	MemUtil::PatchResult result = MemUtil::PatchResult::Original;
	std::uintptr_t kResume = 0x76DD96;

	// STLport stores short strings in the first 16 bytes of the object.
	struct StageName {
		union {
			const char* data;
			char local[16];
		};
		const char* end;
		const char* limit;

		std::string_view View() const noexcept {
			const char* first = limit == local + sizeof(local) ? local : data;
			return { first, static_cast<size_t>(end - first) };
		}
	};
	static_assert(sizeof(StageName) == 24);

	struct SavedName {
		StageName name;
		char text[80];

		bool Save(std::string_view value) noexcept {
			if (value.empty() || value.size() >= sizeof(text)) return false;

			std::copy(value.begin(), value.end(), text);
			text[value.size()] = 0;
			name.data = text;
			name.end = text + value.size();
			name.limit = text + sizeof(text);
			return true;
		}
	};

	// TransitionStage borrows both names. The caller still owns its original strings.
	struct Transition {
		std::uintptr_t caller;
		void* manager;
		const StageName* id;
	};

	struct Origin {
		SavedName id;
		SavedName alias;
		bool ready;

		void Save(const Transition& transition, std::string_view target) noexcept {
			ready = id.Save(transition.id->View()) && alias.Save(target);
		}

		// The names point into their own buffers, so a plain struct copy would point at the source.
		void CopyFrom(const Origin& other) noexcept {
			ready = other.ready && id.Save(other.id.name.View()) && alias.Save(other.alias.name.View());
		}
	};
	// The last LAS and Score Attack song options seen, saved when entered.
	thread_local Origin las{};
	thread_local Origin scoreAttack{};

	// Trips nest (LAS -> Score Attack -> LAS ...): each level remembers the options screen it started from.
	enum class Mode { Las, ScoreAttack };
	struct Trip {
		Mode from;
		Origin origin;
	};
	thread_local Trip trips[4]{};
	thread_local unsigned depth = 0;

	void Open(Mode from, const Origin& origin) noexcept {
		if (!origin.ready) return;
		if (depth == std::size(trips)) {
			for (unsigned i = 1; i < depth; ++i) {
				trips[i - 1].from = trips[i].from;
				trips[i - 1].origin.CopyFrom(trips[i].origin);
			}
			--depth;
		}
		trips[depth].from = from;
		trips[depth].origin.CopyFrom(origin);
		++depth;
	}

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
		const auto transient = SongSessionReads::TransientDatabase(MemUtil::LiveMemory(), 0x13604CC);
		using SetFlag = void(__stdcall*)(std::uintptr_t, int, int);
		if (transient)
			reinterpret_cast<SetFlag>(0x41B9E0)(*transient, 0, value);
	}

	// Mirror UIMenu_SA_SongOptions::SwitchToLas at 0x692F80.
	void ClearScoreAttackFlag() noexcept {
		SetScoreAttackFlag(0);
	}

	void __stdcall Route(Transition& transition, const StageName*& alias) noexcept {
		const auto target = alias->View();
		const auto caller = transition.caller;
		// The game passes short aliases (scoreattack_songs, las_options, main), not the stage names.
		const bool saList = target == "scoreattack_songs";
		Trip* const top = depth ? &trips[depth - 1] : nullptr;

		// LAS song options -> Score Attack. Stock also backs out of a LAS visit opened from Score Attack
		// through this call: then it closes that trip instead of opening a new one.
		if (caller == 0x64497D) {
			if (top && top->from == Mode::ScoreAttack) {
				--depth;
				Record(transition, target, "back in Score Attack from LAS");
			}
			else {
				Open(Mode::Las, las);
				Record(transition, target, "entered Score Attack from LAS");
			}
			scoreAttack.Save(transition, target);
			return;
		}

		// Score Attack song options -> LAS (the stock Learn a Song button), or back to the LAS it came from.
		if (caller == 0x692FC5) {
			if (top && top->from == Mode::Las) {
				--depth;
				Record(transition, target, "back in LAS from Score Attack");
			}
			else {
				Open(Mode::ScoreAttack, scoreAttack);
				Record(transition, target, "entered LAS from Score Attack");
			}
			las.Save(transition, target);
			return;
		}

		// Leaving a Score Attack session that LAS opened (its song list or the main menu) returns to that LAS
		// song. Score Attack's own options screen after a song is part of the session and stays.
		if (top && top->from == Mode::Las && (saList || target == "main")) {
			transition.id = &top->origin.id.name;
			alias = &top->origin.alias.name;
			las.CopyFrom(top->origin);
			--depth;
			ClearScoreAttackFlag();
			Record(transition, target, "return to LAS options");
			return;
		}

		// Leaving a LAS visit that Score Attack opened returns to that Score Attack song. The Learn a Song button
		// cleared the Score Attack flag; the menu constructor at 0x6929D0 sets it again and so does this.
		if (top && top->from == Mode::ScoreAttack && (saList || target == "las_songs" || target == "main")) {
			transition.id = &top->origin.id.name;
			alias = &top->origin.alias.name;
			scoreAttack.CopyFrom(top->origin);
			--depth;
			SetScoreAttackFlag(1);
			Record(transition, target, "return to Score Attack options");
			return;
		}

		if (target == "las_options") {
			las.Save(transition, target);
			Record(transition, target, "saved LAS options");
		}
		else if (target == "scoreattack_options") {
			scoreAttack.Save(transition, target);
			Record(transition, target, "saved Score Attack options");
		}
		else if (target == "main") {
			depth = 0;
			Record(transition, target, "leave");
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

bool ScoreAttackReturnMod::IsEnabled(const Framework::ModContext&) const {
	return GameVersion::IsSeptember2022();
}

void ScoreAttackReturnMod::OnEnabled(Framework::ModContext&) {
	static constexpr std::uint8_t original[]{ 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8 };
	MemUtil::PreparedPatchRequest request{};
	request.address = reinterpret_cast<LPVOID>(0x0076DD90);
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
