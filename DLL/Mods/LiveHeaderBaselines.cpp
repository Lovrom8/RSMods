#include "../stdafx.h"
#include "LiveHeaderBaselines.hpp"

#include "EnumerationPackage.hpp"
#include "SongSources.hpp"

using LiveHeaderEdits::Entries;

namespace {
	struct OpenPackage {
		EnumerationPackage::Package contents;
		unsigned char header[32]{};
	};

	bool Open(const std::wstring& path, EnumerationPackage::Inflate inflate, OpenPackage& package) {
		return EnumerationPackage::Open(path, package.contents)
			&& EnumerationPackage::ReadIndex(package.contents, package.header)
			&& EnumerationPackage::Parse(package.contents, package.header, inflate);
	}

	std::optional<Entries> ReadMember(OpenPackage& package, std::uint32_t index, EnumerationPackage::Inflate inflate) {
		const std::uint32_t tocSize = EnumerationPackage::Big32(package.header + 12);
		const std::uint32_t entries = EnumerationPackage::Big32(package.header + 20);

		std::vector<unsigned char> content;
		if (!EnumerationPackage::ReadEntry(package.contents, index, tocSize, entries, inflate, content))
			return std::nullopt;

		const std::string_view text(reinterpret_cast<const char*>(content.data()), content.size());
		LiveHeaderEdits::Parsed parsed = LiveHeaderEdits::ParseHeader(text);
		if (!parsed.refusal.empty())
			return std::nullopt;

		return std::move(parsed.entries);
	}

	void ReadPackage(const std::wstring& path, const std::set<std::string>& members,
		EnumerationPackage::Inflate inflate, std::map<std::string, Entries>& found) {
		OpenPackage package;
		if (!Open(path, inflate, package))
			return;

		for (const std::string& member : members) {
			if (found.contains(member))
				continue;

			const auto index = EnumerationPackage::FindEntryIndex(package.contents, member);
			if (!index)
				continue;

			auto entries = ReadMember(package, *index, inflate);
			if (entries)
				found.emplace(member, std::move(*entries));
		}
	}
}

std::map<std::string, Entries> LiveHeaderBaselines::Read(const std::set<std::string>& members, std::stop_token stop) {
	std::map<std::string, Entries> found;
	const auto inflate = reinterpret_cast<EnumerationPackage::Inflate>(Offsets::func_enumInflate.Get());
	if (!inflate)
		return found;

	for (const std::wstring& path : SongSources::PackagePaths()) {
		if (stop.stop_requested() || found.size() == members.size())
			break;

		ReadPackage(path, members, inflate, found);
	}

	return found;
}
