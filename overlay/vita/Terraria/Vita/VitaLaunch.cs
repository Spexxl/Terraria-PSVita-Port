using System;
using System.IO;
using System.Diagnostics;
using System.Text;

namespace Terraria;

public static class VitaLaunch
{
    public const bool SkipDesktopPreload = true;
    public const bool DeferWorldRecipes = true;
    // Unix Mono requires a leading slash; the native path shim removes it before
    // passing the device path to VitaSDK. Keep ':' followed by '/'.
    public const string DataPath = "/ux0:/data/Terraria";
    public const string ContentPath = DataPath + "/Content";
    private static TextWriter _nativeOut;
    private static TextWriter _log;
    private static TextWriter _tee;
    private static bool _firstMenuDrawn;
    private static bool _mainMenuDrawn;
    private static bool _recipesReady;
    private static bool _gameplayDrawn;
    private static bool _profileFrames;
    private static long _lastFrame;
    private static long _frameTotal;
    private static long _frameMax;
    private static int _frameCount;
    private static int _slowFrames;

    public static void InitializeWorldRecipes()
    {
        if (_recipesReady)
            return;
        Console.WriteLine("Vita: initializing world recipes");
        var emptyRecipe = new Recipe();
        for (int i = 0; i < Recipe.maxRecipes; i++)
            Terraria.Main.recipe[i] = emptyRecipe;
        Recipe.SetupRecipes();
        Terraria.ID.ContentSamples.FixItemsAfterRecipesAreAdded();
        Terraria.UI.ItemSorting.SetupWhiteLists();
        Terraria.ID.ContentSamples.RebuildItemCreativeSortingIDsAfterRecipesAreSetUp();
        // Finished recipes only read their ingredient lists up to the first empty
        // item. Keep that sentinel (and at least two entries for callers that
        // inspect slot 1), but release the remaining heavyweight Item objects.
        for (int i = 0; i < Recipe.numRecipes; i++)
        {
            Recipe recipe = Terraria.Main.recipe[i];
            int count = 0;
            while (count < recipe.requiredItem.Length && !recipe.requiredItem[count].IsAir)
                count++;
            int length = Math.Min(recipe.requiredItem.Length, Math.Max(2, count + 1));
            if (length < recipe.requiredItem.Length)
                Array.Resize(ref recipe.requiredItem, length);
        }
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        _recipesReady = true;
        Console.WriteLine("Vita: world recipes ready");
    }

    private sealed class TeeTextWriter : TextWriter
    {
        private readonly TextWriter _first;
        private readonly TextWriter _second;

        public TeeTextWriter(TextWriter first, TextWriter second)
        {
            _first = first;
            _second = second;
        }

        public override Encoding Encoding => _first.Encoding;

        public override void Write(char value)
        {
            _first.Write(value);
            _second.Write(value);
        }

        public override void Write(string value)
        {
            _first.Write(value);
            _second.Write(value);
        }

        public override void WriteLine(string value)
        {
            _first.WriteLine(value);
            _second.WriteLine(value);
        }

        public override void Flush()
        {
            _first.Flush();
            _second.Flush();
        }
    }

    public static void InitializeLogging()
    {
        if (_nativeOut == null)
            _nativeOut = Console.Out;
        if (_log == null)
            _log = TextWriter.Synchronized(new StreamWriter(DataPath + "/managed.log") { AutoFlush = true });
        if (_tee == null)
            _tee = TextWriter.Synchronized(new TeeTextWriter(_log, _nativeOut));
        Console.SetOut(_tee);
        Console.SetError(_tee);
    }

    public static void RecordMenuDraw(int mode)
    {
        _lastFrame = 0;
        if (!_firstMenuDrawn)
        {
            Console.WriteLine("Vita: drew menu frame, mode " + mode);
            _firstMenuDrawn = true;
        }
        if (!_mainMenuDrawn && mode == 0)
        {
            Console.WriteLine("Vita: drew main menu");
            _mainMenuDrawn = true;
        }
    }

    public static void RecordGameplayDraw()
    {
        if (_profileFrames)
        {
            long now = Stopwatch.GetTimestamp();
            if (_lastFrame != 0)
            {
                long elapsed = now - _lastFrame;
                _frameTotal += elapsed;
                _frameMax = Math.Max(_frameMax, elapsed);
                _frameCount++;
                if (elapsed > Stopwatch.Frequency / 20)
                    _slowFrames++;
                if (_frameCount == 300)
                {
                    double milliseconds = 1000.0 / Stopwatch.Frequency;
                    Console.WriteLine($"Vita: frames={_frameCount} mean={_frameTotal * milliseconds / _frameCount:F1}ms max={_frameMax * milliseconds:F1}ms over50ms={_slowFrames} managed={GC.GetTotalMemory(false) / 1024}KiB");
                    _frameTotal = _frameMax = 0;
                    _frameCount = _slowFrames = 0;
                }
            }
            _lastFrame = now;
        }
        if (_gameplayDrawn)
            return;
        _gameplayDrawn = true;
        Console.WriteLine($"Vita: drew gameplay frame, {GC.GetTotalMemory(false) / 1024} KiB managed");
    }

    public static int Main(string[] args)
    {
        try
        {
            Directory.CreateDirectory(DataPath);
            File.Delete(DataPath + "/managed.log");
            InitializeLogging();
            _profileFrames = File.Exists(DataPath + "/profile-frames");
            Console.WriteLine("Terraria Vita: managed entry point");
            if (!Directory.Exists(ContentPath))
                throw new DirectoryNotFoundException("Stage your Terraria Content folder at " + ContentPath);
            // The native launcher must set the working directory for crash logs
            // and load dependencies from disk; never Assembly.Load(byte[]).
            Program.LaunchGame(args);
            return 0;
        }
        catch (Exception error)
        {
            try { File.AppendAllText(DataPath + "/boot-error.log", error + "\n"); } catch { }
            Console.Error.WriteLine(error);
            return 1;
        }
    }
}
