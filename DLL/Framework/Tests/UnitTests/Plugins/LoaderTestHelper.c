/* A dependency the test plugin imports. It sits only in the plugin's folder, so the plugin loads only if the loader
 * resolves dependencies from there. A copy also stands in for a plugin DLL without RSModsPluginMain. */
__declspec(dllexport) int LoaderTestHelperValue(void) {
	return 42;
}
