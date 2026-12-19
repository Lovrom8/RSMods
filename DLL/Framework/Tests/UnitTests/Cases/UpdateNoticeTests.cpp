#include "Framework/UpdateNotice.hpp"

#include <optional>
#include <string>
#include <vector>

using namespace Framework::UpdateNotice;

namespace {
	bool Newer(const char* remote, const char* local) {
		const auto r = ParseVersion(remote);
		const auto l = ParseVersion(local);
		return r && l && IsNewer(*r, *l);
	}

	CheckRecord SampleRecord() {
		CheckRecord record;
		record.checkedAt = 1700000000;
		record.jitter = 3 * 24 * 60 * 60;
		record.modsRepo = "Lovrom8/RSMods";
		record.modsTag = "RSModsInstaller-v1.2.9.0_OnCommit";
		record.asioTag = "";
		return record;
	}
}

TEST(UpdateNotice, ParseVersion) {
	EXPECT_TRUE((ParseVersion("RSModsInstaller-v1.2.8.4_OnCommit") == Version{ 1, 2, 8, 4 })) << "installer tag";
	EXPECT_TRUE((ParseVersion("v0.7.5") == Version{ 0, 7, 5, 0 })) << "asio tag";
	EXPECT_TRUE((ParseVersion("1.2.8.4-abc1234") == Version{ 1, 2, 8, 4 })) << "version with sha";
	EXPECT_TRUE((ParseVersion("v7-beta 2.1") == Version{ 2, 1, 0, 0 })) << "lone number skipped";
	EXPECT_TRUE((ParseVersion("v1.2.3.4.5") == Version{ 1, 2, 3, 4 })) << "fifth component ignored";
	EXPECT_TRUE(!ParseVersion("latest")) << "no digits";
	EXPECT_TRUE(!ParseVersion("v7")) << "single number";
	EXPECT_TRUE(!ParseVersion("")) << "empty";
	EXPECT_TRUE(!ParseVersion("1.2345678901")) << "overlong component";
}

TEST(UpdateNotice, IsNewer) {
	EXPECT_TRUE(Newer("0.7.6", "0.7.5")) << "patch bump";
	EXPECT_TRUE(Newer("1.10.0", "1.9.9")) << "numeric not lexical";
	EXPECT_TRUE(Newer("1.2.8.5", "1.2.8.4")) << "build bump";
	EXPECT_TRUE(Newer("1.2.9", "1.2.8.4")) << "shorter remote still newer";
	EXPECT_TRUE(!Newer("0.7.5", "0.7.5")) << "equal";
	EXPECT_TRUE(!Newer("1.2.8", "1.2.8.0")) << "missing component is zero";
	EXPECT_TRUE(!Newer("0.7.4", "0.7.5")) << "older remote";
	EXPECT_TRUE(!Newer("1.2.8.3", "1.2.9")) << "newer local never matches";
}

TEST(UpdateNotice, ExtractJsonString) {
	const std::string release = "{\"url\":\"x\",\"tag_name\": \"v0.7.6\",\"name\":\"v0.7.6\"}";
	EXPECT_TRUE(ExtractJsonString(release, "tag_name") == std::string("v0.7.6")) << "tag_name";
	EXPECT_TRUE(!ExtractJsonString(release, "missing")) << "missing key";
	EXPECT_TRUE(!ExtractJsonString("{\"tag_name\":\"a\\\"b\"}", "tag_name")) << "escaped value rejected";
	EXPECT_TRUE(!ExtractJsonString("{\"tag_name\":null}", "tag_name")) << "null value";
	EXPECT_TRUE(!ExtractJsonString("{\"message\":\"API rate limit exceeded\"}", "tag_name")) << "rate limit body";
}

TEST(UpdateNotice, FormatVersion) {
	EXPECT_TRUE(FormatVersion({ 1, 2, 8, 4 }) == "1.2.8.4") << "format four";
	EXPECT_TRUE(FormatVersion({ 0, 7, 5, 0 }) == "0.7.5") << "format drops trailing zero";
	EXPECT_TRUE(FormatVersion({ 1, 0, 0, 0 }) == "1.0") << "format keeps two";
}

TEST(UpdateNotice, CheckTagAndBody) {
	EXPECT_TRUE(!CheckTag("RS_ASIO", { 0, 7, 5, 0 }, "v0.7.5")) << "no update when equal";
	EXPECT_TRUE(!CheckTag("RS_ASIO", { 0, 7, 5, 0 }, "garbage")) << "no update on garbage tag";
	const auto asio = CheckTag("RS_ASIO", { 0, 7, 5, 0 }, "v0.7.6");
	const auto mods = CheckTag("RSMods", { 1, 2, 8, 4 }, "RSModsInstaller-v1.2.9.0_OnCommit");
	EXPECT_TRUE(asio && mods) << "updates found";

	EXPECT_TRUE(BuildBody(std::vector<Candidate>{}).empty()) << "empty body when nothing newer";
	if (asio && mods) {
		EXPECT_TRUE(BuildBody(std::vector<Candidate>{ *mods }) ==
			"RSMods 1.2.9 (installed 1.2.8.4). Get it from the RSMods releases page on GitHub.")
			<< "single body";
		EXPECT_TRUE(BuildBody(std::vector<Candidate>{ *asio }) ==
			"RS_ASIO 0.7.6 (installed 0.7.5). Get it from the RS_ASIO releases page on GitHub.")
			<< "single asio body";
		EXPECT_TRUE(BuildBody(std::vector<Candidate>{ *mods, *asio }) ==
			"RSMods 1.2.9 (installed 1.2.8.4), RS_ASIO 0.7.6 (installed 0.7.5). "
			"Get them from their GitHub releases pages.") << "double body";
	}
}

TEST(UpdateNotice, Record) {
	const CheckRecord record = SampleRecord();
	const auto encoded = EncodeRecord(record);
	const auto decoded = DecodeRecord(encoded);
	EXPECT_TRUE(decoded && decoded->checkedAt == record.checkedAt && decoded->jitter == record.jitter &&
		decoded->modsRepo == record.modsRepo && decoded->modsTag == record.modsTag && decoded->asioTag.empty())
		<< "record round trip";
	CheckRecord withoutRepo = record;
	withoutRepo.modsRepo.clear();
	auto older = EncodeRecord(withoutRepo);
	older.erase(older.begin() + 12, older.begin() + 16);
	EXPECT_TRUE(!DecodeRecord(older)) << "record from before the repo was stored rejected";
	auto truncated = encoded;
	truncated.pop_back();
	EXPECT_TRUE(!DecodeRecord(truncated)) << "truncated record rejected";
	auto trailing = encoded;
	trailing.push_back(0);
	EXPECT_TRUE(!DecodeRecord(trailing)) << "trailing bytes rejected";
	EXPECT_TRUE(!DecodeRecord({})) << "empty record rejected";
	CheckRecord oversized = record;
	oversized.asioTag = std::string(kMaxTagBytes + 1, 'x');
	EXPECT_TRUE(!DecodeRecord(EncodeRecord(oversized))) << "oversized tag rejected";
	CheckRecord badJitter = record;
	badJitter.jitter = kMaxJitterSeconds;
	EXPECT_TRUE(!DecodeRecord(EncodeRecord(badJitter))) << "jitter out of range rejected";
}

TEST(UpdateNotice, Freshness) {
	const CheckRecord record = SampleRecord();
	EXPECT_TRUE(JitterFromSeed(0xFFFFFFFFu) < kMaxJitterSeconds) << "jitter in range";
	const uint64_t limit = record.checkedAt + kCheckIntervalSeconds + record.jitter;
	EXPECT_TRUE(IsFresh(record, record.checkedAt)) << "fresh right after the check";
	EXPECT_TRUE(IsFresh(record, limit - 1)) << "fresh just before the limit";
	EXPECT_TRUE(!IsFresh(record, limit)) << "stale at the limit";
	EXPECT_TRUE(!IsFresh(record, record.checkedAt - 1)) << "clock set back is stale";
	EXPECT_TRUE(AgeDays(record, record.checkedAt + 5 * 24 * 60 * 60 + 100) == 5) << "age in days";
}

TEST(UpdateNotice, FindUpdates) {
	const std::optional<Version> localMods = Version{ 1, 2, 8, 4 };
	const std::optional<Version> localAsio = Version{ 0, 7, 5, 0 };
	EXPECT_TRUE(FindUpdates("RSMods", localMods, "RSModsInstaller-v1.2.9.0_OnCommit", localAsio, "v0.7.5").size() == 1) << "stored tags: one update";
	EXPECT_TRUE(FindUpdates("RSMods", localMods, "RSModsInstaller-v1.2.9.0_OnCommit", localAsio, "v0.7.6").size() == 2) << "stored tags: two updates";
	EXPECT_TRUE(FindUpdates("RSMods", Version{ 1, 2, 9, 0 }, "RSModsInstaller-v1.2.9.0_OnCommit", localAsio, "").empty()) << "installed since: no claim";
	EXPECT_TRUE(FindUpdates("RSMods", localMods, "", std::nullopt, "v0.7.6").empty()) << "empty tag and absent RS_ASIO give none";
	const auto custom = FindUpdates("RocksmithAudioBridge", Version{ 0, 3, 0, 0 }, "v0.4.0", std::nullopt, "");
	EXPECT_TRUE(custom.size() == 1 && custom[0].name == "RocksmithAudioBridge") << "custom build: named by its repo";
}
