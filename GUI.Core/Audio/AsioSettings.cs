using System;
using System.IO;
using RSMods.Core;

namespace RSMods.ASIO
{
    public enum WasapiOutputMode
    {
        Prompt = -1,
        Off = 0,
        On = 1
    }

    /// <summary>
    /// Reads and writes one RS_ASIO.ini file. The host supplies the path so this settings model has no
    /// dependency on install-location discovery or a particular UI framework. Booleans are written as 1/0,
    /// the format RS_ASIO's own default file uses and the WinForms configurator always wrote.
    /// RS_ASIO forks add keys of their own, so an existing file is only changed where a setting is.
    /// </summary>
    public sealed class AsioSettings
    {
        public const string DefaultFileName = "RS_ASIO.ini";

        private readonly IniManager _ini;

        public AsioSettings(string filePath)
        {
            if (string.IsNullOrWhiteSpace(filePath))
                throw new ArgumentException("An RS_ASIO.ini path is required.", nameof(filePath));

            FilePath = filePath;
            // A missing file is created whole; an existing one isn't filled with our defaults, which a fork may not share.
            _ini = new IniManager(filePath, fillDefaults: !File.Exists(filePath));
            _ini.Load();
            _ini.SetSectionComments("[Asio]",
            [
                "; available buffer size modes:",
                ";    driver - respect buffer size setting set in the driver",
                ";    host   - use a buffer size as close as possible to that requested by the host application",
                ";    custom - use the buffer size specified in CustomBufferSize field"
            ]);

            Config = new ConfigSettings(_ini);
            Config.MoveLegacyWasapiOutputs();
            AsioSection = new AsioSectionSettings(_ini);
            Output = new OutputSettings(_ini);
            Input0 = new InputSettings(_ini, "[Asio.Input.0]", 0);
            Input1 = new Input1Settings(_ini);
            InputMic = new InputSettings(_ini, "[Asio.Input.Mic]", 1);
        }

        public string FilePath { get; }
        public bool SettingsExist => File.Exists(FilePath);
        public ConfigSettings Config { get; }
        public AsioSectionSettings AsioSection { get; }
        public OutputSettings Output { get; }
        public InputSettings Input0 { get; }
        public Input1Settings Input1 { get; }
        public InputSettings InputMic { get; }

        public event Action<IniValidationWarning> ValidationWarning
        {
            add => _ini.ValidationWarning += value;
            remove => _ini.ValidationWarning -= value;
        }

        public void Save() => _ini.Save();

        /// <summary>Coalesces the setters' per-property saves into one write when the scope is disposed.</summary>
        public IDisposable SuspendSave() => _ini.SuspendSave();

        public sealed class ConfigSettings
        {
            private const string SectionName = "[Config]";

            // Earlier builds of this GUI wrote the setting under this name, which RS_ASIO never read.
            private const string LegacyWasapiOutputsKey = "WasapiOutputs";

            private readonly IniManager _ini;
            private readonly IniSection _section;

            internal ConfigSettings(IniManager ini)
            {
                _ini = ini;
                _section = new IniSection(ini, SectionName, numericBools: true);
            }

            // The screen shows the old key's value, so it's moved where RS_ASIO reads it as soon as the file is
            // loaded, not only once the setting is edited.
            internal void MoveLegacyWasapiOutputs()
            {
                if (_ini.TryGetString(SectionName, nameof(EnableWasapiOutputs), out _) ||
                    !_ini.TryGetString(SectionName, LegacyWasapiOutputsKey, out string legacy))
                    return;

                _ini.SetString(SectionName, nameof(EnableWasapiOutputs), legacy);
                _ini.RemoveKey(SectionName, LegacyWasapiOutputsKey);
                try
                {
                    _ini.Save();
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
                {
                    // The move stays in memory, so the next save writes it.
                }
            }

            public WasapiOutputMode EnableWasapiOutputs
            {
                get => _section.GetEnumInt(WasapiOutputMode.Off);
                set
                {
                    _section.SetEnumInt(value);
                    _ini.RemoveKey(SectionName, LegacyWasapiOutputsKey);
                    _section.Save();
                }
            }

            public bool EnableWasapiInputs { get => _section.GetBool(); set { _section.SetBool(value); _section.Save(); } }
            public bool EnableAsio { get => _section.GetBool(true); set { _section.SetBool(value); _section.Save(); } }
        }

        public sealed class AsioSectionSettings
        {
            private const string SectionName = "[Asio]";
            private readonly IniManager _ini;
            private readonly IniSection _section;

            internal AsioSectionSettings(IniManager ini)
            {
                _ini = ini;
                _section = new IniSection(ini, SectionName, numericBools: true);
            }

            public string BufferSizeMode { get => _section.GetString("driver"); set { _section.SetString(value); _section.Save(); } }
            public int CustomBufferSize
            {
                get => _ini.TryGetString(SectionName, nameof(CustomBufferSize), out _)
                    ? _section.GetInt(RsAsioLimits.CustomBufferSizeDefault)
                    : RsAsioLimits.CustomBufferSizeDefault;
                set
                {
                    bool missing = !_ini.TryGetString(SectionName, nameof(CustomBufferSize), out _);
                    if (missing && value == RsAsioLimits.CustomBufferSizeDefault)
                        return;

                    _section.SetInt(value);
                    _section.Save();
                }
            }

            public int? CustomBufferSizeOverride
            {
                get => _ini.TryGetString(SectionName, nameof(CustomBufferSize), out _)
                    ? _section.GetInt(RsAsioLimits.CustomBufferSizeDefault, nameof(CustomBufferSize))
                    : null;
                set
                {
                    if (value.HasValue)
                        CustomBufferSize = value.Value;
                }
            }
        }

        public sealed class OutputSettings
        {
            private readonly IniSection _section;

            internal OutputSettings(IniManager ini) => _section = new IniSection(ini, "[Asio.Output]", numericBools: true);

            // Driver= blank when Disabled; not commented.
            public bool Disabled { get => Driver == ""; set { Driver = value ? "" : Driver; } }
            public string Driver { get => _section.GetString(); set { _section.SetString(value); _section.Save(); } }
            public int BaseChannel { get => _section.GetInt(0); set { _section.SetInt(value); _section.Save(); } }
            public int? AltBaseChannel { get => _section.GetNullableInt(); set { _section.SetNullableInt(value); _section.Save(); } }
            public bool EnableSoftwareEndpointVolumeControl { get => _section.GetBool(true); set { _section.SetBool(value); _section.Save(); } }
            public bool EnableSoftwareMasterVolumeControl { get => _section.GetBool(true); set { _section.SetBool(value); _section.Save(); } }
            public int SoftwareMasterVolumePercent { get => _section.GetInt(100); set { _section.SetInt(value); _section.Save(); } }
            public bool? EnableRefCountHack { get => _section.GetNullableBool(); set { _section.SetNullableBool(value); _section.Save(); } }
        }

        public sealed class InputSettings
        {
            private readonly IniSection _section;
            private readonly int _channelDefault;

            internal InputSettings(IniManager ini, string sectionName, int channelDefault)
            {
                _section = new IniSection(ini, sectionName, numericBools: true);
                _channelDefault = channelDefault;
            }

            public bool Disabled { get => Driver == ""; set { Driver = value ? "" : Driver; } }
            public string Driver { get => _section.GetString(); set { _section.SetString(value); _section.Save(); } }
            public int Channel { get => _section.GetInt(_channelDefault); set { _section.SetInt(value); _section.Save(); } }
            public bool EnableSoftwareEndpointVolumeControl { get => _section.GetBool(true); set { _section.SetBool(value); _section.Save(); } }
            public bool EnableSoftwareMasterVolumeControl { get => _section.GetBool(true); set { _section.SetBool(value); _section.Save(); } }
            public int SoftwareMasterVolumePercent { get => _section.GetInt(100); set { _section.SetInt(value); _section.Save(); } }
            public bool? EnableRefCountHack { get => _section.GetNullableBool(); set { _section.SetNullableBool(value); _section.Save(); } }
        }

        public sealed class Input1Settings
        {
            private const string SectionName = "[Asio.Input.1]";
            private readonly IniManager _ini;
            private readonly IniSection _section;

            internal Input1Settings(IniManager ini)
            {
                _ini = ini;
                _section = new IniSection(ini, SectionName, numericBools: true);
            }

            // Input1 disabled = ;Driver=value (commented out, value preserved).
            public bool Disabled
            {
                get => _ini.IsCommented(SectionName, "Driver");
                set
                {
                    if (value == Disabled)
                        return;
                    _ini.SetCommentedString(SectionName, "Driver", Driver, value);
                    _ini.Save();
                }
            }

            public string Driver
            {
                get => _ini.IsCommented(SectionName, "Driver")
                    ? _ini.GetCommentedString(SectionName, "Driver")
                    : _section.GetString();
                set
                {
                    // Setting a disabled input's driver keeps it disabled.
                    if (Disabled)
                        _ini.SetCommentedString(SectionName, "Driver", value, commented: true);
                    else
                        _section.SetString(value);
                    _section.Save();
                }
            }

            public int Channel { get => _section.GetInt(1); set { _section.SetInt(value); _section.Save(); } }
            public bool EnableSoftwareEndpointVolumeControl { get => _section.GetBool(true); set { _section.SetBool(value); _section.Save(); } }
            public bool EnableSoftwareMasterVolumeControl { get => _section.GetBool(true); set { _section.SetBool(value); _section.Save(); } }
            public int SoftwareMasterVolumePercent { get => _section.GetInt(100); set { _section.SetInt(value); _section.Save(); } }
            public bool? EnableRefCountHack { get => _section.GetNullableBool(); set { _section.SetNullableBool(value); _section.Save(); } }
        }
    }
}
