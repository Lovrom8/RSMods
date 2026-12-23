#include "stdafx.h"
#include "GameObjectChanges.hpp"

#include "Framework/ObjectChanges.hpp"
#include "Framework/RenderThreadLog.hpp"
#include "GameReads/ObjectReads.hpp"
#include "MemUtil.hpp"

#include <algorithm>
#include <set>

using Framework::GameAddress;
using Framework::GameObject;
using Framework::ObjectSetting;
using Framework::ObjectValue;

namespace {
	// The game asks this about every object; returning false keeps the object out of the game's own list.
	using ObjectFilter = bool(__cdecl*)(void* object, void* argument);
	using ListObjectsFn = int(__cdecl*)(ObjectFilter filter, void* argument, void* list);
	using ServiceFn = void*(__thiscall*)(void* services, std::uint32_t service);
	using AsServiceFn = bool(__thiscall*)(void* object, std::uint32_t service, void** found);
	using ReadHolderFn = int(__thiscall*)(void* holder, std::uint32_t settingId, void* value);

	// Set on MainThread before the first change is accepted, then only read.
	uintptr_t listObjects = 0;
	uintptr_t settingHolder = 0;
	uintptr_t changeSetting = 0;
	uintptr_t resizeMoving = 0;
	std::atomic<bool> available = false;

	// A colour can carry a fourth number, which is kept as it was.
	using RawValue = std::array<float, 4>;

	const char* NameOf(ObjectSetting setting) {
		switch (setting) {
		case ObjectSetting::Size: return "Scale";
		case ObjectSetting::Position: return "Position";
		case ObjectSetting::Rotation: return "Rotation";
		case ObjectSetting::Color: return "DiffuseColor";
		default: return "AmbientColor";
		}
	}

	bool HasExpectedType(ObjectSetting setting, std::uint32_t type) {
		switch (setting) {
		case ObjectSetting::Size: return type == ObjectReads::kFloatType;
		case ObjectSetting::Position:
		case ObjectSetting::Rotation: return type == ObjectReads::kPointType;
		default: return type == ObjectReads::kColorType || type == ObjectReads::kColorWithAlphaType;
		}
	}

	// The game passes the setting's description in EAX.
	void* HolderOf(void* object, void* description) {
		void* holder = nullptr;
		__asm {
			mov ecx, settingHolder
			mov eax, description
			push object
			call ecx
			mov holder, eax
		}
		return holder;
	}

	// The game passes the object in EDI and the type in ECX. Returns 0 when it took the value.
	int ChangeSetting(void* object, std::uint32_t settingId, std::uint32_t valueType, const void* value) {
		int result = 0;
		__asm {
			mov eax, value
			mov edx, settingId
			mov ecx, valueType
			mov edi, object
			mov esi, changeSetting
			push eax
			push edx
			call esi
			mov result, eax
		}
		return result;
	}

	// The game passes the object in EAX. Also changes the model, which the game never updates from a moving object's
	// settings.
	void ResizeMoving(void* object, float newSize) {
		__asm {
			push newSize
			mov eax, object
			mov ecx, resizeMoving
			call ecx
			add esp, 4
		}
	}

	// The object that knows the id of every setting name, asked for the way the game does.
	void* SettingNames() {
		constexpr std::uint32_t kSettingNamesService = 0x07001001;
		constexpr int kServiceSlot = 15;
		constexpr int kAsServiceSlot = 5;

		// The function that lists the objects starts by loading the game's services: mov ecx, [address].
		constexpr uintptr_t kServicesOperand = 6;
		void* const services = **reinterpret_cast<void***>(listObjects + kServicesOperand);
		void* const object = reinterpret_cast<ServiceFn>((*static_cast<void***>(services))[kServiceSlot])(services, kSettingNamesService);
		if (!object)
			return nullptr;

		void* names = nullptr;
		const auto asService = reinterpret_cast<AsServiceFn>((*static_cast<void***>(object))[kAsServiceSlot]);
		return asService(object, kSettingNamesService, &names) ? names : nullptr;
	}

	bool ReadHolder(void* object, const ObjectReads::Setting& setting, RawValue& value) {
		void* const holder = HolderOf(object, reinterpret_cast<void*>(setting.description));
		if (!holder)
			return false;

		constexpr int kReadSlot = 2;
		const auto read = reinterpret_cast<ReadHolderFn>((*static_cast<void***>(holder))[kReadSlot]);
		return read(holder, setting.id, value.data()) == 0;
	}

	bool __cdecl NoteObject(void* object, void* argument) {
		auto& objects = *static_cast<std::vector<GameObject>*>(argument);
		const auto address = reinterpret_cast<GameAddress>(object);
		const auto& memory = MemUtil::LiveMemory();
		const auto id = memory.Read<std::int64_t>(address + ObjectReads::kObjectId);
		const auto kind = ObjectReads::KindName(memory, address);
		const auto traits = ObjectReads::Traits(memory, address);
		if (id && kind && traits && !traits->inBatch)
			objects.push_back({ *id, address, *kind, traits->moving });
		return false;
	}

	// These five hold no objects of their own, as __try requires. A crash in the game's code comes back as false.
	bool TryList(std::vector<GameObject>* objects) {
		// An empty list points at itself.
		void* list[2] = { list, list };
		__try {
			reinterpret_cast<ListObjectsFn>(listObjects)(&NoteObject, objects, list);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	bool TrySettingNames(void*& names) {
		__try {
			names = SettingNames();
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	bool TryRead(void* object, const ObjectReads::Setting& setting, RawValue& value, bool& done) {
		__try {
			done = ReadHolder(object, setting, value);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	bool TryWrite(void* object, const ObjectReads::Setting& setting, const RawValue& value, bool& done) {
		__try {
			done = ChangeSetting(object, setting.id, setting.type, value.data()) == 0;
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	bool TryResizeMoving(void* object, float size) {
		__try {
			ResizeMoving(object, size);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	class LiveObjects final : public Framework::GameObjects {
	public:
		bool List(std::vector<GameObject>& objects) override {
			return available && Survived(TryList(&objects), "listing the objects");
		}

		std::optional<ObjectValue> Read(const GameObject& object, ObjectSetting setting) override {
			const auto raw = ReadRaw(object, setting);
			return raw ? std::optional(ObjectValue{ (*raw)[0], (*raw)[1], (*raw)[2] }) : std::nullopt;
		}

		bool Write(const GameObject& object, ObjectSetting setting, const ObjectValue& value) override {
			if (object.moving && setting == ObjectSetting::Size)
				return Survived(TryResizeMoving(reinterpret_cast<void*>(object.address), value[0]), "resizing an object");

			const auto found = Find(object, setting);
			auto raw = ReadRaw(object, setting);
			if (!found || !raw)
				return false;

			std::ranges::copy(value, raw->begin());
			bool done = false;
			return Survived(TryWrite(reinterpret_cast<void*>(object.address), *found, *raw, done), "changing an object") && done;
		}

	private:
		// After a crash nothing here touches the game's objects again.
		bool Survived(bool returned, const char* what) {
			if (!returned) {
				available = false;
				Framework::RenderLog().Write("GAME OBJECTS", "The game crashed while %s; objects are left alone from now on", what);
			}
			return returned;
		}

		bool FindNames() {
			if (available && !names_)
				Survived(TrySettingNames(names_), "finding the names of settings");
			return names_ != nullptr;
		}

		std::optional<ObjectReads::Setting> Find(const GameObject& object, ObjectSetting setting) {
			const auto& memory = MemUtil::LiveMemory();
			auto& id = settingIds_[static_cast<std::size_t>(setting)];
			if (!id && FindNames())
				id = ObjectReads::FindSettingId(memory, reinterpret_cast<GameAddress>(names_), NameOf(setting));
			if (!id)
				return std::nullopt;

			const auto found = ObjectReads::FindSetting(memory, object.address, *id);
			return found && HasExpectedType(setting, found->type) ? found : std::nullopt;
		}

		std::optional<RawValue> ReadRaw(const GameObject& object, ObjectSetting setting) {
			const auto found = Find(object, setting);
			if (!available || !found)
				return std::nullopt;

			RawValue value{};
			bool done = false;
			const bool returned = TryRead(reinterpret_cast<void*>(object.address), *found, value, done);
			return Survived(returned, "reading an object") && done ? std::optional(value) : std::nullopt;
		}

		std::array<std::optional<std::uint32_t>, Framework::kObjectSettings> settingIds_{};
		void* names_ = nullptr;
	};

	uintptr_t Checked(const char* name, const SeptSites::Span& september, const LnpSites::Span& learnAndPlay) {
		return GameVersion::CheckedSite("GAME OBJECTS", name, september, learnAndPlay);
	}

	bool Prepare() {
		listObjects = Checked("list objects", SeptSites::kListObjects, LnpSites::kListObjects);
		settingHolder = Checked("setting holder", SeptSites::kSettingHolder, LnpSites::kSettingHolder);
		changeSetting = Checked("change setting", SeptSites::kChangeSetting, LnpSites::kChangeSetting);
		resizeMoving = Checked("resize moving", SeptSites::kResizeMoving, LnpSites::kResizeMoving);
		// Its first call sets up a static, which takes a lock; do that here instead of on the frame.
		MemUtil::LiveMemory();

		available = listObjects != 0 && settingHolder != 0 && changeSetting != 0 && resizeMoving != 0;
		return available;
	}
}

bool GameObjectChanges::Available() {
	static const bool prepared = Prepare();
	return prepared && available;
}

void GameObjectChanges::OnFrame() {
	static LiveObjects objects;
	Framework::Objects().Apply(objects, Framework::ObjectChanges::Clock::now());
}
