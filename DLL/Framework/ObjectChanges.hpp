#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "GameMemory.hpp"

namespace Framework {
	class IMod;

	enum class ObjectSetting { Size, Position, Color, AmbientColor, Rotation, SurfaceColor, FieldOfView };
	inline constexpr std::size_t kObjectSettings = 7;

	// Three numbers; a size and a field of view use only the first.
	using ObjectValue = std::array<float, 3>;

	// One of the game's objects, as it is during one frame.
	struct GameObject {
		std::int64_t id = 0;
		GameAddress address = 0;
		// The game's name for its kind, such as "MeshGuitarNumber1". Not allocated: a frame lists hundreds.
		std::array<char, 64> kind{};
		// The game places and turns it itself, every frame, so only its size can change.
		bool moving = false;
	};

	// The game's side, called on its frame thread only.
	class GameObjects {
	public:
		virtual ~GameObjects() = default;

		// Fills `objects` with what a change can reach. False when the game can't be asked.
		virtual bool List(std::vector<GameObject>& objects) = 0;

		// Whether an object listed earlier still exists. The game takes used ones off its list and keeps them for later.
		virtual bool Exists(const GameObject& object) = 0;

		// How many values the setting has, such as one color for each material of the object.
		virtual int Parts(const GameObject& object, ObjectSetting setting) = 0;
		virtual std::optional<ObjectValue> Read(const GameObject& object, ObjectSetting setting, int part) = 0;
		virtual bool Write(const GameObject& object, ObjectSetting setting, int part, const ObjectValue& value) = 0;
	};

	struct ObjectReading {
		std::string kind;
		// Nullopt for a setting the object doesn't have.
		std::array<std::optional<ObjectValue>, kObjectSettings> values{};
	};

	// Whether `kind` is `wanted`, which may end in * for any ending.
	bool IsKind(std::string_view kind, std::string_view wanted);

	// What mods want changed about the game's objects during a song. A change is relative to the game's own value: a size
	// or field of view multiplies it, a position or rotation is added to it, and a colour replaces it. Size 0 hides an
	// object. MainThread says what is wanted, and the game's frame thread applies it, also to objects that turn up later,
	// and puts the game's values back once it isn't.
	class ObjectChanges {
	public:
		using Clock = std::chrono::steady_clock;

		// MainThread. Replaces the mod's earlier change of the same setting.
		void Change(const IMod* owner, std::string_view kind, ObjectSetting setting, const ObjectValue& amount);
		// MainThread. Undoes the mod's changes to `kind`, as it named it; to every kind when that is empty.
		void Restore(const IMod* owner, std::string_view kind);
		void RemoveMod(const IMod* owner);
		void SetInSong(bool inSong);

		// MainThread. The objects of `kind` as the game last had them. Nullopt until a frame has read them, and outside a
		// song.
		std::optional<std::vector<ObjectReading>> Read(const IMod* owner, std::string_view kind);

		// The game's frame thread, once per frame. Never waits for MainThread.
		void Apply(GameObjects& game, Clock::time_point now);

	private:
		struct Wanted {
			const IMod* owner = nullptr;
			std::string kind;
			ObjectSetting setting{};
			ObjectValue amount{};
		};

		struct Watch {
			const IMod* owner = nullptr;
			std::string kind;
			std::optional<std::vector<ObjectReading>> readings;
			// Counts down while nobody asks, so one question doesn't cost the rest of the song.
			int passesLeft = 0;
		};

		struct Applied {
			ObjectValue original{};
			ObjectValue target{};
			// The target, or what the game has made of it since.
			ObjectValue written{};
		};

		struct AppliedKey {
			std::int64_t object = 0;
			ObjectSetting setting{};
			int part = 0;

			auto operator<=>(const AppliedKey&) const = default;
		};

		void TakeRequests();
		std::optional<ObjectValue> Target(const GameObject& object, ObjectSetting setting, const ObjectValue& original) const;
		void ApplyTo(GameObjects& game, const GameObject& object, ObjectSetting setting);
		void ApplyToPart(GameObjects& game, const GameObject& object, const AppliedKey& key, bool wanted);
		// Removes what is known of the object's parts from `firstPart` on.
		void ForgetParts(const GameObject& object, ObjectSetting setting, int firstPart);
		// Finds the objects we changed that are off the game's list, and forgets those it removed.
		void FindStored(GameObjects& game);
		void NoteChangedObjects();
		void PublishReadings(GameObjects& game);
		void MarkChanged();

		// Shared, behind the mutex.
		std::mutex mutex_;
		std::vector<Wanted> wanted_;
		std::vector<Watch> watches_;
		bool inSong_ = false;
		bool changed_ = false;

		// Whether a frame has anything to do, so the others cost one read.
		std::atomic<bool> busy_ = false;

		// The frame thread's own.
		std::vector<Wanted> current_;
		std::vector<GameObject> objects_;
		std::vector<GameObject> stored_;
		// The objects that still have a change of ours after the last pass.
		std::vector<GameObject> changedObjects_;
		std::map<AppliedKey, Applied> applied_;
		Clock::time_point nextPass_{};
	};

	ObjectChanges& Objects();
}
