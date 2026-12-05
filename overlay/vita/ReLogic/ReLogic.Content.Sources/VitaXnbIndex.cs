using System;
using System.Collections.Generic;
using System.IO;

namespace ReLogic.Content.Sources;

internal static class VitaXnbIndex
{
    private static readonly char[] InvalidPathCharacters = { '\\', ':', '\0' };

    internal static bool TryRead(string rootDirectory, HashSet<string> files)
    {
        // Keep the index beside Content so it can be updated separately from the game files.
        string indexPath = rootDirectory + ".vita-index";
        if (!File.Exists(indexPath))
            return false;

        try
        {
            foreach (string relativePath in File.ReadLines(indexPath))
            {
                if (!relativePath.EndsWith(".xnb", StringComparison.OrdinalIgnoreCase) ||
                    relativePath.IndexOfAny(InvalidPathCharacters) >= 0 ||
                    Array.Exists(relativePath.Split('/'), part => part == "" || part == "." || part == ".."))
                {
                    files.Clear();
                    return false;
                }

                string path = relativePath.Replace('/', Path.DirectorySeparatorChar);
                files.Add(Path.Combine(rootDirectory, path).ToLower());
            }
        }
        catch (IOException)
        {
            files.Clear();
            return false;
        }
        catch (UnauthorizedAccessException)
        {
            files.Clear();
            return false;
        }

        return files.Count != 0;
    }
}
