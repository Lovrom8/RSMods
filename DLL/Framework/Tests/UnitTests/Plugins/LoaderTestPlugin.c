/* The smallest real plugin, written in C against the ABI headers: one mod with one setting. With RSMODS_TEST_DIE set it
 * ends the process while it loads, without any clean-up, as a crash does. */
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include "Plugin/include/RSModsPlugin.h"
#include "Plugin/include/RSModsMods.h"

__declspec(dllimport) int LoaderTestHelperValue(void);

RS_PLUGIN_EXPORT int32_t RSCALL RSModsPluginMain(const RSHost* host) {
	if (GetEnvironmentVariableA("RSMODS_TEST_DIE", NULL, 0) != 0)
		TerminateProcess(GetCurrentProcess(), 3);

	const RSModsV1* mods = (const RSModsV1*)host->getInterface(RS_STR(RS_MODS_INTERFACE), RS_MODS_VERSION);
	if (!mods || LoaderTestHelperValue() != 42)
		return 0;

	RSModDesc desc = { 0 };
	desc.structSize = sizeof(desc);
	desc.id = RS_STR("LoaderTestMod");
	desc.settingsJson = RS_STR("[{\"key\":\"LoaderTestEnabled\",\"type\":\"Bool\",\"default\":\"on\",\"label\":\"Loader test\","
		"\"ini\":{\"section\":\"Plugin.LoaderTestMod\",\"name\":\"Enabled\"}}]");

	return mods->registerMod(&desc, NULL) ? 1 : 0;
}
