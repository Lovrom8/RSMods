#include "Mods/EnumerationPackageFilter.hpp"

#include <array>

TEST(EnumerationPackageFilter, FilenameSuffix) {
	EXPECT_FALSE(EnumerationPackageFilter::HasPsarcSuffix(L"Buckethead.psarc - Shortcut.lnk"));
	EXPECT_TRUE(EnumerationPackageFilter::HasPsarcSuffix(L"_m.psarc"));
	EXPECT_TRUE(EnumerationPackageFilter::HasPsarcSuffix(L"song.psarc"));
	EXPECT_TRUE(EnumerationPackageFilter::HasPsarcSuffix(L"_P.PSARC"));
	EXPECT_TRUE(EnumerationPackageFilter::HasPsarcSuffix(L"x_p.psarc"));
	EXPECT_FALSE(EnumerationPackageFilter::HasPsarcSuffix(L"x_p.psarc - Shortcut.lnk"));
	EXPECT_FALSE(EnumerationPackageFilter::HasPsarcSuffix(L"x.psarc.bak"));
}

TEST(EnumerationPackageFilter, HeaderMagic) {
	constexpr std::array<unsigned char, 4> valid{ 'P', 'S', 'A', 'R' };
	constexpr std::array<unsigned char, 4> invalid{ 'N', 'O', 'P', 'E' };
	EXPECT_TRUE(EnumerationPackageFilter::HasPsarcMagic(valid.data(), valid.size()));
	EXPECT_FALSE(EnumerationPackageFilter::HasPsarcMagic(invalid.data(), invalid.size()));
	EXPECT_FALSE(EnumerationPackageFilter::HasPsarcMagic(valid.data(), 3));

	constexpr std::array<unsigned char, 4> extended{ 'P', 'S', 'X', 'R' };
	EXPECT_TRUE(EnumerationPackageFilter::HasPsarcMagic(extended.data(), extended.size()));
}
