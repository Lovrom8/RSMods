#nullable enable
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;

namespace RSMods.SetAndForget;

internal static class NativeCacheDelta
{
    [StructLayout(LayoutKind.Sequential)]
    private struct DeltaInput
    {
        public IntPtr Start;
        public nuint Size;
        public int Editable;
    }

    [DefaultDllImportSearchPaths(DllImportSearchPath.System32)]
    [DllImport("msdelta.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool ApplyDeltaProvidedB(long flags, DeltaInput source, DeltaInput delta,
        IntPtr target, nuint targetSize);

    internal static byte[] Apply(byte[] source, byte[] delta, int targetLength)
    {
        if (!OperatingSystem.IsWindows())
            throw new PlatformNotSupportedException("The cache preset requires Windows.");
        var target = new byte[targetLength];
        GCHandle sourcePin = default, deltaPin = default, targetPin = default;
        try
        {
            sourcePin = GCHandle.Alloc(source, GCHandleType.Pinned);
            deltaPin = GCHandle.Alloc(delta, GCHandleType.Pinned);
            targetPin = GCHandle.Alloc(target, GCHandleType.Pinned);
            if (!ApplyDeltaProvidedB(0,
                new DeltaInput { Start = sourcePin.AddrOfPinnedObject(), Size = (nuint)source.Length, Editable = 0 },
                new DeltaInput { Start = deltaPin.AddrOfPinnedObject(), Size = (nuint)delta.Length, Editable = 0 },
                targetPin.AddrOfPinnedObject(), (nuint)target.Length))
                throw new Win32Exception(Marshal.GetLastWin32Error(), "The cache preset could not be reconstructed.");
            return target;
        }
        finally
        {
            if (targetPin.IsAllocated) targetPin.Free();
            if (deltaPin.IsAllocated) deltaPin.Free();
            if (sourcePin.IsAllocated) sourcePin.Free();
        }
    }
}
