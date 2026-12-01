using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace VitaBuilder;

internal static class Program
{
    private const string ExpectedVersion = "1.4.5.8";
    private const string ExpectedTerrariaSha256 =
        "960a03bff6050cf7be16dfc1a7b19e10fc2c4f8f835a6a3b135a50dd9e6ba2f3";

    private static int Main(string[] args)
    {
        try
        {
            return Run(args);
        }
        catch (BuildException ex)
        {
            Console.Error.WriteLine("ERROR: " + ex.Message);
            return 1;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("ERROR: " + ex);
            return 1;
        }
    }

    private static int Run(string[] args)
    {
        Options options = Options.Parse(args);
        if (options.ShowHelp)
        {
            Options.PrintHelp();
            return 0;
        }

        string root = FindRepoRoot();
        string gameDir = FindGameDir(root, options.GameDir);
        string exe = Path.Combine(gameDir, "Terraria.exe");
        if (!File.Exists(exe))
            throw new BuildException("Terraria.exe not found in " + gameDir);

        Console.WriteLine("==> Game folder: " + gameDir);
        ValidateGame(exe, options.Force);

        string work = Path.GetFullPath(options.WorkDir ?? Path.Combine(root, "work",
            options.Vita ? "vita-managed" : "phase1"), root);
        string depsDir = Path.Combine(work, "deps");
        string srcDir = Path.Combine(work, "src");
        string refsDir = Path.GetFullPath(options.RefsDir ??
            Path.Combine(root, "external", "terraria-decomp", "_refs"), root);
        if (!options.Vita && File.Exists(Path.Combine(srcDir, ".vita-profile")))
            throw new BuildException("this tree uses the Vita profile; pass --vita or use a fresh --work directory");

        if (options.BuildOnly)
        {
            if (!File.Exists(Path.Combine(srcDir, "Terraria", "Terraria.csproj")) ||
                !File.Exists(Path.Combine(srcDir, "ReLogic", "ReLogic.csproj")))
                throw new BuildException("decompiled projects not found under " + srcDir +
                    " (run without --build-only first)");
            ApplyDecompilerFixes(srcDir);
            PrepareManagedBuild(srcDir);
            if (options.Vita)
                VitaProfile.Prepare(root, srcDir, options.FnaPath);
            int result = BuildManaged(srcDir);
            if (result == 0 && options.Vita)
                VitaProfile.Verify(srcDir);
            if (result == 0)
                Console.WriteLine("==> Managed build succeeded");
            return result;
        }

        Directory.CreateDirectory(work);
        Directory.CreateDirectory(depsDir);

        List<ExtractedResource> resources = ExtractEmbeddedResources(exe, depsDir);
        Console.WriteLine($"==> Extracted {resources.Count} embedded resources to {depsDir}");
        foreach (ExtractedResource resource in resources.Where(r => r.AssemblyName != null))
            Console.WriteLine($"    {resource.AssemblyName,-28} {resource.Size,10:N0} bytes  {resource.FileName}");

        var report = new
        {
            game = new
            {
                folder = gameDir,
                exe,
                version = ReadAssemblyVersion(exe)?.ToString(),
                sha256 = Sha256File(exe)
            },
            resources = resources.Select(r => new
            {
                name = r.Name,
                file = r.FileName,
                size = r.Size,
                assembly = r.AssemblyName,
                assemblyVersion = r.AssemblyVersion?.ToString()
            })
        };
        string reportPath = Path.Combine(work, "resources.json");
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions
        {
            WriteIndented = true
        }));
        Console.WriteLine("==> Resource report: " + reportPath);

        if (options.ListResources || options.ExtractOnly)
            return 0;

        Directory.CreateDirectory(srcDir);

        var searchDirs = new List<string> { depsDir, refsDir, gameDir };
        string frameworkRefs = FindFrameworkReferences();
        if (frameworkRefs != null)
            searchDirs.Add(frameworkRefs);
        searchDirs = searchDirs.Where(Directory.Exists).Distinct(StringComparer.OrdinalIgnoreCase).ToList();
        Console.WriteLine("==> Reference search directories:");
        foreach (string dir in searchDirs)
            Console.WriteLine("    " + dir);

        Decompile(exe, Path.Combine(srcDir, "Terraria"), searchDirs);

        var reLogic = resources.FirstOrDefault(r =>
            string.Equals(r.AssemblyName, "ReLogic", StringComparison.OrdinalIgnoreCase));
        if (reLogic != null)
            Decompile(Path.Combine(depsDir, reLogic.FileName), Path.Combine(srcDir, "ReLogic"), searchDirs);
        else
            Console.Error.WriteLine("WARNING: ReLogic.dll was not found among the embedded resources");

        ApplyDecompilerFixes(srcDir);
        PrepareManagedBuild(srcDir);
        if (options.Vita)
            VitaProfile.Prepare(root, srcDir, options.FnaPath);
        Console.WriteLine("==> Decompiled sources: " + srcDir);

        if (options.ManagedOnly && !options.DecompileOnly)
        {
            int build = BuildManaged(srcDir);
            if (build != 0)
                return build;
            if (options.Vita)
                VitaProfile.Verify(srcDir);
            Console.WriteLine("==> Managed build succeeded");
        }
        return 0;
    }

    private static void ApplyDecompilerFixes(string srcDir)
    {
        // ILSpy 9.1 collapses the third out argument of this call into the same
        // implicitly-typed variable, which produces invalid C# (CS8196).
        string file = Path.Combine(srcDir, "Terraria", "Terraria.GameContent.Drawing", "TileDrawing.cs");
        if (!File.Exists(file))
            return;
        string text = File.ReadAllText(file);
        const string bad =
            "_windGrid.GetWindTime(i, j, 8, out var windTimeLeft, out var directionX, out directionX);";
        const string good =
            "_windGrid.GetWindTime(i, j, 8, out var windTimeLeft, out var directionX, out var _);";
        if (text.Contains(bad, StringComparison.Ordinal))
        {
            File.WriteAllText(file, text.Replace(bad, good, StringComparison.Ordinal));
            Console.WriteLine("==> Applied decompiler fix: TileDrawing wind out parameter");
        }
    }

    private static void PrepareManagedBuild(string srcDir)
    {
        string props = Path.Combine(srcDir, "Directory.Build.props");
        File.WriteAllText(props,
            "<Project>\n" +
            "  <PropertyGroup>\n" +
            "    <EnableWindowsTargeting>true</EnableWindowsTargeting>\n" +
            "    <TargetFrameworkRootPath>$(HOME)/.nuget/packages/microsoft.netframework.referenceassemblies.net472/1.0.3/build/</TargetFrameworkRootPath>\n" +
            "    <FrameworkPathOverride>$(HOME)/.nuget/packages/microsoft.netframework.referenceassemblies.net472/1.0.3/build/.NETFramework/v4.7.2</FrameworkPathOverride>\n" +
            "  </PropertyGroup>\n" +
            "  <ItemGroup>\n" +
            "    <PackageReference Include=\"Microsoft.NETFramework.ReferenceAssemblies\" Version=\"1.0.3\" PrivateAssets=\"All\" />\n" +
            "  </ItemGroup>\n" +
            "</Project>\n");

        foreach (string relative in new[] { "ReLogic/ReLogic.csproj", "Terraria/Terraria.csproj" })
        {
            string project = Path.Combine(srcDir, relative);
            if (!File.Exists(project))
                continue;
            string text = File.ReadAllText(project);
            text = text.Replace("<TargetFramework>net40</TargetFramework>",
                "<TargetFramework>net472</TargetFramework>", StringComparison.Ordinal);
            File.WriteAllText(project, text);
        }
    }

    private static int BuildManaged(string srcDir)
    {
        foreach (string relative in new[] { "ReLogic/ReLogic.csproj", "Terraria/Terraria.csproj" })
        {
            string project = Path.Combine(srcDir, relative);
            if (!File.Exists(project))
                continue;

            Console.WriteLine("==> Building " + relative);
            var startInfo = new ProcessStartInfo("dotnet")
            {
                UseShellExecute = false
            };
            startInfo.ArgumentList.Add("build");
            startInfo.ArgumentList.Add(project);
            startInfo.ArgumentList.Add("-c");
            startInfo.ArgumentList.Add("Release");
            startInfo.ArgumentList.Add("-v");
            startInfo.ArgumentList.Add("minimal");

            using Process process = Process.Start(startInfo);
            process.WaitForExit();
            if (process.ExitCode != 0)
                return process.ExitCode;
        }
        return 0;
    }

    private static string FindRepoRoot()
    {
        string dir = AppContext.BaseDirectory;
        while (!string.IsNullOrEmpty(dir))
        {
            if (File.Exists(Path.Combine(dir, "README.md")) &&
                Directory.Exists(Path.Combine(dir, "tools")))
                return dir;
            dir = Path.GetDirectoryName(dir.TrimEnd(Path.DirectorySeparatorChar));
        }
        return Directory.GetCurrentDirectory();
    }

    private static string FindGameDir(string root, string explicitDir)
    {
        if (!string.IsNullOrWhiteSpace(explicitDir))
            return Path.GetFullPath(explicitDir);

        string env = Environment.GetEnvironmentVariable("TERRARIA_GAME_DIR");
        if (!string.IsNullOrWhiteSpace(env))
            return Path.GetFullPath(env);

        string local = Path.Combine(root, "game", "Terraria");
        if (Directory.Exists(local))
            return local;

        string home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        string steam = Path.Combine(home, ".local", "share", "Steam", "steamapps", "common", "Terraria");
        if (Directory.Exists(steam))
            return steam;

        throw new BuildException("Terraria folder not found. Use --game <folder>.");
    }

    private static void ValidateGame(string exe, bool force)
    {
        Version version = ReadAssemblyVersion(exe);
        string sha = Sha256File(exe);
        Console.WriteLine($"    version: {version?.ToString() ?? "unknown"}");
        Console.WriteLine($"    sha256:  {sha}");

        if (version == null || version.ToString() != ExpectedVersion)
        {
            string message = $"expected Terraria {ExpectedVersion}, found {version?.ToString() ?? "unknown"}";
            if (!force)
                throw new BuildException(message + " (use --force to continue)");
            Console.Error.WriteLine("WARNING: " + message);
        }

        if (!string.Equals(sha, ExpectedTerrariaSha256, StringComparison.OrdinalIgnoreCase))
        {
            string message = "Terraria.exe hash differs from the verified 1.4.5.8 copy";
            if (!force)
                throw new BuildException(message + " (use --force to continue)");
            Console.Error.WriteLine("WARNING: " + message);
        }
    }

    private static Version ReadAssemblyVersion(string path)
    {
        try
        {
            return AssemblyName.GetAssemblyName(path).Version;
        }
        catch
        {
            try
            {
                string value = FileVersionInfo.GetVersionInfo(path).FileVersion;
                return Version.TryParse(value, out Version parsed) ? parsed : null;
            }
            catch
            {
                return null;
            }
        }
    }

    private static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    private static List<ExtractedResource> ExtractEmbeddedResources(string exe, string outputDir)
    {
        byte[] image = File.ReadAllBytes(exe);
        using var pe = new PEReader(new MemoryStream(image, writable: false));
        MetadataReader md = pe.GetMetadataReader();
        PEHeaders headers = pe.PEHeaders;
        CorHeader cor = headers.CorHeader ?? throw new BuildException("not a managed assembly: " + exe);
        DirectoryEntry resourceDirectory = cor.ResourcesDirectory;
        if (resourceDirectory.Size == 0)
            throw new BuildException("assembly has no manifest resource directory");

        int resourcesOffset = MapRvaToFileOffset(headers, resourceDirectory.RelativeVirtualAddress);
        var result = new List<ExtractedResource>();
        var usedNames = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        int index = 0;

        foreach (ManifestResourceHandle handle in md.ManifestResources)
        {
            ManifestResource resource = md.GetManifestResource(handle);
            string resourceName = md.GetString(resource.Name);
            if (!resource.Implementation.IsNil)
                continue;

            int dataOffset = resourcesOffset + checked((int)resource.Offset);
            int length = BitConverter.ToInt32(image, dataOffset);
            if (length < 0 || dataOffset + 4 + length > image.Length)
                throw new BuildException("invalid embedded resource length for " + resourceName);
            byte[] data = new byte[length];
            Buffer.BlockCopy(image, dataOffset + 4, data, 0, length);

            string assemblyName = null;
            Version assemblyVersion = null;
            TryReadAssembly(data, out assemblyName, out assemblyVersion);

            string fileName = assemblyName != null
                ? SanitizeFileName(assemblyName) + ".dll"
                : SanitizeFileName(Path.GetFileName(resourceName));
            if (string.IsNullOrWhiteSpace(fileName))
                fileName = "resource_" + index + ".bin";
            if (!usedNames.Add(fileName))
                fileName = Path.GetFileNameWithoutExtension(fileName) + "_" + index + Path.GetExtension(fileName);

            File.WriteAllBytes(Path.Combine(outputDir, fileName), data);
            result.Add(new ExtractedResource(resourceName, fileName, data.Length, assemblyName, assemblyVersion));
            index++;
        }

        return result;
    }

    private static void TryReadAssembly(byte[] data, out string assemblyName, out Version assemblyVersion)
    {
        assemblyName = null;
        assemblyVersion = null;
        try
        {
            using var pe = new PEReader(new MemoryStream(data, writable: false));
            if (!pe.HasMetadata)
                return;
            MetadataReader md = pe.GetMetadataReader();
            if (!md.IsAssembly)
                return;
            AssemblyDefinition definition = md.GetAssemblyDefinition();
            assemblyName = md.GetString(definition.Name);
            assemblyVersion = definition.Version;
        }
        catch
        {
            // not a managed assembly
        }
    }

    private static int MapRvaToFileOffset(PEHeaders headers, int rva)
    {
        foreach (SectionHeader section in headers.SectionHeaders)
        {
            int size = Math.Max(section.VirtualSize, section.SizeOfRawData);
            if (rva >= section.VirtualAddress && rva < section.VirtualAddress + size)
                return rva - section.VirtualAddress + section.PointerToRawData;
        }
        throw new BuildException("RVA 0x" + rva.ToString("X") + " is not inside a PE section");
    }

    private static string SanitizeFileName(string name)
    {
        if (string.IsNullOrEmpty(name))
            return null;
        foreach (char invalid in Path.GetInvalidFileNameChars())
            name = name.Replace(invalid, '_');
        return name.Replace('/', '_').Replace('\\', '_');
    }

    private static string FindFrameworkReferences()
    {
        string packages = Environment.GetEnvironmentVariable("NUGET_PACKAGES");
        if (string.IsNullOrWhiteSpace(packages))
            packages = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile),
                ".nuget", "packages");
        string path = Path.Combine(packages,
            "microsoft.netframework.referenceassemblies.net472", "1.0.3",
            "build", ".NETFramework", "v4.7.2");
        return Directory.Exists(path) ? path : null;
    }

    private static void Decompile(string assemblyPath, string outputDir, List<string> searchDirs)
    {
        Console.WriteLine("==> Decompiling " + assemblyPath);
        Directory.CreateDirectory(outputDir);
        var resolver = new ICSharpCode.Decompiler.Metadata.UniversalAssemblyResolver(
            assemblyPath, throwOnError: false, targetFramework: "net472");
        foreach (string dir in searchDirs)
            resolver.AddSearchDirectory(dir);

        var settings = new ICSharpCode.Decompiler.DecompilerSettings();
        settings.ThrowOnAssemblyResolveErrors = false;
        settings.UseDebugSymbols = false;

        var module = new ICSharpCode.Decompiler.Metadata.PEFile(assemblyPath);
        var decompiler = new ICSharpCode.Decompiler.CSharp.ProjectDecompiler.WholeProjectDecompiler(
            settings, resolver, null, resolver, null);
        decompiler.DecompileProject(module, outputDir);
    }

    private sealed class ExtractedResource
    {
        public ExtractedResource(string name, string fileName, int size, string assemblyName, Version assemblyVersion)
        {
            Name = name;
            FileName = fileName;
            Size = size;
            AssemblyName = assemblyName;
            AssemblyVersion = assemblyVersion;
        }

        public string Name { get; }
        public string FileName { get; }
        public int Size { get; }
        public string AssemblyName { get; }
        public Version AssemblyVersion { get; }
    }

    private sealed class Options
    {
        public string GameDir { get; private set; }
        public string WorkDir { get; private set; }
        public string RefsDir { get; private set; }
        public string FnaPath { get; private set; }
        public bool Vita { get; private set; }
        public bool DecompileOnly { get; private set; }
        public bool ManagedOnly { get; private set; }
        public bool BuildOnly { get; private set; }
        public bool ListResources { get; private set; }
        public bool ExtractOnly { get; private set; }
        public bool Force { get; private set; }
        public bool ShowHelp { get; private set; }

        public static Options Parse(string[] args)
        {
            var o = new Options();
            for (int i = 0; i < args.Length; i++)
            {
                switch (args[i])
                {
                    case "--game": o.GameDir = Next(args, ref i); break;
                    case "--work": o.WorkDir = Next(args, ref i); break;
                    case "--refs": o.RefsDir = Next(args, ref i); break;
                    case "--fna": o.FnaPath = Next(args, ref i); break;
                    case "--vita": o.Vita = true; break;
                    case "--decompile-only": o.DecompileOnly = true; break;
                    case "--managed-only": o.ManagedOnly = true; break;
                    case "--build-only": o.BuildOnly = true; break;
                    case "--list-resources": o.ListResources = true; break;
                    case "--extract-only": o.ExtractOnly = true; break;
                    case "--no-vpk": break;
                    case "--keep-work": break;
                    case "--force": o.Force = true; break;
                    case "-h":
                    case "--help": o.ShowHelp = true; break;
                    default:
                        throw new BuildException("unknown argument: " + args[i]);
                }
            }
            return o;
        }

        private static string Next(string[] args, ref int index)
        {
            if (index + 1 >= args.Length)
                throw new BuildException("missing value for " + args[index]);
            return args[++index];
        }

        public static void PrintHelp()
        {
            Console.WriteLine(
@"Usage: dotnet run --project builder -c Release -- [options]

  --game <folder>     Terraria folder (default: game/Terraria or TERRARIA_GAME_DIR)
  --work <folder>     build tree (default: work/phase1, or work/vita-managed with --vita)
  --refs <folder>     reference assemblies (default: external/terraria-decomp/_refs)
  --vita              apply FNA/Vita patches and overlay (managed bring-up only)
  --fna <file>        FNA.dll (default: external/fna/bin/Release/net472/FNA.dll)
  --extract-only      extract embedded resources and stop
  --list-resources    list/extract embedded resources and stop
  --decompile-only    extract and decompile, no build
  --managed-only      extract, decompile and build the managed projects
  --build-only        build existing decompiled projects (no extraction/decompilation)
  --force             continue when version/hash differ
  -h, --help          show this help");
        }
    }

    private sealed class BuildException : Exception
    {
        public BuildException(string message) : base(message) { }
    }
}
