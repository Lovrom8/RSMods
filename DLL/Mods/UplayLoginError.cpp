#include "../stdafx.h"
#include "UplayLoginError.hpp"
#include "../VersioningStruct.h"

#include <atomic>
#include <array>

namespace {
	using namespace UplayLoginError;
	using HandlerFn = void(__thiscall*)(void*, void*, void*, const void*);
	using DialogFn = void(__stdcall*)(void*, const char*);
	HandlerFn handleOriginal{};
	DialogFn showOriginal{};
	const char* unavailable{};
	std::atomic<uint64_t> pending{};

	void __fastcall Handle(void* self, void*, void* first, void* second, const void* fault) {
		const auto base = reinterpret_cast<uintptr_t>(fault);
		unsigned code{}, http{};
		uint64_t value = 0;
		if (fault && MemUtil::TryRead(base + 0x10, code) && MemUtil::TryRead(base + 0x24, http)
			&& http >= 400 && http <= 599 && code <= 999999) {
			value = (uint64_t{GetTickCount()} << 32) | (http << 20) | code;
		}
		pending.store(value);
		handleOriginal(self, first, second, fault);
	}

	void __stdcall Show(void* dialog, const char* original) {
		const auto value = pending.exchange(0);
		const auto timestamp = static_cast<DWORD>(value >> 32);
		if (!value || original != unavailable || GetTickCount() - timestamp > 5000) {
			showOriginal(dialog, original);
			return;
		}
		const auto http = static_cast<unsigned>(value) >> 20;
		const auto code = static_cast<unsigned>(value) & 0xFFFFF;
		char text[192]{};
		if (code)
			sprintf_s(text, "%s\nUbisoft error %u - HTTP %u", Reason(http, code), code, http);
		else
			sprintf_s(text, "%s\nUbisoft - HTTP %u", Reason(http, code), http);
		showOriginal(dialog, text);
	}
}

void UplayLoginError::Install() {
	if (!GameVersion::IsSeptember2022() && !GameVersion::IsLearnAndPlay())
		return;
	const auto handler = GameVersion::CheckedSite("UPLAY", "session error handler",
		SeptSites::kUplaySessionError, LnpSites::kUplaySessionError);
	const auto call = GameVersion::CheckedSite("UPLAY", "login error call",
		SeptSites::kUplayErrorCall, LnpSites::kUplayErrorCall);
	const auto show = GameVersion::CheckedSite("UPLAY", "login error dialog",
		SeptSites::kUplayShowError, LnpSites::kUplayShowError);
	const auto text = GameVersion::CheckedSite("UPLAY", "servers unavailable text",
		SeptSites::kUplayUnavailable, LnpSites::kUplayUnavailable);
	if (!handler || !call || !show || !text)
		return;

	unavailable = reinterpret_cast<const char*>(text);
	showOriginal = reinterpret_cast<DialogFn>(show);
	constexpr unsigned char prologue[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x4C};
	MemUtil::PreparedPatchRequest capture{};
	capture.address = reinterpret_cast<void*>(handler);
	capture.kind = MemUtil::PreparedPatchKind::Jump;
	capture.expectedBytes = prologue;
	capture.length = sizeof(prologue);
	capture.captureNativeEntry = true;
	capture.replacementTarget = reinterpret_cast<uintptr_t>(&Handle);
	MemUtil::PreparedPatchRequest dialog{};
	dialog.address = reinterpret_cast<void*>(call);
	dialog.kind = MemUtil::PreparedPatchKind::Call;
	dialog.expectedTarget = show;
	dialog.replacementTarget = reinterpret_cast<uintptr_t>(&Show);
	dialog.length = 5;

	MemUtil::PreparedPatchSet patches;
	const std::array requests{capture, dialog};
	if (!patches.Prepare(requests))
		return;
	handleOriginal = reinterpret_cast<HandlerFn>(patches.NativeEntry(0));
	if (handleOriginal && patches.Commit() == MemUtil::PatchResult::Installed)
		LOG_INFO("(UPLAY) Login error details installed" << std::endl);
	else
		LOG_WARNING("(UPLAY) Login error hooks could not be installed" << std::endl);
}
