using System;
using System.IO;
using System.Linq;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;
using System.Text.Json;
using System.Xml.Linq;

namespace VitaBuilder;

internal static class VitaProfile
{
    public static void Prepare(string root, string src, string fnaPath)
    {
        fnaPath = Path.GetFullPath(fnaPath ??
            Path.Combine(root, "external/fna/bin/Release/net472/FNA.dll"), root);
        if (!File.Exists(fnaPath))
            throw new InvalidOperationException("FNA.dll not found: " + fnaPath + " (pass --fna <file>)");
        using (var pe = new PEReader(File.OpenRead(fnaPath)))
        {
            var md = pe.GetMetadataReader();
            if (md.GetString(md.GetAssemblyDefinition().Name) != "FNA")
                throw new InvalidOperationException("--fna must point to the managed FNA assembly");
        }

        // Validate all edits before writing any source file. A changed game/decompiler
        // must fail visibly, rather than silently producing a partially patched build.
        var patches = JsonSerializer.Deserialize<SourceEdit[]>(
            File.ReadAllText(Path.Combine(root, "patches/vita-managed.json")));
        var files = patches.GroupBy(p => p.File).ToDictionary(g => g.Key, g =>
        {
            string path = Path.Combine(src, g.Key);
            string text = File.ReadAllText(path).Replace("\r\n", "\n");
            foreach (SourceEdit edit in g)
            {
                int after = Count(text, edit.After);
                if (after == 0 && Count(text, edit.Before) == edit.Count)
                    text = text.Replace(edit.Before, edit.After, StringComparison.Ordinal);
                else if (after == 0 && edit.PreviousAfter != null &&
                    Count(text, edit.Before) == 0 && Count(text, edit.PreviousAfter) == edit.Count)
                    text = text.Replace(edit.PreviousAfter, edit.After, StringComparison.Ordinal);
                else if (after != edit.Count || Count(text.Replace(edit.After, "\0", StringComparison.Ordinal), edit.Before) != 0)
                    throw new InvalidOperationException("Vita patch mismatch: " + edit.File +
                        " (" + edit.Reason + "); decompile a fresh tree using the pinned game version");
            }
            return text;
        });
        foreach (var file in files)
            File.WriteAllText(Path.Combine(src, file.Key), file.Value);

        string overlay = Path.Combine(root, "overlay/vita");
        foreach (string file in Directory.EnumerateFiles(overlay, "*.cs", SearchOption.AllDirectories))
        {
            string target = Path.Combine(src, Path.GetRelativePath(overlay, file));
            Directory.CreateDirectory(Path.GetDirectoryName(target));
            File.Copy(file, target, overwrite: true);
        }

        string localFna = Path.Combine(src, "../refs/FNA.dll");
        Directory.CreateDirectory(Path.GetDirectoryName(localFna));
        File.Copy(fnaPath, localFna, overwrite: true);
        if (File.Exists(fnaPath + ".config"))
            File.Copy(fnaPath + ".config", localFna + ".config", overwrite: true);
        else if (File.Exists(localFna + ".config"))
            File.Delete(localFna + ".config");

        PrepareProject(Path.Combine(src, "ReLogic/ReLogic.csproj"), game: false);
        PrepareProject(Path.Combine(src, "Terraria/Terraria.csproj"), game: true);
        File.WriteAllText(Path.Combine(src, ".vita-profile"), "vita-managed-v1\n");
        File.WriteAllText(Path.Combine(src, "../vita-profile.json"), JsonSerializer.Serialize(new
        {
            profile = "vita-managed-v1",
            fna = fnaPath,
            fnaSha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(fnaPath))).ToLowerInvariant(),
            patchSha256 = Convert.ToHexString(SHA256.HashData(
                File.ReadAllBytes(Path.Combine(root, "patches/vita-managed.json")))).ToLowerInvariant()
        }, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine("==> Applied FNA/Vita managed profile (native runtime/VPK not built)");
    }

    private static int Count(string text, string value)
    {
        if (string.IsNullOrEmpty(value))
            throw new InvalidOperationException("Vita source edits cannot have empty text");
        int count = 0;
        for (int offset = 0; (offset = text.IndexOf(value, offset, StringComparison.Ordinal)) >= 0;
            offset += value.Length)
            count++;
        return count;
    }

    private static void PrepareProject(string path, bool game)
    {
        XDocument doc = XDocument.Load(path);
        XElement project = doc.Root;
        // ReLogic's Windows implementation is excluded entirely. Terraria still
        // has inactive desktop/capture code; keep its framework references for now.
        if (!game)
        {
            project.SetAttributeValue("Sdk", "Microsoft.NET.Sdk");
            project.Descendants("UseWindowsForms").Remove();
        }
        foreach (string property in new[] { "PlatformTarget", "OutputType", "StartupObject", "DefineConstants" })
            project.Elements("PropertyGroup").Elements(property).Remove();
        project.Add(new XElement("PropertyGroup",
            new XElement("PlatformTarget", "AnyCPU"),
            new XElement("DefineConstants", "$(DefineConstants);VITA")));
        if (game)
            project.Add(new XElement("PropertyGroup",
                new XElement("OutputType", "Exe"), new XElement("StartupObject", "Terraria.VitaLaunch")));

        if (game)
        {
            foreach (XElement resource in project.Descendants("EmbeddedResource"))
            {
                string include = (string)resource.Attribute("Include") ?? "";
                if (include.StartsWith("Terraria.Localization.Content.", StringComparison.Ordinal))
                    resource.SetElementValue("WithCulture", "false");
            }
        }

        foreach (XElement reference in project.Descendants("Reference").ToList())
        {
            string name = ((string)reference.Attribute("Include") ?? "").Split(',')[0];
            if (name.StartsWith("Microsoft.Xna.Framework", StringComparison.Ordinal) || name == "WindowsBase" ||
                name == "FNA" || (game && name == "ReLogic"))
                reference.Remove();
        }
        project.Descendants("ProjectReference")
            .Where(e => ((string)e.Attribute("Include"))?.EndsWith("ReLogic.csproj", StringComparison.Ordinal) == true)
            .Remove();
        var items = new XElement("ItemGroup", new XElement("Reference",
            new XAttribute("Include", "FNA"), new XElement("HintPath", "../../refs/FNA.dll"),
            new XElement("Private", "true")));
        if (game)
        {
            items.Add(new XElement("ProjectReference", new XAttribute("Include", "../ReLogic/ReLogic.csproj")));
            // The Windows resolver must never load the embedded, unpatched ReLogic.
            project.Descendants("EmbeddedResource").Where(e =>
                ((string)e.Attribute("Include") ?? "").EndsWith(".dll", StringComparison.OrdinalIgnoreCase)).Remove();
        }
        else
            items.Add(new XElement("Reference", new XAttribute("Include", "System.Net.Http")));
        string[] excluded = game
            ? new[] { "Terraria/WindowsLaunch.cs", "Terraria.Testing/FxReader.cs", "Terraria.Utilities/MessageBox.cs" }
            : new[] { "ReLogic.OS.Windows/**/*.cs", "ReLogic.Localization.IME.Windows/**/*.cs", "ReLogic.Localization.IME/WindowsIme.cs" };
        foreach (string pattern in excluded)
        {
            project.Descendants("Compile").Where(e => (string)e.Attribute("Remove") == pattern).Remove();
            items.Add(new XElement("Compile", new XAttribute("Remove", pattern)));
        }
        project.Add(items);
        project.Elements().Where(e => (e.Name == "PropertyGroup" || e.Name == "ItemGroup") &&
            !e.HasElements && !e.HasAttributes).Remove();
        doc.Save(path);
    }

    public static void Verify(string src)
    {
        foreach (string file in new[] { "ReLogic/bin/Release/net472/ReLogic.dll", "Terraria/bin/Release/net472/Terraria.exe" })
        {
            using var pe = new PEReader(File.OpenRead(Path.Combine(src, file)));
            var md = pe.GetMetadataReader();
            string[] references = md.AssemblyReferences.Select(h => md.GetString(md.GetAssemblyReference(h).Name)).ToArray();
            if (!references.Contains("FNA") || references.Any(n => n == "WindowsBase" ||
                n.StartsWith("Microsoft.Xna.Framework", StringComparison.Ordinal)))
                throw new InvalidOperationException("Vita assembly references XNA/WindowsBase or lacks FNA: " + file);
            if (file.StartsWith("ReLogic", StringComparison.Ordinal) &&
                references.Any(n => n == "System.Windows.Forms" || n == "System.Drawing"))
                throw new InvalidOperationException("Vita ReLogic still references Windows Forms/Drawing");
            if (file.StartsWith("Terraria", StringComparison.Ordinal) && md.ManifestResources.Any(h =>
                md.GetString(md.GetManifestResource(h).Name).EndsWith(".dll", StringComparison.OrdinalIgnoreCase)))
                throw new InvalidOperationException("Vita Terraria still embeds original managed DLLs");
        }
        Console.WriteLine("==> Verified FNA references, portable ReLogic and removal of embedded DLLs");
    }

    private sealed class SourceEdit
    {
        public string File { get; set; }
        public string Reason { get; set; }
        public string Before { get; set; }
        public string After { get; set; }
        public string PreviousAfter { get; set; }
        public int Count { get; set; } = 1;
    }
}
