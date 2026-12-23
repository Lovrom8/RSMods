#include "../stdafx.h"
#include "NoteJudgedHook.hpp"

namespace {
	// push ebp; mov ebp,esp; and esp,-40h, the same on both builds.
	constexpr unsigned int kStolenBytes = 6;

	// The game's own register use matches __fastcall: hit in CL, player in EDX, note on the stack, ret 4.
	using NoteJudgedFn = void(__fastcall*)(bool hit, void* player, void* note);
	NoteJudgedFn noteJudgedOriginal = nullptr;

	NoteJudgedQueue queue;

	Framework::GameAddress Address(const void* pointer) {
		return static_cast<Framework::GameAddress>(reinterpret_cast<uintptr_t>(pointer));
	}

	void __fastcall OnNoteJudged(bool hit, void* player, void* note) {
		// Read first, in case the game lets go of the note while handling it.
		const auto judged = NoteJudgedReads::Read(MemUtil::LiveMemory(), Address(player), Address(note), hit);

		noteJudgedOriginal(hit, player, note);

		// The game's own hit and miss totals can take another tick to include the note.
		if (judged)
			queue.Push(*judged);
	}
}

bool NoteJudgedHook::Install() {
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

NoteJudgedQueue& NoteJudgedHook::Queue() {
	return queue;
}
