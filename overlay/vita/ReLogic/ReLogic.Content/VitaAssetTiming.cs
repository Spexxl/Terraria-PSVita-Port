using System;
using System.Diagnostics;
using System.IO;
using ReLogic.Content.Sources;

namespace ReLogic.Content;

internal static class VitaAssetTiming
{
    private static readonly bool Enabled = File.Exists("/ux0:/data/Terraria/profile-frames");

    internal static bool TryLoad<T>(IAssetLoader loader, string name, IContentSource source, out T result)
        where T : class
    {
        if (!Enabled)
            return loader.TryLoad(name, source, out result);

        long start = Stopwatch.GetTimestamp();
        try
        {
            return loader.TryLoad(name, source, out result);
        }
        finally
        {
            long elapsed = Stopwatch.GetTimestamp() - start;
            if (elapsed > Stopwatch.Frequency / 20)
                Console.WriteLine($"Vita: asset {name} {elapsed * 1000.0 / Stopwatch.Frequency:F1}ms");
        }
    }
}
