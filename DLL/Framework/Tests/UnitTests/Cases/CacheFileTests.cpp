#include "Framework/CacheFile.hpp"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace {
	using namespace Framework::CacheFile;

	const std::map<uint32_t, uint32_t> versions = { { kEnumeration, 1 }, { kVfs, 1 } };

	const std::string identity = "root C:/Game/; exe 1,2; pe 3,4";

	Sections Sample() {
		Sections sections;
		sections[kEnumeration] = { 1, { 1, 2, 3, 4, 5 } };
		sections[kVfs] = { 1, { 9, 8, 7 } };
		return sections;
	}

	// Offset of a section's payload, found by walking the layout Build writes.
	size_t PayloadAt(const std::vector<unsigned char>& bytes, uint32_t wanted) {
		Reader in{ bytes.data(), bytes.size() };
		uint32_t value = 0;
		uint64_t sum = 0;
		std::string identityRead;
		in.Get32(value);
		in.Get32(value);
		in.GetBytes(identityRead, kMaxIdentity);
		uint32_t count = 0;
		in.Get32(count);
		in.Get64(sum);
		for (uint32_t i = 0; i < count; ++i) {
			uint32_t id = 0;
			uint32_t size = 0;
			in.Get32(id);
			in.Get32(value);
			in.Get64(sum);
			in.Get32(size);
			if (id == wanted) return in.at;
			in.at += size;
		}
		return 0;
	}

	size_t VersionAt(const std::vector<unsigned char>& bytes, uint32_t wanted) {
		return PayloadAt(bytes, wanted) - 4 - 8 - 4;
	}

	std::vector<unsigned char> SampleFile() {
		return Build(identity, Sample());
	}
}

// Saved caches and the enumeration cache inside them depend on this layout.
TEST(CacheFile, BytesOnDiskStayTheSame) {
	std::vector<unsigned char> out;
	Put32(out, 0x01020304);
	Put64(out, 0x1112131415161718);
	PutBytes(out, "ab", 2);

	const std::vector<unsigned char> expected = {
		0x04, 0x03, 0x02, 0x01,
		0x18, 0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11,
		0x02, 0x00, 0x00, 0x00, 'a', 'b',
	};
	EXPECT_EQ(out, expected);
	EXPECT_EQ(Fnv64("foobar", 6), 0x85944171f73967e8ull);
	EXPECT_EQ(Fnv64("bar", 3, Fnv64("foo", 3)), Fnv64("foobar", 6));
}

TEST(CacheFile, RoundTrip) {
	const auto bytes = SampleFile();
	const auto parsed = Parse(bytes, identity, versions);
	EXPECT_TRUE(parsed.status == Status::Ok) << "round trip status";
	EXPECT_TRUE(parsed.sections.size() == 2) << "round trip keeps both sections";
	EXPECT_TRUE(parsed.sections.at(kEnumeration).payload == Sample()[kEnumeration].payload) << "round trip enumeration payload";
	EXPECT_TRUE(parsed.sections.at(kVfs).payload == Sample()[kVfs].payload) << "round trip vfs payload";
	EXPECT_TRUE(parsed.dropped.empty() && !parsed.truncated) << "round trip drops nothing";
}

TEST(CacheFile, CorruptSection) {
	auto damaged = SampleFile();
	damaged[PayloadAt(damaged, kEnumeration)] ^= 0xFF;
	const auto parsed = Parse(damaged, identity, versions);
	EXPECT_TRUE(parsed.status == Status::Ok) << "corrupt section keeps the file";
	EXPECT_TRUE(!parsed.sections.count(kEnumeration)) << "corrupt section dropped";
	EXPECT_TRUE(parsed.sections.count(kVfs) == 1) << "other section kept after corruption";
	EXPECT_TRUE(parsed.dropped.size() == 1 && parsed.dropped[0] == kEnumeration) << "corrupt section reported";
}

TEST(CacheFile, VersionBump) {
	const auto bytes = SampleFile();
	auto bumped = bytes;
	bumped[VersionAt(bumped, kVfs)] = 2;
	const auto parsed = Parse(bumped, identity, versions);
	EXPECT_TRUE(parsed.status == Status::Ok) << "version bump keeps the file";
	EXPECT_TRUE(!parsed.sections.count(kVfs)) << "bumped section dropped";
	EXPECT_TRUE(parsed.sections.count(kEnumeration) == 1) << "other section kept after version bump";
	const auto newer = Parse(bytes, identity, { { kEnumeration, 1 }, { kVfs, 2 } });
	EXPECT_TRUE(!newer.sections.count(kVfs) && newer.sections.count(kEnumeration) == 1) << "owner version bump drops only its section";
}

TEST(CacheFile, UnknownSection) {
	Sections withUnknown = Sample();
	withUnknown[77] = { 1, { 1 } };
	const auto parsed = Parse(Build(identity, withUnknown), identity, versions);
	EXPECT_TRUE(parsed.sections.size() == 2 && parsed.dropped.size() == 1) << "unknown section dropped alone";
}

TEST(CacheFile, IdentityMismatch) {
	const auto parsed = Parse(SampleFile(), "root D:/Other/; exe 1,2; pe 3,4", versions);
	EXPECT_TRUE(parsed.status == Status::OtherIdentity) << "identity mismatch reported";
	EXPECT_TRUE(parsed.sections.empty()) << "identity mismatch drops all sections";
}

TEST(CacheFile, DamagedHeaderAndFormat) {
	const auto bytes = SampleFile();
	auto header = bytes;
	header[14] ^= 0x01;
	const auto parsed = Parse(header, identity, versions);
	EXPECT_TRUE(parsed.status == Status::Damaged && parsed.sections.empty()) << "damaged header drops all sections";
	auto format = bytes;
	format[4] = 9;
	EXPECT_TRUE(Parse(format, identity, versions).status == Status::OtherFormat) << "other file format reported";
}

TEST(CacheFile, Truncated) {
	const auto bytes = SampleFile();
	auto cut = bytes;
	cut.resize(PayloadAt(bytes, kVfs) + 1);
	const auto parsed = Parse(cut, identity, versions);
	EXPECT_TRUE(parsed.status == Status::Ok && parsed.truncated) << "truncated file reported";
	EXPECT_TRUE(parsed.sections.count(kEnumeration) == 1 && !parsed.sections.count(kVfs)) << "truncated file keeps whole sections";
	for (size_t size = 0; size < bytes.size(); ++size) {
		const std::vector<unsigned char> prefix(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size));
		const auto partial = Parse(prefix, identity, versions);
		EXPECT_TRUE(partial.sections.size() < 2) << "every prefix loses at least one section";
	}
	EXPECT_TRUE(Parse({}, identity, versions).status == Status::Damaged) << "empty file is damaged";
}

TEST(CacheFile, TrailingBytes) {
	auto trailing = SampleFile();
	trailing.push_back(0);
	const auto parsed = Parse(trailing, identity, versions);
	EXPECT_TRUE(parsed.sections.size() == 2 && parsed.truncated) << "trailing bytes reported, sections kept";
}
