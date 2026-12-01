using System;
using System.IO;

namespace Terraria;

public static class VitaLaunch
{
    public const bool FullAot = true;
    public const string DataPath = "ux0:data/Terraria";
    public const string ContentPath = DataPath + "/Content";

    public static int Main(string[] args)
    {
        try
        {
            Directory.CreateDirectory(DataPath);
            Console.WriteLine("Terraria Vita: FNA / Mono AOT managed entry point");
            if (!Directory.Exists(ContentPath))
                throw new DirectoryNotFoundException("Stage your Terraria Content folder at " + ContentPath);
            // The native launcher must set the working directory for crash logs
            // and load dependencies from disk; never Assembly.Load(byte[]).
            Program.LaunchGame(args);
            return 0;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine(error);
            return 1;
        }
    }
}
