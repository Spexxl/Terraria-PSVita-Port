using System;
using System.IO;

namespace Terraria.IO;

internal static class VitaWorldSave
{
    public static void WriteNewWorld(string path)
    {
        string temporaryPath = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        bool ownsTemporaryFile = false;
        try
        {
            using (var stream = new FileStream(temporaryPath, FileMode.CreateNew, FileAccess.Write))
            {
                ownsTemporaryFile = true;
                using var writer = new BinaryWriter(stream);
                WorldFile.SaveWorld_Version2(writer);
            }

            if (Main.validateSaves)
            {
                using (var reader = new BinaryReader(File.OpenRead(temporaryPath)))
                {
                    if (!WorldFile.ValidateWorld(reader))
                        throw new InvalidDataException("Validation failed for world " + path);
                }
            }
            File.Move(temporaryPath, path);
            ownsTemporaryFile = false;
        }
        finally
        {
            if (ownsTemporaryFile)
                File.Delete(temporaryPath);
        }
    }
}
