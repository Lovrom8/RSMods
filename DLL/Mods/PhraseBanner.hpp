#pragma once

#include "../Framework/Framework.hpp"

namespace PhraseBanner {
	/// <summary>
	/// Installs the game memory patches. False, with nothing changed, if any site differs from the running build.
	/// </summary>
	bool Install();

	/// <summary>
	/// Returns the shader that should actually be bound: our vertex texture version of a banner shader
	/// when the banner has too many phrases, otherwise the input. Render thread.
	/// </summary>
	IDirect3DVertexShader9* OnSetVertexShader(IDirect3DDevice9* pDevice, IDirect3DVertexShader9* shader);

	/// <summary>
	/// Called after a successful device reset. Shader pointers can be reused after a reset, so forget what we classified.
	/// </summary>
	void OnDeviceReset();
}

// Draws banners with more than 108 phrases through its own vertex shaders. It has no settings: the fix is always on.
class PhraseBannerMod : public Framework::IMod {
public:
	MOD_ID(PhraseBannerMod)
	bool IsEnabled(const Framework::ModContext&) const override;
	void OnInitialize(Framework::ModContext& c) override;
};
