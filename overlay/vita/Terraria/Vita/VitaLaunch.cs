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
    private static bool _gameplayCycle;
    private static long _worldEntryStart;
    private static long _cycleStart;
    private static long _cycleUpdateTicks;
    private static long _cycleDrawTicks;
    private static long _updateTotal, _updateMax;
    private static long _drawTotal, _drawMax;
    private static long _endDrawTotal, _endDrawMax;
    private static long _cycleTotal, _cycleMax;
    private static long _gapTotal;
    // Report generation runs after EndDraw and is included in the next cycle.
    private static long _previousReportTicks;
    private static int _updates, _draws, _endDraws, _cycles, _slowCycles, _stallCycles;
    private static int _gc0, _gc1, _gc2;
    private static int _gc0Total, _gc1Total, _gc2Total;

    public static bool ProfileFrames => _profileFrames;
    private static readonly long[] _worldPhaseTicks = new long[5];

    public static long StartWorldProfile() => _profileFrames ? Stopwatch.GetTimestamp() : 0;

    public static void RecordWorldPhase(int phase, ref long start)
    {
        if (start == 0)
            return;
        long now = Stopwatch.GetTimestamp();
        _worldPhaseTicks[phase] += now - start;
        start = now;
    }

    private const int TimeLogCapacity = 96;
    private const int TimeLogTopCount = 18;
    private static readonly string[] _timeLogNames = new string[TimeLogCapacity];
    private static readonly double[] _timeLogMs = new double[TimeLogCapacity];
    private static int _timeLogCount;
    private static int _timeLogDropped;

    private const int UiLogCapacity = 64;
    private const int UiLogTopCount = 10;
    private static readonly string[] _uiLogNames = new string[UiLogCapacity];
    private static readonly double[] _uiLogMs = new double[UiLogCapacity];
    private static int _uiLogCount;

    public static void RecordTimeLoggerSample(string name, double milliseconds)
    {
        if (!_profileFrames || name == null || milliseconds <= 0 ||
            name.StartsWith("Total ", StringComparison.Ordinal))
            return;
        for (int i = 0; i < _timeLogCount; i++)
        {
            if (string.Equals(_timeLogNames[i], name, StringComparison.Ordinal))
            {
                _timeLogMs[i] += milliseconds;
                return;
            }
        }
        if (_timeLogCount == TimeLogCapacity)
        {
            _timeLogDropped++;
            return;
        }
        _timeLogNames[_timeLogCount] = name;
        _timeLogMs[_timeLogCount] = milliseconds;
        _timeLogCount++;
    }

    public static void RecordUiLayerSample(string name, double milliseconds)
    {
        if (!_profileFrames || name == null || milliseconds <= 0)
            return;
        for (int i = 0; i < _uiLogCount; i++)
        {
            if (string.Equals(_uiLogNames[i], name, StringComparison.Ordinal))
            {
                _uiLogMs[i] += milliseconds;
                return;
            }
        }
        if (_uiLogCount < UiLogCapacity)
        {
            _uiLogNames[_uiLogCount] = name;
            _uiLogMs[_uiLogCount] = milliseconds;
            _uiLogCount++;
        }
    }

    private static void ResetTimeLoggerSamples()
    {
        Array.Clear(_timeLogNames, 0, _timeLogCount);
        Array.Clear(_timeLogMs, 0, _timeLogCount);
        _timeLogCount = 0;
        _timeLogDropped = 0;
        Array.Clear(_uiLogNames, 0, _uiLogCount);
        Array.Clear(_uiLogMs, 0, _uiLogCount);
        _uiLogCount = 0;
        Array.Clear(_worldPhaseTicks, 0, _worldPhaseTicks.Length);
    }

    private static void DumpTimeLoggerSamples(TextWriter output, int frames)
    {
        if (_profileFrames && _timeLogCount > 0)
        {
            bool[] selected = new bool[TimeLogCapacity];
            output.WriteLine("Vita: TimeLogger top mean ms/frame, frames=" + frames);
            int limit = Math.Min(TimeLogTopCount, _timeLogCount);
            for (int rank = 0; rank < limit; rank++)
            {
                int best = -1;
                for (int i = 0; i < _timeLogCount; i++)
                {
                    if (!selected[i] && (best < 0 || _timeLogMs[i] > _timeLogMs[best]))
                        best = i;
                }
                selected[best] = true;
                output.WriteLine("Vita: TL " + (rank + 1) + " " +
                    _timeLogNames[best] + "=" + (_timeLogMs[best] / frames).ToString("F3") +
                    "ms/frame");
            }
            if (_timeLogDropped != 0)
                output.WriteLine("Vita: TL dropped samples=" + _timeLogDropped);
        }
        if (_profileFrames && _uiLogCount > 0)
        {
            bool[] uiSelected = new bool[UiLogCapacity];
            int uiLimit = Math.Min(UiLogTopCount, _uiLogCount);
            for (int rank = 0; rank < uiLimit; rank++)
            {
                int best = -1;
                for (int i = 0; i < _uiLogCount; i++)
                {
                    if (!uiSelected[i] && (best < 0 || _uiLogMs[i] > _uiLogMs[best]))
                        best = i;
                }
                uiSelected[best] = true;
                output.WriteLine("Vita: UI " + (rank + 1) + " " +
                    _uiLogNames[best] + "=" + (_uiLogMs[best] / frames).ToString("F3") +
                    "ms/frame");
            }
        }
    }

    private static void ResetProfileBlock()
    {
        _updateTotal = _updateMax = 0;
        _drawTotal = _drawMax = 0;
        _endDrawTotal = _endDrawMax = 0;
        _cycleTotal = _cycleMax = _gapTotal = 0;
        _updates = _draws = _endDraws = _cycles = _slowCycles = _stallCycles = 0;
        _gc0Total = _gc1Total = _gc2Total = 0;
        ResetTimeLoggerSamples();
    }

    public struct ProfileScope : IDisposable
    {
        private readonly long _start;
        private readonly byte _phase; // 1=Update, 2=Draw, 3=EndDraw

        internal ProfileScope(byte phase)
        {
            _phase = _profileFrames ? phase : (byte)0;
            if (_phase == 0)
            {
                _start = 0;
                return;
            }
            _start = Stopwatch.GetTimestamp();
            if (_cycleStart == 0)
            {
                _cycleStart = _start;
                _gc0 = GC.CollectionCount(0);
                _gc1 = GC.CollectionCount(1);
                _gc2 = GC.CollectionCount(2);
            }
        }

        public void Dispose()
        {
            if (_phase == 0)
                return;
            long now = Stopwatch.GetTimestamp();
            long elapsed = now - _start;
            if (_phase == 1)
            {
                _cycleUpdateTicks += elapsed;
                _updateTotal += elapsed;
                if (elapsed > _updateMax) _updateMax = elapsed;
                _updates++;
                return;
            }
            if (_phase == 2)
            {
                _cycleDrawTicks += elapsed;
                _drawTotal += elapsed;
                if (elapsed > _drawMax) _drawMax = elapsed;
                _draws++;
                return;
            }
            _endDrawTotal += elapsed;
            if (elapsed > _endDrawMax) _endDrawMax = elapsed;
            _endDraws++;
            if (!_gameplayCycle)
            {
                _cycleStart = 0;
                _cycleUpdateTicks = 0;
                _cycleDrawTicks = 0;
                ResetProfileBlock();
                return;
            }
            long cycle = now - _cycleStart;
            _cycleTotal += cycle;
            if (cycle > _cycleMax) _cycleMax = cycle;
            long gap = cycle - _cycleUpdateTicks - _cycleDrawTicks - elapsed;
            if (gap > 0) _gapTotal += gap;
            if (cycle > Stopwatch.Frequency / 20) _slowCycles++;
            int gc0 = GC.CollectionCount(0);
            int gc1 = GC.CollectionCount(1);
            int gc2 = GC.CollectionCount(2);
            _gc0Total += gc0 - _gc0;
            _gc1Total += gc1 - _gc1;
            _gc2Total += gc2 - _gc2;
            _gc0 = gc0;
            _gc1 = gc1;
            _gc2 = gc2;
            _cycles++;
            _gameplayCycle = false;
            // Use the last presentation for the next frame's origin so any
            // waiting in FNA before Update contributes to the actual cadence.
            _cycleStart = now;
            _cycleUpdateTicks = 0;
            _cycleDrawTicks = 0;
            // Aggregate a fixed 60-frame window for steady-state means, but dump a
            // single frame as soon as it stalls for over 2 s so the stall keeps its
            // own breakdown instead of being averaged away.
            bool stall = cycle > 2 * Stopwatch.Frequency;
            if (stall)
                _stallCycles++;
            if (!stall && _cycles < 60)
                return;
            double ms = 1000.0 / Stopwatch.Frequency;
            long reportStart = Stopwatch.GetTimestamp();
            // Emit the entire diagnostic block in one write; the file logger
            // flushes each write, which otherwise stalls a gameplay frame.
            using var report = new StringWriter();
            report.WriteLine($"Vita: profile frames={_cycles} updates={_updates} draws={_draws} enddraws={_endDraws} cycle_mean={_cycleTotal * ms / _cycles:F2}ms cycle_max={_cycleMax * ms:F2}ms update_sum={_updateTotal * ms:F1}ms update_max={_updateMax * ms:F2}ms draw_mean={_drawTotal * ms / Math.Max(1, _draws):F2}ms draw_max={_drawMax * ms:F2}ms enddraw_mean={_endDrawTotal * ms / Math.Max(1, _endDraws):F2}ms enddraw_max={_endDrawMax * ms:F2}ms gap_sum={_gapTotal * ms:F1}ms over50={_slowCycles} over2s={_stallCycles} gc0={_gc0Total} gc1={_gc1Total} gc2={_gc2Total} managed={GC.GetTotalMemory(false) / 1024}KiB");
            report.WriteLine($"Vita: profile previous_report={_previousReportTicks * ms:F2}ms");
            report.WriteLine($"Vita: world profile frames={_cycles} setup={_worldPhaseTicks[0] * ms:F2}ms liquid={_worldPhaseTicks[1] * ms:F2}ms town={_worldPhaseTicks[2] * ms:F2}ms surface={_worldPhaseTicks[3] * ms:F2}ms underground={_worldPhaseTicks[4] * ms:F2}ms");
            DumpTimeLoggerSamples(report, _cycles);
            Console.Write(report.ToString());
            ResetProfileBlock();
            _previousReportTicks = Stopwatch.GetTimestamp() - reportStart;
        }
    }

    public static ProfileScope MeasureUpdate() => new ProfileScope(1);
    public static ProfileScope MeasureDraw() => new ProfileScope(2);
    public static ProfileScope MeasureEndDraw() => new ProfileScope(3);

    public static void InitializeWorldRecipes()
    {
        if (_profileFrames)
            _worldEntryStart = Stopwatch.GetTimestamp();
        if (_recipesReady)
            return;
        Stopwatch timing = _profileFrames ? Stopwatch.StartNew() : null;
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
        long recipeMs = timing?.ElapsedMilliseconds ?? 0;
        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();
        if (timing != null)
            Console.WriteLine($"Vita: recipes setup_and_trim={recipeMs}ms gc={timing.ElapsedMilliseconds - recipeMs}ms");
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
        _gameplayCycle = _profileFrames;
        if (_worldEntryStart != 0)
        {
            double milliseconds = (Stopwatch.GetTimestamp() - _worldEntryStart) * 1000.0 / Stopwatch.Frequency;
            Console.WriteLine($"Vita: world first_draw={milliseconds:F2}ms");
            _worldEntryStart = 0;
        }
        if (_gameplayDrawn)
            return;
        _gameplayDrawn = true;
        Console.WriteLine($"Vita: drew gameplay frame, {GC.GetTotalMemory(false) / 1024} KiB managed");
        Console.WriteLine($"Vita: render state drawToScreen={Terraria.Main.drawToScreen} targetSet={Terraria.Main.targetSet} lightMode={Lighting.Mode} tileReplacements={Terraria.Main.tile?.ReplacementCount ?? -1}");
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
            Graphics.Light.VitaLightingWorker.StartSession();
            Program.LaunchGame(args);
            return 0;
        }
        catch (Exception error)
        {
            try { File.AppendAllText(DataPath + "/boot-error.log", error + "\n"); } catch { }
            Console.Error.WriteLine(error);
            return 1;
        }
        finally
        {
            Graphics.Light.VitaLightingWorker.EndSession();
        }
    }
}
