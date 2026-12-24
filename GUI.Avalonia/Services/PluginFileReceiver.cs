using System.Diagnostics;
using System.Runtime.InteropServices;
using Avalonia.Controls;
using Avalonia.Threading;
using RSMods.Core.Settings;
using RSMods.Util;

namespace RSMods.Services;

/// <summary>
/// Opens a plugin package from Explorer, which starts RSMods with the file's path. When RSMods is running already, the
/// new instance hands the path to it and exits, so there is one window and one writer of RSMods.ini.
/// </summary>
internal static class PluginFileReceiver
{
    private const uint WM_COPYDATA = 0x004A;
    private const int SW_RESTORE = 9;

    // COPYDATASTRUCT.dwData; 1 is a setting changed in the game.
    private const int PluginFileData = 2;

    // The other instance may only just have been started.
    private static readonly TimeSpan WindowTimeout = TimeSpan.FromSeconds(20);

    // It answers before it installs, but its window may be busy for a moment.
    private const uint AnswerTimeoutMs = 5000;

    private delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);

    [DllImport("user32.dll")]
    private static extern bool EnumWindows(EnumWindowsProc callback, IntPtr lParam);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr GetProp(IntPtr hWnd, string name);

    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint processId);

    [DllImport("user32.dll")]
    private static extern bool AllowSetForegroundWindow(uint processId);

    [DllImport("user32.dll")]
    private static extern bool IsIconic(IntPtr hWnd);

    [DllImport("user32.dll")]
    private static extern bool ShowWindow(IntPtr hWnd, int command);

    /// <summary>The package RSMods was started with, or null.</summary>
    public static string? PackageFrom(IReadOnlyList<string> args) =>
        args is [var path] && PluginPackage.HasPackageName(path) ? Path.GetFullPath(path) : null;

    /// <summary>Waits for the window of the RSMods that is running or starting. False when it didn't take the package.</summary>
    public static bool SendToRunning(string package)
    {
        if (!OperatingSystem.IsWindows())
            return false;

        IntPtr window = WaitForRunningWindow();
        if (window == IntPtr.Zero)
            return false;

        // Windows lets only the program the player just started pass the foreground on.
        GetWindowThreadProcessId(window, out uint processId);
        AllowSetForegroundWindow(processId);

        return WinMsgUtil.CopyData.Send(window, PluginFileData, package, AnswerTimeoutMs, Unicode: true) != UIntPtr.Zero;
    }

    /// <summary>Calls <paramref name="open"/> with each package another instance hands to <paramref name="window"/>.</summary>
    public static void Attach(Window window, Action<string> open)
    {
        if (!OperatingSystem.IsWindows())
            return;

        window.Opened += (_, _) => Win32Properties.AddWndProcHookCallback(window, WndProc);

        IntPtr WndProc(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam, ref bool handled)
        {
            if (msg != WM_COPYDATA || PackageIn(lParam) is not { } package)
                return IntPtr.Zero;

            handled = true;

            // Installing can ask the player something, and the sender is waiting for this answer.
            Dispatcher.UIThread.Post(() =>
            {
                BringToFront(window, hWnd);
                open(package);
            });
            return 1;
        }
    }

    private static string? PackageIn(IntPtr copyData)
    {
        // A copy of the sender's struct: never Dispose it, the sender owns that memory.
        var data = Marshal.PtrToStructure<WinMsgUtil.CopyData>(copyData);
        if (data.dwData != PluginFileData || data.lpData == IntPtr.Zero)
            return null;

        string path = data.AsUnicodeString.TrimEnd('\0');
        return PluginPackage.HasPackageName(path) ? path : null;
    }

    private static void BringToFront(Window window, IntPtr hWnd)
    {
        // Not WindowState: this puts a window that was maximized back to maximized.
        if (IsIconic(hWnd))
            ShowWindow(hWnd, SW_RESTORE);

        window.Activate();
    }

    private static IntPtr WaitForRunningWindow()
    {
        var waited = Stopwatch.StartNew();
        IntPtr window = FindRunningWindow();
        while (window == IntPtr.Zero && waited.Elapsed < WindowTimeout)
        {
            Thread.Sleep(100);
            window = FindRunningWindow();
        }

        return window;
    }

    private static IntPtr FindRunningWindow()
    {
        IntPtr found = IntPtr.Zero;
        EnumWindows((hWnd, _) =>
        {
            if (GetProp(hWnd, GameSettingsReceiver.WindowMarker) != IntPtr.Zero)
                found = hWnd;
            return found == IntPtr.Zero;
        }, IntPtr.Zero);
        return found;
    }
}
