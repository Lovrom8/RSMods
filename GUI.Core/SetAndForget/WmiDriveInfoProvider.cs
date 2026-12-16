using System;
using System.Linq;
using System.Management;
using System.Runtime.Versioning;

namespace RSMods.SetAndForget
{
    /// <summary>
    /// Resolves a drive's physical media type via WMI (Windows 8+). Best-effort: any failure resolves to
    /// <see cref="DriveMediaType.Unspecified"/>, leaving the frontend to ask the user.
    /// </summary>
    public sealed class WmiDriveInfoProvider : IDriveInfoProvider
    {
        public (DriveMediaType Type, bool IsNVMe) GetDriveType(char driveLetter)
        {
            if (!DoesOSSupportReadingDriveTypes()) // This may not work on Win7, MSDN says its for >= Win8
                return (DriveMediaType.Unspecified, false);

            try
            {
                ManagementScope scope = new(@"\\.\root\microsoft\windows\storage");
                scope.Connect();

                uint? diskNumber = GetDiskNumber(scope, driveLetter);

                if (diskNumber == null)
                    return (DriveMediaType.Unspecified, false);

                return GetDriveSpecifications(scope, diskNumber.Value);
            }
            catch (Exception)
            {
                // Best effort: WMI can fail in more ways than ManagementException, such as a TypeInitializationException
                // when its native helper (wminet_utils.dll) is missing. Any failure leaves the choice to the user.
                return (DriveMediaType.Unspecified, false);
            }
        }

        [SupportedOSPlatformGuard("windows")]
        private static bool DoesOSSupportReadingDriveTypes()
        {
            // WMI is Windows-only; Windows 8 and later. OS Chart here: https://stackoverflow.com/a/2819962
            return OperatingSystem.IsWindowsVersionAtLeast(6, 2);
        }

        [SupportedOSPlatform("windows")]
        private static uint? GetDiskNumber(ManagementScope scope, char driveLetter)
        {
            string query = $"SELECT DiskNumber FROM MSFT_Partition WHERE DriveLetter = '{driveLetter}'";

            using var searcher = new ManagementObjectSearcher(scope, new ObjectQuery(query));
            using var results = searcher.Get();

            var partition = results.Cast<ManagementObject>().FirstOrDefault();

            if (partition == null)
                return null;

            return Convert.ToUInt32(partition["DiskNumber"]);
        }

        [SupportedOSPlatform("windows")]
        private static (DriveMediaType Type, bool IsNVMe) GetDriveSpecifications(ManagementScope scope, uint diskNumber)
        {
            string query = $"SELECT MediaType, BusType FROM MSFT_PhysicalDisk WHERE DeviceId = '{diskNumber}'";

            using var searcher = new ManagementObjectSearcher(scope, new ObjectQuery(query));
            using var results = searcher.Get();

            var disk = results.Cast<ManagementObject>().FirstOrDefault();

            if (disk == null)
                return (DriveMediaType.Unspecified, false);

            DriveMediaType type = Convert.ToInt16(disk["MediaType"]) switch
            {
                3 => DriveMediaType.Hdd,
                4 => DriveMediaType.Ssd,
                5 => DriveMediaType.Scm,
                _ => DriveMediaType.Unspecified,
            };

            bool isNVMe = Convert.ToInt16(disk["BusType"]) == 17;

            return (type, isNVMe);
        }
    }
}
