#include "Mods/LiveHeaderSession.hpp"

#include <string>
#include <vector>

using namespace LiveHeaderEdits;

namespace {
	const Entries kOriginal{
		{ "lead", { { "SongName", "Original" }, { "ArtistName", "Band" } } },
		{ "bass", { { "SongName", "Original bass" } } },
	};

	const Entries kEdited{
		{ "lead", { { "SongName", "Edited" }, { "ArtistName", "New band" } } },
		{ "bass", { { "SongName", "Edited bass" } } },
	};

	std::string HeaderText(std::string_view attributes) {
		return std::string(R"({"InsertRoot":"Static.Songs.Headers","Entries":{"id1":{"Attributes":{)")
			+ std::string(attributes) + "}}}}";
	}
}

TEST(LiveHeaderEdits, ParseKeepsOnlyStrings) {
	const Parsed parsed = ParseHeader(HeaderText(R"("SongName":"Clutch","SongLength":212.5,"Tags":["a"],"ArtistName":"Band")"));

	EXPECT_EQ(parsed.refusal, "");
	EXPECT_EQ(parsed.entries, (Entries{ { "id1", { { "SongName", "Clutch" }, { "ArtistName", "Band" } } } }));
}

TEST(LiveHeaderEdits, ParseSkipsAByteOrderMark) {
	const Parsed parsed = ParseHeader("\xEF\xBB\xBF" + HeaderText(R"("SongName":"Clutch")"));

	EXPECT_EQ(parsed.refusal, "");
	EXPECT_EQ(parsed.entries.at("id1").at("SongName"), "Clutch");
}

TEST(LiveHeaderEdits, ParseSkipsEntriesWithoutAttributes) {
	const Parsed parsed = ParseHeader(R"({"InsertRoot":"Static.Songs.Headers","Entries":{"a":{},"b":5,"c":{"Attributes":{"SongName":"C"}}}})");

	EXPECT_EQ(parsed.refusal, "");
	EXPECT_EQ(parsed.entries, (Entries{ { "c", { { "SongName", "C" } } } }));
}

TEST(LiveHeaderEdits, ParseRefusesWhatIsNotASongHeader) {
	EXPECT_NE(ParseHeader("{").refusal, "") << "broken JSON";
	EXPECT_NE(ParseHeader("[1,2]").refusal, "") << "not an object";
	EXPECT_NE(ParseHeader(R"({"InsertRoot":"Static.Songs.Entries","Entries":{}})").refusal, "") << "arrangement manifest";
	EXPECT_NE(ParseHeader(R"({"Entries":{}})").refusal, "") << "no root";
	EXPECT_NE(ParseHeader(R"({"InsertRoot":"Static.Songs.Headers"})").refusal, "") << "no entries";
	EXPECT_NE(ParseHeader(R"({"InsertRoot":"Static.Songs.Headers","Entries":{"a":{"Attributes":3}}})").refusal, "")
		<< "attributes that are not an object";
}

TEST(LiveHeaderEdits, ReconcileInitialEditWritesEverything) {
	EXPECT_EQ(Reconcile(kOriginal, {}, kEdited).changes, kEdited);
}

TEST(LiveHeaderEdits, ReconcileUnchangedEditWritesNothing) {
	EXPECT_TRUE(Reconcile(kOriginal, kEdited, kEdited).changes.empty());
}

TEST(LiveHeaderEdits, ReconcileDeletedFileRestoresPackagedStrings) {
	EXPECT_EQ(Reconcile(kOriginal, kEdited, {}).changes, kOriginal);
}

TEST(LiveHeaderEdits, ReconcileRemovedFieldKeepsTheRetainedEdit) {
	const Entries reduced{ { "lead", { { "SongName", "Edited" } } } };

	const Reconciled plan = Reconcile(kOriginal, kEdited, reduced);

	EXPECT_EQ(plan.changes.at("lead").at("ArtistName"), "Band");
	EXPECT_FALSE(plan.changes.at("lead").contains("SongName")) << "the kept edit is not written again";
	EXPECT_EQ(plan.changes.at("bass").at("SongName"), "Original bass") << "a removed ID is restored";
}

TEST(LiveHeaderEdits, ReconcileRefusesAnIdOrFieldThePackageLacks) {
	const Reconciled newId = Reconcile(kOriginal, kEdited, { { "new", { { "SongName", "Fake" } } } });
	const Reconciled newField = Reconcile(kOriginal, kEdited, { { "lead", { { "NewKey", "Fake" } } } });

	EXPECT_NE(newId.refusal, "");
	EXPECT_TRUE(newId.changes.empty()) << "nothing is written for a refused edit";
	EXPECT_NE(newField.refusal, "");
	EXPECT_TRUE(newField.changes.empty());
}

TEST(LiveHeaderEdits, ReconcileSuccessiveEdit) {
	const Entries reduced{ { "lead", { { "SongName", "Edited" } } } };

	const Reconciled plan = Reconcile(kOriginal, reduced, { { "lead", { { "SongName", "Third" } } } });

	EXPECT_EQ(plan.changes, (Entries{ { "lead", { { "SongName", "Third" } } } }));
}

TEST(LiveHeaderEdits, SharedFieldFindsOnlyAFieldBothEdit) {
	const Entries other{ { "lead", { { "SongName", "Other" } } } };

	EXPECT_EQ(SharedField(kEdited, other), "lead/SongName");
	EXPECT_EQ(SharedField({ { "lead", { { "ArtistName", "X" } } } }, other), "") << "same song, other field";
	EXPECT_EQ(SharedField({ { "bass", { { "SongName", "X" } } } }, other), "") << "other song";
	EXPECT_EQ(SharedField(kEdited, {}), "");
}

TEST(LiveHeaderEdits, MemberNameIsLowercaseWithForwardSlashes) {
	EXPECT_EQ(MemberName("manifests\\Songs_DLC_X\\Songs_DLC_X.hsan"), "manifests/songs_dlc_x/songs_dlc_x.hsan");
	EXPECT_EQ(MemberName("manifests/a/b.hsan"), "manifests/a/b.hsan");
}

namespace {
	struct FakeGame {
		// What the live database holds, by ID then attribute.
		Entries live = kOriginal;
		// IDs the game has not loaded yet.
		std::vector<std::string> unloaded;
		Session::Write answer = Session::Write::Done;
		int writes = 0;

		Session::Writer Writer() {
			return [this](const Entries& changes) {
				++writes;
				if (answer != Session::Write::Done)
					return answer;

				for (const auto& change : changes) {
					const bool missing = std::find(unloaded.begin(), unloaded.end(), change.first) != unloaded.end();
					if (missing)
						return Session::Write::Retry;
				}

				for (const auto& change : changes) {
					for (const auto& field : change.second)
						live[change.first][field.first] = field.second;
				}

				return Session::Write::Done;
			};
		}
	};

	FileState Found(const Entries& desired) {
		FileState file;
		file.desired = desired;
		file.original = std::make_shared<const Entries>(kOriginal);
		file.baseline = Baseline::Found;
		return file;
	}

	bool HasProblem(const Session::Outcome& outcome) {
		return std::any_of(outcome.notes.begin(), outcome.notes.end(), [](const Session::Note& note) { return note.problem; });
	}
}

TEST(LiveHeaderSession, EditThenDeleteReturnsThePackagedStrings) {
	FakeGame game;
	Session session;
	const std::string member = "manifests/a/a.hsan";

	const auto applied = session.Apply({ { member, Found(kEdited) } }, game.Writer());
	EXPECT_TRUE(applied.listChanged);
	EXPECT_EQ(game.live, kEdited);

	const auto deleted = session.Apply({}, game.Writer());
	EXPECT_TRUE(deleted.listChanged);
	EXPECT_EQ(game.live, kOriginal);
}

TEST(LiveHeaderSession, AnUnchangedFileIsNotWrittenAgain) {
	FakeGame game;
	Session session;
	const Files files{ { "a", Found(kEdited) } };

	session.Apply(files, game.Writer());
	const int before = game.writes;
	const auto again = session.Apply(files, game.Writer());

	EXPECT_EQ(game.writes, before);
	EXPECT_FALSE(again.listChanged);
}

TEST(LiveHeaderSession, ASuccessiveEditWritesOnlyTheDifference) {
	FakeGame game;
	Session session;

	session.Apply({ { "a", Found(kEdited) } }, game.Writer());
	session.Apply({ { "a", Found({ { "lead", { { "SongName", "Third" }, { "ArtistName", "New band" } } }, { "bass", { { "SongName", "Edited bass" } } } }) } },
		game.Writer());

	EXPECT_EQ(game.live.at("lead").at("SongName"), "Third");
	EXPECT_EQ(game.live.at("lead").at("ArtistName"), "New band");
}

TEST(LiveHeaderSession, AFileWaitsWhileItsBaselineIsPending) {
	FakeGame game;
	Session session;
	FileState file = Found(kEdited);
	file.baseline = Baseline::Pending;

	const auto outcome = session.Apply({ { "a", file } }, game.Writer());

	EXPECT_EQ(game.writes, 0);
	EXPECT_TRUE(outcome.notes.empty());
}

TEST(LiveHeaderSession, AFileWithoutAPackagedHeaderIsRefusedOnce) {
	FakeGame game;
	Session session;
	FileState file = Found(kEdited);
	file.baseline = Baseline::Missing;
	file.original = nullptr;

	const auto first = session.Apply({ { "a", file } }, game.Writer());
	const auto second = session.Apply({ { "a", file } }, game.Writer());

	EXPECT_TRUE(HasProblem(first));
	EXPECT_TRUE(second.notes.empty()) << "a problem is reported once";
	EXPECT_EQ(game.writes, 0);
}

TEST(LiveHeaderSession, AnUnreadableEditKeepsTheLastAppliedStrings) {
	FakeGame game;
	Session session;
	session.Apply({ { "a", Found(kEdited) } }, game.Writer());
	FileState broken;
	broken.baseline = Baseline::Found;
	broken.problem = "not valid JSON";

	const auto outcome = session.Apply({ { "a", broken } }, game.Writer());

	EXPECT_TRUE(HasProblem(outcome));
	EXPECT_EQ(game.live, kEdited) << "a file that cannot be read is not a deleted file";
}

TEST(LiveHeaderSession, AnUnknownFieldIsRefusedBeforeAnyWrite) {
	FakeGame game;
	Session session;

	const auto outcome = session.Apply({ { "a", Found({ { "lead", { { "NewKey", "Fake" } } } }) } }, game.Writer());

	EXPECT_TRUE(HasProblem(outcome));
	EXPECT_EQ(game.writes, 0);
	EXPECT_EQ(game.live, kOriginal);
}

TEST(LiveHeaderSession, ASongThatIsNotLoadedYetRetries) {
	FakeGame game;
	game.unloaded = { "lead" };
	Session session;
	const Files files{ { "a", Found(kEdited) } };

	const auto waiting = session.Apply(files, game.Writer());
	EXPECT_TRUE(waiting.again);
	EXPECT_EQ(game.live, kOriginal);

	game.unloaded.clear();
	const auto done = session.Apply(files, game.Writer());
	EXPECT_FALSE(done.again);
	EXPECT_EQ(game.live, kEdited);
}

TEST(LiveHeaderSession, TwoFilesCannotEditOneField) {
	FakeGame game;
	Session session;
	const Entries first{ { "lead", { { "SongName", "First" } } } };
	const Entries second{ { "lead", { { "SongName", "Second" }, { "ArtistName", "Other" } } } };

	session.Apply({ { "a", Found(first) } }, game.Writer());
	const auto outcome = session.Apply({ { "a", Found(first) }, { "b", Found(second) } }, game.Writer());

	EXPECT_TRUE(HasProblem(outcome));
	EXPECT_EQ(game.live.at("lead").at("SongName"), "First");
	EXPECT_EQ(game.live.at("lead").at("ArtistName"), "Band") << "the refused file writes nothing at all";
}

TEST(LiveHeaderSession, DeletingOneFileKeepsTheOthersEdit) {
	FakeGame game;
	Session session;
	const Entries a{ { "lead", { { "SongName", "From a" } } } };
	const Entries b{ { "lead", { { "ArtistName", "From b" } } } };

	session.Apply({ { "a", Found(a) }, { "b", Found(b) } }, game.Writer());
	session.Apply({ { "b", Found(b) } }, game.Writer());

	EXPECT_EQ(game.live.at("lead").at("SongName"), "Original");
	EXPECT_EQ(game.live.at("lead").at("ArtistName"), "From b");
}

TEST(LiveHeaderSession, AFreedFieldIsPickedUpByTheRefusedFile) {
	FakeGame game;
	Session session;
	const Entries a{ { "lead", { { "SongName", "From a" } } } };
	const Entries b{ { "lead", { { "SongName", "From b" } } } };

	session.Apply({ { "a", Found(a) }, { "b", Found(b) } }, game.Writer());
	const auto deleted = session.Apply({ { "b", Found(b) } }, game.Writer());
	EXPECT_TRUE(deleted.again) << "the refused file gets another pass";

	session.Apply({ { "b", Found(b) } }, game.Writer());
	EXPECT_EQ(game.live.at("lead").at("SongName"), "From b");
}

TEST(LiveHeaderSession, ARefusedWriteTurnsTheSessionOff) {
	FakeGame game;
	game.answer = Session::Write::Failed;
	Session session;

	const auto first = session.Apply({ { "a", Found(kEdited) } }, game.Writer());
	game.answer = Session::Write::Done;
	const auto second = session.Apply({ { "a", Found(kEdited) } }, game.Writer());

	EXPECT_TRUE(first.failed);
	EXPECT_TRUE(second.failed);
	EXPECT_EQ(game.live, kOriginal) << "nothing is written once it failed";
}

TEST(LiveHeaderSession, ADeletedFileWhoseRestoreRetriesStaysTracked) {
	FakeGame game;
	Session session;
	session.Apply({ { "a", Found(kEdited) } }, game.Writer());
	game.unloaded = { "lead" };

	const auto waiting = session.Apply({}, game.Writer());
	EXPECT_TRUE(waiting.again);
	EXPECT_EQ(game.live, kEdited);

	game.unloaded.clear();
	session.Apply({}, game.Writer());
	EXPECT_EQ(game.live, kOriginal);
}

TEST(LiveHeaderApplyGate, DisabledStateBlocksPendingGenerationAndRetry) {
	ApplyGate gate;
	const auto t0 = std::chrono::steady_clock::now();
	const auto retryPeriod = std::chrono::seconds{ 1 };

	EXPECT_FALSE(gate.ShouldApply(1, t0)) << "starts disabled";

	gate.Enable();
	EXPECT_TRUE(gate.ShouldApply(1, t0));
	gate.seenGeneration = 1;

	Session::Outcome retryOutcome;
	retryOutcome.again = true;
	gate.Record(retryOutcome, t0, retryPeriod);
	EXPECT_TRUE(gate.ShouldApply(1, t0 + retryPeriod)) << "retry is due while enabled";

	gate.Disable();
	EXPECT_FALSE(gate.again) << "disable clears pending retry";
	EXPECT_FALSE(gate.ShouldApply(1, t0 + retryPeriod)) << "disabled blocks pending retry";
	EXPECT_FALSE(gate.ShouldApply(2, t0 + retryPeriod)) << "disabled blocks new generation";

	gate.Enable();
	EXPECT_FALSE(gate.ShouldApply(1, t0 + retryPeriod)) << "cleared retry does not fire on re-enable";
	EXPECT_TRUE(gate.ShouldApply(2, t0 + retryPeriod)) << "new generation applies once re-enabled";
}
