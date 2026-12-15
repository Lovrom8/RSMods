using System.Runtime.CompilerServices;

namespace RSMods.Core.Tests;

internal static class ThreadPoolSize
{
    // Several tests block pool threads on purpose: lock contention, retry sleeps and tight loops. On a two-core CI
    // machine the pool starts with two threads, so the timers of tests running alongside them fire seconds late.
    [ModuleInitializer]
    internal static void StartWithEnoughThreads()
    {
        ThreadPool.GetMinThreads(out int workers, out int completionPorts);
        ThreadPool.SetMinThreads(Math.Max(workers, 32), Math.Max(completionPorts, 32));
    }
}
