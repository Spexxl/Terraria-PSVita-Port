using System;
using System.IO;

internal static class BootProbe
{
    public static int Main()
    {
        Console.WriteLine("Terraria Vita: managed interpreter reached");
        Directory.CreateDirectory("/ux0:/data/Terraria/Probe");
        File.WriteAllText("/ux0:/data/Terraria/Probe/result.txt", "Mono managed IO works\n");
        Console.WriteLine(File.ReadAllText("/ux0:/data/Terraria/Probe/result.txt"));
        return 0;
    }
}
