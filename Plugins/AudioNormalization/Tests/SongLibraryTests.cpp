#include "SongLibrary.hpp"
#include "TestHelpers.h"

#include <fstream>

using namespace AudioNorm;

TEST(SongLibrary, KeepsLevelsAcrossRuns) {
	const TestHelpers::TempDir folder("AudioNormalization-library-");
	const auto file = folder.Path() / "levels.txt";
	{
		SongLibrary library;
		EXPECT_EQ(library.Open(file), 0u);
		library.Set("MySong", { 100, -11.5f, 2.0f, 500, -14.25f });
		library.Set("Half Heard", { 45, -20.0f, 0.0f, 0, -28.0f });
		library.Set("Forgotten", { 100, -9.0f, 0.0f, 0, -28.0f });
		library.Set("Forgotten", {});
		library.Save();
	}

	SongLibrary library;
	EXPECT_EQ(library.Open(file), 2u);
	const SongLevels song = library.Find("mysong");
	EXPECT_TRUE(song.songPercent == 100 && song.songLufs == -11.5f && song.trimDb == 2.0f) << "keys ignore case";
	EXPECT_TRUE(song.previewBlocks == 500 && song.previewLufs == -14.25f);
	EXPECT_EQ(library.Find("HalfHeard").songPercent, 45u) << "and spaces, which separate the fields";
	EXPECT_EQ(library.Find("Forgotten").songPercent, 0u);
}

// The file of the mod this plugin comes from.
TEST(SongLibrary, ReadsTheOriginalModsFile) {
	const TestHelpers::TempDir folder("AudioNormalization-original-");
	const auto file = folder.Path() / "levels.txt";
	std::ofstream(file) << "# AudioNormalization cache v4 (format: songKey songCoveragePct songLufs manualTrimDb previewBlocks previewLufs)\n"
		"abcsong\t100\t-9.87\t0.00\t500\t-13.20\n"
		"\n"
		"broken line\n"
		"nansong\t100\tnan\t0.00\t0\t-28.00\n"
		"loudsong\t250\t12.00\t-99.00\t9999\t3.00\n";

	SongLibrary library;
	EXPECT_EQ(library.Open(file), 2u);
	EXPECT_FLOAT_EQ(library.Find("ABCSong").songLufs, -9.87f);
	const SongLevels loud = library.Find("loudsong");
	EXPECT_TRUE(loud.songPercent == 100 && loud.songLufs == 0.0f && loud.trimDb == -36.0f && loud.previewBlocks == 500)
		<< "impossible values are brought into range";
}

TEST(SongLibrary, SetsAnotherFormatAside) {
	const TestHelpers::TempDir folder("AudioNormalization-older-");
	const auto file = folder.Path() / "levels.txt";
	std::ofstream(file) << "# AudioNormalization cache v3\nsong\t1\t-9.0\t0.0\t0\t-28.0\n";

	SongLibrary library;
	EXPECT_EQ(library.Open(file), 0u);
	EXPECT_TRUE(std::filesystem::exists(folder.Path() / "levels.txt.old")) << "rather than overwriting it";
}
