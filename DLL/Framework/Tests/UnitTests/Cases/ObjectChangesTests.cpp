// What mods want changed about the game's objects, against a fake game.
#include "Framework/ObjectChanges.hpp"

using namespace Framework;

namespace {
	struct FakeObject {
		std::int64_t id = 0;
		std::string kind;
		std::map<ObjectSetting, ObjectValue> values;
		bool moving = false;
		std::vector<ObjectValue> surfaces;
		bool stored = false;
	};

	class FakeObjects final : public GameObjects {
	public:
		std::vector<FakeObject> objects;
		bool reachable = true;
		int lists = 0;
		int writes = 0;

		FakeObject& Add(std::int64_t id, std::string kind, float size) {
			objects.push_back({ id, std::move(kind), { { ObjectSetting::Size, { size } }, { ObjectSetting::Position, { 1, 2, 3 } } } });
			return objects.back();
		}

		ObjectValue& Value(std::int64_t id, ObjectSetting setting) {
			return Find(id).values[setting];
		}

		bool List(std::vector<GameObject>& listed) override {
			++lists;
			for (const FakeObject& object : objects) {
				if (object.stored)
					continue;

				GameObject entry{ object.id, 0, {}, object.moving };
				object.kind.copy(entry.kind.data(), entry.kind.size() - 1);
				listed.push_back(entry);
			}
			return reachable;
		}

		bool Exists(const GameObject& object) override {
			return std::ranges::find(objects, object.id, &FakeObject::id) != objects.end();
		}

		int Parts(const GameObject& object, ObjectSetting setting) override {
			return setting == ObjectSetting::SurfaceColor ? static_cast<int>(Find(object.id).surfaces.size()) : 1;
		}

		std::optional<ObjectValue> Read(const GameObject& object, ObjectSetting setting, int part) override {
			if (setting == ObjectSetting::SurfaceColor)
				return Find(object.id).surfaces[static_cast<std::size_t>(part)];

			const auto& values = Find(object.id).values;
			const auto found = values.find(setting);
			return found != values.end() ? std::optional(found->second) : std::nullopt;
		}

		bool Write(const GameObject& object, ObjectSetting setting, int part, const ObjectValue& value) override {
			++writes;
			if (setting == ObjectSetting::SurfaceColor) {
				Find(object.id).surfaces[static_cast<std::size_t>(part)] = value;
				return true;
			}

			Find(object.id).values[setting] = value;
			return true;
		}

	private:
		FakeObject& Find(std::int64_t id) {
			return *std::ranges::find(objects, id, &FakeObject::id);
		}
	};

	class ObjectChangesTest : public ::testing::Test {
	protected:
		ObjectChangesTest() {
			changes.SetInSong(true);
			game.objects.reserve(16);
			game.Add(1, "Number1", 2.0f);
		}

		void Frame(std::chrono::milliseconds later = std::chrono::milliseconds(100)) {
			now += later;
			changes.Apply(game, now);
		}

		float Size(std::int64_t id) {
			return game.Value(id, ObjectSetting::Size)[0];
		}

		// Only told apart, never used.
		const IMod* const mod = reinterpret_cast<const IMod*>(0x10);
		const IMod* const otherMod = reinterpret_cast<const IMod*>(0x20);
		ObjectChanges changes;
		FakeObjects game;
		ObjectChanges::Clock::time_point now{ std::chrono::hours(1) };
	};
}

TEST(ObjectKinds, AStarStandsForAnyEnding) {
	EXPECT_TRUE(IsKind("Number1", "Number1"));
	EXPECT_FALSE(IsKind("Number12", "Number1"));
	EXPECT_TRUE(IsKind("Number12", "Number*"));
	EXPECT_TRUE(IsKind("Number12", "*"));
	EXPECT_FALSE(IsKind("Light", "Number*"));
}

TEST_F(ObjectChangesTest, AChangeIsRelativeToTheGamesValueAndIsPutBack) {
	changes.Change(mod, "Number*", ObjectSetting::Size, { 3 });
	changes.Change(mod, "Number*", ObjectSetting::Position, { 10, 0, -1 });
	Frame();
	Frame();
	EXPECT_EQ(Size(1), 6.0f);
	EXPECT_EQ(game.Value(1, ObjectSetting::Position), (ObjectValue{ 11, 2, 2 }));
	EXPECT_EQ(game.writes, 2);

	changes.Change(mod, "Number*", ObjectSetting::Size, { 4 });
	Frame();
	EXPECT_EQ(Size(1), 8.0f);

	changes.Restore(mod, "Number*");
	Frame();
	EXPECT_EQ(Size(1), 2.0f);
	EXPECT_EQ(game.Value(1, ObjectSetting::Position), (ObjectValue{ 1, 2, 3 }));
}

TEST_F(ObjectChangesTest, ASizeOfZeroHidesAndComesBack) {
	changes.Change(mod, "Number1", ObjectSetting::Size, { 0 });
	Frame();
	EXPECT_GT(Size(1), 0.0f);
	EXPECT_LT(Size(1), 0.001f);

	changes.Restore(mod, "Number1");
	Frame();
	EXPECT_EQ(Size(1), 2.0f);
}

TEST_F(ObjectChangesTest, ARotationIsAdded) {
	game.Value(1, ObjectSetting::Rotation) = { 90, 0, 0 };
	changes.Change(mod, "Number1", ObjectSetting::Rotation, { 0, 0, 45 });
	Frame();
	EXPECT_EQ(game.Value(1, ObjectSetting::Rotation), (ObjectValue{ 90, 0, 45 }));
}

TEST_F(ObjectChangesTest, OnlyTheSizeOfAMovingObjectChanges) {
	game.objects.front().moving = true;
	changes.Change(mod, "Number1", ObjectSetting::Position, { 5, 5, 5 });
	changes.Change(mod, "Number1", ObjectSetting::Size, { 2 });
	Frame();
	EXPECT_EQ(game.Value(1, ObjectSetting::Position), (ObjectValue{ 1, 2, 3 }));
	EXPECT_EQ(Size(1), 4.0f);
}

TEST_F(ObjectChangesTest, ReachesObjectsThatTurnUpLater) {
	changes.Change(mod, "Number*", ObjectSetting::Size, { 2 });
	Frame();
	game.Add(2, "Number2", 5.0f);
	game.Add(3, "Light", 5.0f);
	Frame();
	EXPECT_EQ(Size(2), 10.0f);
	EXPECT_EQ(Size(3), 5.0f);
}

TEST_F(ObjectChangesTest, AValueTheGameSetsIsTheNewOriginal) {
	changes.Change(mod, "Number1", ObjectSetting::Size, { 3 });
	Frame();
	game.Value(1, ObjectSetting::Size) = { 1 };
	Frame();
	EXPECT_EQ(Size(1), 3.0f);

	changes.Restore(mod, {});
	Frame();
	EXPECT_EQ(Size(1), 1.0f);
}

TEST_F(ObjectChangesTest, EveryMaterialGetsItsOwnColorBack) {
	const std::vector<ObjectValue> original{ { 1, 0, 0 }, { 0, 0.5f, 0 } };
	game.objects.front().surfaces = original;
	changes.Change(mod, "Number1", ObjectSetting::SurfaceColor, { 0, 0, 1 });
	Frame();
	EXPECT_EQ(game.objects.front().surfaces, (std::vector<ObjectValue>{ { 0, 0, 1 }, { 0, 0, 1 } }));

	changes.Restore(mod, {});
	Frame();
	EXPECT_EQ(game.objects.front().surfaces, original);
}

TEST_F(ObjectChangesTest, AFieldOfViewIsMultipliedAndStaysPossible) {
	game.Value(1, ObjectSetting::FieldOfView) = { 40 };
	changes.Change(mod, "Number1", ObjectSetting::FieldOfView, { 0.5f });
	Frame();
	EXPECT_EQ(game.Value(1, ObjectSetting::FieldOfView)[0], 20.0f);

	changes.Change(mod, "Number1", ObjectSetting::FieldOfView, { 100 });
	Frame();
	EXPECT_LT(game.Value(1, ObjectSetting::FieldOfView)[0], 180.0f);
}

// A camera glides on from the place it has, ours included.
TEST_F(ObjectChangesTest, AMoveDoesNotPileUpOnAnObjectThatGlides) {
	changes.Change(mod, "Number1", ObjectSetting::Position, { 0, 0, 15 });
	Frame();
	EXPECT_EQ(game.Value(1, ObjectSetting::Position)[2], 18.0f);
	for (int i = 0; i < 20; ++i) {
		game.Value(1, ObjectSetting::Position)[2] -= 0.5f;
		Frame();
		EXPECT_LE(game.Value(1, ObjectSetting::Position)[2], 18.0f);
	}

	changes.Change(mod, "Number1", ObjectSetting::Position, { 0, 0, 20 });
	Frame();
	EXPECT_EQ(game.Value(1, ObjectSetting::Position)[2], 23.0f);

	game.Value(1, ObjectSetting::Position)[2] -= 0.5f;
	changes.Restore(mod, {});
	Frame();
	EXPECT_EQ(game.Value(1, ObjectSetting::Position)[2], 3.0f);
}

TEST_F(ObjectChangesTest, LeavesSparesAloneUntilTheyAreUsed) {
	game.Value(1, ObjectSetting::Position) = { 0, 0, -1000 };
	changes.Change(mod, "Number1", ObjectSetting::Position, { 0, 0, 5 });
	Frame();
	EXPECT_EQ(game.Value(1, ObjectSetting::Position)[2], -1000.0f);

	game.Value(1, ObjectSetting::Position) = { 0, 0, 7 };
	Frame();
	EXPECT_EQ(game.Value(1, ObjectSetting::Position)[2], 12.0f);
}

TEST_F(ObjectChangesTest, ModsChangesCombineAndLeaveOneByOne) {
	changes.Change(mod, "Number1", ObjectSetting::Size, { 2 });
	changes.Change(otherMod, "Number*", ObjectSetting::Size, { 3 });
	Frame();
	EXPECT_EQ(Size(1), 12.0f);

	changes.RemoveMod(mod);
	Frame();
	EXPECT_EQ(Size(1), 6.0f);

	changes.RemoveMod(otherMod);
	Frame();
	EXPECT_EQ(Size(1), 2.0f);
}

TEST_F(ObjectChangesTest, OnlyDuringASong) {
	changes.SetInSong(false);
	changes.Change(mod, "Number1", ObjectSetting::Size, { 2 });
	Frame();
	EXPECT_EQ(Size(1), 2.0f);

	changes.SetInSong(true);
	Frame();
	EXPECT_EQ(Size(1), 4.0f);

	changes.SetInSong(false);
	Frame();
	EXPECT_EQ(Size(1), 2.0f);
}

TEST_F(ObjectChangesTest, AsksTheGameOnlyWhenThereIsSomethingToDo) {
	Frame();
	EXPECT_EQ(game.lists, 0);

	changes.Change(mod, "Number1", ObjectSetting::Size, { 2 });
	Frame();
	Frame(std::chrono::milliseconds(10));
	EXPECT_EQ(game.lists, 1);

	changes.RemoveMod(mod);
	Frame(std::chrono::milliseconds(10));
	EXPECT_EQ(Size(1), 2.0f);
	Frame();
	EXPECT_EQ(game.lists, 2);
}

TEST_F(ObjectChangesTest, ForgetsObjectsTheGameRemoved) {
	changes.Change(mod, "Number1", ObjectSetting::Size, { 2 });
	Frame();
	game.objects.clear();
	Frame();
	changes.RemoveMod(mod);
	Frame();
	const int lists = game.lists;
	Frame();
	EXPECT_EQ(game.lists, lists);
}

TEST_F(ObjectChangesTest, AChangeDoesNotPileUpOnAnObjectTheGameStoredForAWhile) {
	changes.Change(mod, "Number1", ObjectSetting::Size, { 2 });
	Frame();
	game.objects[0].stored = true;
	Frame();
	game.objects[0].stored = false;
	Frame();
	EXPECT_EQ(Size(1), 4.0f);
}

TEST_F(ObjectChangesTest, PutsStoredObjectsBackToo) {
	changes.Change(mod, "Number1", ObjectSetting::Size, { 2 });
	Frame();
	game.objects[0].stored = true;
	Frame();
	changes.SetInSong(false);
	Frame();
	EXPECT_EQ(Size(1), 2.0f);

	const int lists = game.lists;
	Frame();
	EXPECT_EQ(game.lists, lists);
}

TEST_F(ObjectChangesTest, StoredObjectsAreNotInAReading) {
	changes.Change(mod, "Number1", ObjectSetting::Size, { 2 });
	changes.Read(mod, "Number1");
	Frame();
	game.objects[0].stored = true;
	Frame();
	const auto readings = changes.Read(mod, "Number1");
	ASSERT_TRUE(readings);
	EXPECT_TRUE(readings->empty());
}

TEST_F(ObjectChangesTest, SkipsWhatAnObjectDoesNotHave) {
	changes.Change(mod, "Number1", ObjectSetting::Color, { 1, 0, 0 });
	Frame();
	EXPECT_EQ(game.writes, 0);
}

TEST_F(ObjectChangesTest, ReadsObjectsForAWhileAfterAQuestion) {
	EXPECT_FALSE(changes.Read(mod, "Number*"));
	Frame();
	const auto readings = changes.Read(mod, "Number*");
	ASSERT_TRUE(readings);
	ASSERT_EQ(readings->size(), 1u);
	EXPECT_EQ(readings->front().kind, "Number1");
	EXPECT_EQ(readings->front().values[0], (ObjectValue{ 2 }));
	EXPECT_FALSE(readings->front().values[2]);

	for (int i = 0; i < 30; ++i)
		Frame();
	const int lists = game.lists;
	Frame();
	EXPECT_EQ(game.lists, lists);
	EXPECT_FALSE(changes.Read(mod, "Number*"));
}

TEST_F(ObjectChangesTest, DoesNothingWhileTheGameCannotBeAsked) {
	game.reachable = false;
	changes.Change(mod, "Number1", ObjectSetting::Size, { 2 });
	Frame();
	EXPECT_EQ(game.writes, 0);

	game.reachable = true;
	Frame();
	EXPECT_EQ(Size(1), 4.0f);
}
