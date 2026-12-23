#include "../stdafx.h"
#include "NoteJudgedHook.hpp"
#include "../SongSession.hpp"

namespace {
	// push ebp; mov ebp,esp; and esp,-40h, the same on both builds.
	constexpr unsigned int kStolenBytes = 6;

	// The game's own register use matches __fastcall: hit in CL, player in EDX, note on the stack, ret 4.
	using NoteJudgedFn = void(__fastcall*)(bool hit, void* player, void* note);
	NoteJudgedFn noteJudgedOriginal = nullptr;

	NoteJudgedQueue queue;
	std::vector<NoteJudgedReads::NoteJudged> latest;

	Framework::GameAddress Address(const void* pointer) {
		return static_cast<Framework::GameAddress>(reinterpret_cast<uintptr_t>(pointer));
	}

	void __fastcall OnNoteJudged(bool hit, void* player, void* note) {
		// Read first, in case the game lets go of the note while handling it.
		auto judged = NoteJudgedReads::Read(MemUtil::LiveMemory(), Address(player), Address(note), hit);
		if (judged)
			judged->playerIndex = SongSession::GetCurrentPlayerPointer(1) == judged->player ? 1 : 0;

		noteJudgedOriginal(hit, player, note);

		// The game's own hit and miss totals can take another tick to include the note.
		if (judged)
			queue.Push(*judged);
	}

	bool Place() {
		const uintptr_t noteJudged = GameVersion::CheckedSite("NOTE JUDGED", "note judged",
			SeptSites::kNoteJudged, LnpSites::kNoteJudged);
		if (!noteJudged)
			return false;

		// Its first call sets up a static, which takes a lock; do that here instead of in the hook.
		MemUtil::LiveMemory();

		MemUtil::PatchResult result = MemUtil::PatchResult::Original;
		MemUtil::TrampHook(reinterpret_cast<PBYTE>(noteJudged), reinterpret_cast<PBYTE>(&OnNoteJudged), kStolenBytes,
			&result, reinterpret_cast<uintptr_t*>(&noteJudgedOriginal));
		return result == MemUtil::PatchResult::Installed;
	}
}

bool NoteJudgedHook::Install() {
	static const bool placed = Place();
	return placed;
}

void NoteJudgedHook::Tick() {
	latest.clear();
	while (const auto note = queue.Pop())
		latest.push_back(*note);

	if (const size_t dropped = queue.TakeDropped())
		LOG_WARNING("(NOTE JUDGED) Dropped " << dropped << " notes" << std::endl);
}

const std::vector<NoteJudgedReads::NoteJudged>& NoteJudgedHook::Latest() {
	return latest;
}
