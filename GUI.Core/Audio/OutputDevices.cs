using System;
using System.Collections.Generic;
using NAudio.CoreAudioApi;

namespace RSMods.Audio
{
    public sealed record WasapiOutputDevice(string Id, string FriendlyName);

    public static class OutputDevices
    {
        public static List<WasapiOutputDevice> ActiveDevices()
        {
            var devices = new List<WasapiOutputDevice>();
            if (!OperatingSystem.IsWindows())
                return devices;

            try
            {
                using var enumerator = new MMDeviceEnumerator();
                foreach (MMDevice device in enumerator.EnumerateAudioEndPoints(DataFlow.Render, DeviceState.Active))
                {
                    using (device)
                        devices.Add(new WasapiOutputDevice(device.ID, device.FriendlyName));
                }
            }
            catch
            {
                // Best-effort detection; leave the list empty on any core-audio failure.
            }

            return devices;
        }
    }
}
