#include "stdafx.h"
#include "GameObjectChanges.hpp"

#include "Framework/ObjectChanges.hpp"
#include "Framework/RenderThreadLog.hpp"
#include "GameReads/ObjectReads.hpp"
#include "MemUtil.hpp"

#include <algorithm>
#include <map>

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
	uintptr_t modelOfObject = 0;
	uintptr_t listShapes = 0;
	uintptr_t freeShapes = 0;
	std::atomic<bool> available = false;

	// A colour can carry a fourth number, which is kept as it was.
	using RawValue = std::array<float, 4>;

	constexpr int kMostMaterials = 16;

	using Materials = std::array<char*, kMostMaterials>;

	bool IsSteered(const GameObject& object, ObjectSetting setting) {
		return setting == ObjectSetting::Position && object.kind.data() == ObjectReads::kHighwayCamera;
	}

	std::string_view NameOf(const GameObject& object, ObjectSetting setting, int part) {
		if (IsSteered(object, setting))
			return part == 0 ? "RailWorldPositionLarge" : "RailWorldPositionSmall";

		switch (setting) {
		case ObjectSetting::Size: return "Scale";
		case ObjectSetting::Position: return "Position";
		case ObjectSetting::FieldOfView: return "FOV";
		case ObjectSetting::Rotation: return "Rotation";
		case ObjectSetting::Color: return "DiffuseColor";
		default: return "AmbientColor";
		}
	}

	bool HasExpectedType(ObjectSetting setting, std::uint32_t type) {
		switch (setting) {
		case ObjectSetting::Size:
		case ObjectSetting::FieldOfView: return type == ObjectReads::kFloatType;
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

	// The game passes where the object's id is in ESI, and where to put the model in EDI. The model is ours to release.
	char* ModelOf(const std::int64_t* id) {
		char* model = nullptr;
		char** place = &model;
		__asm {
			mov esi, id
			mov edi, place
			mov eax, modelOfObject
			call eax
		}
		return model;
	}

	void Release(char* model) {
		constexpr int kDeleteSlot = 1;
		if (InterlockedDecrement(reinterpret_cast<long*>(model + 4)) != 0)
			return;

		using DeleteFn = void(__thiscall*)(void* model);
		reinterpret_cast<DeleteFn>((*reinterpret_cast<void***>(model))[kDeleteSlot])(model);
	}

	struct GameListNode {
		GameListNode* next;
		GameListNode* previous;
		char* item;
	};

	struct GameList {
		void* type;
		GameListNode* first;
		GameListNode* last;
		int count;
	};

	bool IsMaterial(char* property) {
		constexpr int kKindSlot = 18;
		constexpr int kMaterialKind = 3;
		using KindFn = int(__thiscall*)(void* property);
		return reinterpret_cast<KindFn>((*reinterpret_cast<void***>(property))[kKindSlot])(property) == kMaterialKind;
	}

	int NoteMaterials(char* shape, Materials& materials, int count) {
		const auto* property = *reinterpret_cast<GameListNode**>(shape + ObjectReads::kShapeProperties);
		for (; property && count < kMostMaterials; property = property->next) {
			const bool isNew = std::find(materials.data(), materials.data() + count, property->item) == materials.data() + count;
			if (property->item && isNew && IsMaterial(property->item))
				materials[count++] = property->item;
		}
		return count;
	}

	// The materials of everything the object is made of, found the way the game finds them to recolour one.
	int FindMaterials(const std::int64_t* id, Materials& materials) {
		char* const model = ModelOf(id);
		if (!model)
			return 0;

		// The game's code there sets up a list, mov [ebp - 2Ch], type, and asks for the shapes, push type.
		constexpr uintptr_t kListTypeOperand = 3;
		constexpr uintptr_t kShapeTypeOperand = 14;
		constexpr int kCollectSlot = 23;
		void* const shapeType = *reinterpret_cast<void**>(listShapes + kShapeTypeOperand);
		GameList shapes{ *reinterpret_cast<void**>(listShapes + kListTypeOperand), nullptr, nullptr, 0 };
		using CollectFn = void(__thiscall*)(void* model, void* type, GameList* list);
		reinterpret_cast<CollectFn>((*reinterpret_cast<void***>(model))[kCollectSlot])(model, shapeType, &shapes);

		int count = 0;
		for (const auto* shape = shapes.first; shape; shape = shape->next) {
			if (shape->item)
				count = NoteMaterials(shape->item, materials, count);
		}

		using FreeListFn = void(__thiscall*)(GameList* list);
		reinterpret_cast<FreeListFn>(freeShapes)(&shapes);
		Release(model);
		return count;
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
		if (id && kind && traits)
			objects.push_back({ *id, address, *kind, traits->moving });
		return false;
	}

	// These seven hold no objects of their own, as __try requires. A crash in the game's code comes back as false.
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

	bool TryFindMaterials(const std::int64_t* id, Materials& materials, int& count) {
		__try {
			count = FindMaterials(id, materials);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	bool TryRecolor(char* material, const ObjectValue& color) {
		__try {
			memcpy(material + ObjectReads::kMaterialGlow, color.data(), sizeof(color));
			++*reinterpret_cast<int*>(material + ObjectReads::kMaterialVersion);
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

		// The game gives every object an id of its own, so memory it has used for something else since doesn't match.
		bool Exists(const GameObject& object) override {
			const auto& memory = MemUtil::LiveMemory();
			const auto id = memory.Read<std::int64_t>(object.address + ObjectReads::kObjectId);
			return id == object.id && ObjectReads::KindName(memory, object.address) == object.kind;
		}

		// Also finds the materials that Read and Write then use, so ask before each.
		int Parts(const GameObject& object, ObjectSetting setting) override {
			if (setting != ObjectSetting::SurfaceColor)
				return IsSteered(object, setting) ? 2 : 1;

			// Recolouring the object's own materials would show only on batches made from it later.
			const auto traits = ObjectReads::Traits(MemUtil::LiveMemory(), object.address);
			const bool hasOwnMaterials = traits && !traits->inBatch;
			materialCount_ = 0;
			if (available && hasOwnMaterials)
				Survived(TryFindMaterials(&object.id, materials_, materialCount_), "finding an object's materials");
			return materialCount_;
		}

		std::optional<ObjectValue> Read(const GameObject& object, ObjectSetting setting, int part) override {
			if (setting == ObjectSetting::SurfaceColor)
				return MemUtil::LiveMemory().Read<ObjectValue>(reinterpret_cast<GameAddress>(materials_[part]) + ObjectReads::kMaterialGlow);

			const auto raw = ReadRaw(object, setting, part);
			return raw ? std::optional(ObjectValue{ (*raw)[0], (*raw)[1], (*raw)[2] }) : std::nullopt;
		}

		bool Write(const GameObject& object, ObjectSetting setting, int part, const ObjectValue& value) override {
			if (setting == ObjectSetting::SurfaceColor)
				return available && Survived(TryRecolor(materials_[part], value), "recolouring an object");

			if (object.moving && setting == ObjectSetting::Size)
				return Survived(TryResizeMoving(reinterpret_cast<void*>(object.address), value[0]), "resizing an object");

			const auto found = Find(object, setting, part);
			auto raw = ReadRaw(object, setting, part);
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

		std::optional<ObjectReads::Setting> Find(const GameObject& object, ObjectSetting setting, int part) {
			const auto& memory = MemUtil::LiveMemory();
			const std::string_view name = NameOf(object, setting, part);
			auto& id = settingIds_[name];
			if (!id && FindNames())
				id = ObjectReads::FindSettingId(memory, reinterpret_cast<GameAddress>(names_), name);
			if (!id)
				return std::nullopt;

			const auto found = ObjectReads::FindSetting(memory, object.address, *id);
			return found && HasExpectedType(setting, found->type) ? found : std::nullopt;
		}

		std::optional<RawValue> ReadRaw(const GameObject& object, ObjectSetting setting, int part) {
			const auto found = Find(object, setting, part);
			if (!available || !found)
				return std::nullopt;

			RawValue value{};
			bool done = false;
			const bool returned = TryRead(reinterpret_cast<void*>(object.address), *found, value, done);
			return Survived(returned, "reading an object") && done ? std::optional(value) : std::nullopt;
		}

		std::map<std::string_view, std::optional<std::uint32_t>> settingIds_;
		Materials materials_{};
		int materialCount_ = 0;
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
		modelOfObject = Checked("model of an object", SeptSites::kModelOfObject, LnpSites::kModelOfObject);
		listShapes = Checked("list shapes", SeptSites::kListShapes, LnpSites::kListShapes);
		freeShapes = Checked("free shapes", SeptSites::kFreeShapes, LnpSites::kFreeShapes);
		// Its first call sets up a static, which takes a lock; do that here instead of on the frame.
		MemUtil::LiveMemory();

		const bool canChange = listObjects != 0 && settingHolder != 0 && changeSetting != 0 && resizeMoving != 0;
		const bool canRecolor = modelOfObject != 0 && listShapes != 0 && freeShapes != 0;
		available = canChange && canRecolor;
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
