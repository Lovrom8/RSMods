using System;
using System.Runtime.InteropServices;
using Microsoft.Win32;

namespace RS2014_Mod_Installer.Core
{
    // Makes Explorer open .rsmod plugin packages with the installed configurator, which installs them.
    public static class PluginFileType
    {
        private const string Extension = ".rsmod";
        private const string TypeName = "RSMods.Plugin";

        private const int SHCNE_ASSOCCHANGED = 0x08000000;
        private const uint SHCNF_IDLIST = 0;

        [DllImport("shell32.dll")]
        private static extern void SHChangeNotify(int eventId, uint flags, IntPtr item1, IntPtr item2);

        // For the current user only, which needs no administrator.
        public static void Register(string configuratorPath)
        {
            using (RegistryKey classes = Registry.CurrentUser.CreateSubKey(@"Software\Classes"))
                Register(classes, configuratorPath);

            // Explorer shows the new icon and type without a sign-out.
            SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, IntPtr.Zero, IntPtr.Zero);
        }

        internal static void Register(RegistryKey classes, string configuratorPath)
        {
            SetDefault(classes, TypeName, "RSMods plugin");
            SetDefault(classes, $@"{TypeName}\DefaultIcon", $"\"{configuratorPath}\",0");
            SetDefault(classes, $@"{TypeName}\shell\open\command", $"\"{configuratorPath}\" \"%1\"");

            // Explorer would start one configurator per selected file, all installing at once.
            using (RegistryKey open = classes.CreateSubKey($@"{TypeName}\shell\open"))
                open.SetValue("MultiSelectModel", "Single");

            // Last, so the extension never points at a type that isn't complete.
            SetDefault(classes, Extension, TypeName);
        }

        private static void SetDefault(RegistryKey parent, string subKey, string value)
        {
            using RegistryKey key = parent.CreateSubKey(subKey);
            key.SetValue(null, value);
        }
    }
}
