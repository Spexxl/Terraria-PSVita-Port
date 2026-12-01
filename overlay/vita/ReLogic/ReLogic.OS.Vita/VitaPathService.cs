using System;
using System.IO;

namespace ReLogic.OS.Vita;

internal sealed class VitaPathService : ReLogic.OS.Base.PathService
{
    private readonly string _storageRoot;

    public VitaPathService(string storageRoot = "/ux0:/data") => _storageRoot = storageRoot;

    // GetStoragePath("Terraria") appends the game directory exactly once.
    public override string GetStoragePath() => _storageRoot;

    public override void OpenURL(string url)
    {
        Console.WriteLine("Vita: external URL: " + url);
    }

    public override void MoveToRecycleBin(string path)
    {
        if (!File.Exists(path) && !Directory.Exists(path))
            return;
        string trash = Path.Combine(GetStoragePath("Terraria"), "Trash");
        Directory.CreateDirectory(trash);
        string name = Path.GetFileName(path.TrimEnd('/', '\\'));
        string destination;
        do
        {
            destination = Path.Combine(trash, Guid.NewGuid().ToString("N") + "_" + name);
        } while (File.Exists(destination) || Directory.Exists(destination));
        if (Directory.Exists(path))
            Directory.Move(path, destination);
        else
            File.Move(path, destination);
    }
}
