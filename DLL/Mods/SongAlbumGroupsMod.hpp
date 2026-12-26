#pragma once

#include "../Framework/Framework.hpp"

// Groups songs by album inside the stock ARTIST sort, with a heading per album in place of the first letters.
class SongAlbumGroupsMod : public Framework::IMod {
public:
	MOD_ID(SongAlbumGroupsMod)
	Framework::SettingDefs Settings() const override;
	bool IsEnabled(const Framework::ModContext& c) const override;

	void OnEnabled(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;

private:
	bool installed = false;
};
