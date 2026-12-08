using System;
using System.IO;
using System.Linq;
using System.Reflection;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Input;
using ReLogic.Content.Sources;
using ReLogic.Localization.IME;
using ReLogic.OS;
using Terraria.Map;
using Terraria.Utilities;

internal static class Program
{
    private static int _checks;

    private static void Check(bool condition, string description)
    {
        if (!condition)
            throw new Exception(description);
        _checks++;
    }

    private static void CheckVitaMapSections()
    {
        const BindingFlags privateStatic = BindingFlags.Static | BindingFlags.NonPublic;
        var renderer = typeof(Terraria.MapRenderer);
        var rows = renderer.GetField("_vitaMapRowsPrepared", privateStatic);
        var sectionPoint = renderer.GetField("_vitaMapSection", privateStatic);
        var pixels = (Color[])renderer.GetField("_vitaMapSectionColors", privateStatic).GetValue(null);
        var hasPixels = renderer.GetField("_vitaMapHasPixels", privateStatic);
        var restart = (Action)Delegate.CreateDelegate(typeof(Action), renderer.GetMethod("RestartVitaMapSection", privateStatic));
        var prepare = (Action<WorldMap>)Delegate.CreateDelegate(typeof(Action<WorldMap>),
            renderer.GetMethod("PrepareVitaMapRows", privateStatic));
        var updatePixels = renderer.GetMethod("UpdatePreparedVitaMapPixels", privateStatic);
        const int width = Terraria.Main.sectionWidth;
        const int height = Terraria.Main.sectionHeight;

        Terraria.Program.SavePath = Path.GetFullPath("map-fixture");
        MapHelper.Initialize();
        var map = new WorldMap(width * 2, height * 2);
        var painted = MapTile.Create(1, 180, 7);
        var bright = MapTile.Create(2, 255, 0);
        map.SetTile(width, height, ref painted);
        map.SetTile(width + 1, height + 6, ref bright);
        map.SetTile(width * 2 - 1, height * 2 - 1, ref bright);
        var sections = new Terraria.WorldSections(2, 2);
        var player = new Vector2(16 * (width + 100), 16 * (height + 75));
        Check(sections.GetNextMapDraw(player, out int x, out int y) && x == 1 && y == 1 &&
            !sections.MapSectionDrawn(x, y), "Vita selects the nearby section without marking it drawn early");
        sectionPoint.SetValue(null, new Point(x, y));
        renderer.GetField("_vitaMapSectionOwner", privateStatic).SetValue(null, sections);
        restart();
        prepare(map);
        var changed = new Color(83, 114, 175);
        updatePixels.Invoke(null, new object[] { width - 1, height + 4, 2, 4, changed });
        Check((int)rows.GetValue(null) == 6 && pixels[0] == MapHelper.GetMapTileXnaColor(painted, width, height) &&
            pixels[4 * width] == changed && pixels[5 * width] == changed && pixels[5 * width + 1] == Color.Transparent,
            "Vita map slices keep colors, coordinates and live changes within prepared rows");
        while ((int)rows.GetValue(null) < height)
            prepare(map);
        Check(pixels[6 * width + 1] == MapHelper.GetMapTileXnaColor(bright, width + 1, height + 6) &&
            pixels[pixels.Length - 1] == MapHelper.GetMapTileXnaColor(bright, width * 2 - 1, height * 2 - 1) &&
            pixels[5 * width] == changed, "Finishing a Vita section preserves earlier rows and its bottom edge");

        renderer.GetMethod("CompleteVitaMapSection", privateStatic).Invoke(null, new object[] { sections });
        Check(sections.MapSectionDrawn(x, y) && sections.GetNextMapDraw(player, out int nextX, out int nextY) &&
            (nextX != x || nextY != y), "Vita advances its original traversal once the section is complete");
        restart();
        prepare(map);
        sections.ClearMapDraw();
        Check((int)rows.GetValue(null) == -1 && !sections.MapSectionDrawn(x, y) &&
            sections.GetNextMapDraw(player, out int resetX, out int resetY) && resetX == x && resetY == y,
            "A Vita map refresh discards partial work and restarts at the player");

        map.Clear();
        restart();
        while ((int)rows.GetValue(null) < height)
            prepare(map);
        Check(!(bool)hasPixels.GetValue(null) && pixels.All(pixel => pixel == Color.Transparent),
            "A blank Vita section can skip the upload without retaining stale pixels");

        var main = typeof(Terraria.Main);
        var loadMap = main.GetField("loadMap");
        var loadMapLock = main.GetField("loadMapLock");
        var mapReady = main.GetField("mapReady");
        main.GetField("mapEnabled").SetValue(null, true);
        main.GetField("mapFullscreen").SetValue(null, false);
        loadMap.SetValue(null, true);
        loadMapLock.SetValue(null, true);
        renderer.GetMethod("FinishVitaMapLoad", privateStatic).Invoke(null, null);
        Check(!(bool)loadMap.GetValue(null) && !(bool)loadMapLock.GetValue(null) && !(bool)mapReady.GetValue(null),
            "Vita releases the saved map load without initializing the GPU map");

        var mapOpen = renderer.GetField("_vitaFullscreenMapOpen", privateStatic);
        mapOpen.SetValue(null, true);
        mapReady.SetValue(null, true);
        renderer.GetMethod("UpdateVitaFullscreenMap", privateStatic).Invoke(null, null);
        Terraria.MapRenderer.QueueChange(width, height);
        Check(!(bool)mapOpen.GetValue(null) && !(bool)mapReady.GetValue(null) && (int)rows.GetValue(null) == -1 &&
            !Terraria.MapRenderer.ChangesQueued, "Closing the Vita map drops pending GPU work even with mapEnabled set");
    }

    private static void Main()
    {
        Check(Platform.Current.Type == PlatformType.Vita, "Vita platform selected");
        Check(!Platform.IsWindows && !Platform.IsLinux && !Platform.IsOSX, "No desktop platform selected");
        var paths = Platform.Get<IPathService>();
        Check(paths.GetStoragePath() == "/ux0:/data", "Rooted Mono storage path");
        Check(paths.GetStoragePath("Terraria") == "/ux0:/data/Terraria", "No duplicated Terraria path");
        paths = (IPathService)Activator.CreateInstance(paths.GetType(), new object[] { Path.GetFullPath("ux0-data") });

        // The runner sets a temporary working directory, so Vita paths are harmless
        // relative filenames on the Linux host. Exercise preservation and collisions.
        Directory.CreateDirectory("files");
        File.WriteAllText("files/player.plr", "first save");
        paths.MoveToRecycleBin("files/player.plr");
        File.WriteAllText("files/player.plr", "second save");
        paths.MoveToRecycleBin("files/player.plr");
        string trash = Path.Combine(paths.GetStoragePath("Terraria"), "Trash");
        Check(!File.Exists("files/player.plr"), "Moved the original save");
        Check(Directory.GetFiles(trash).Select(File.ReadAllText).OrderBy(s => s)
            .SequenceEqual(new[] { "first save", "second save" }), "Recycle preserves both saves");
        Directory.CreateDirectory("files/world");
        File.WriteAllText("files/world/world.wld", "world save");
        paths.MoveToRecycleBin("files/world");
        Check(Directory.GetDirectories(trash).Length == 1 && !Directory.Exists("files/world"), "Recycle supports directories");
        paths.MoveToRecycleBin("files/missing");

        var clipboard = Platform.Get<IClipboard>();
        clipboard.Value = "a\r\nb";
        Check(clipboard.Value == "ab" && clipboard.MultiLineValue == "a\r\nb", "Clipboard line handling");
        clipboard.Value = null;
        Check(clipboard.Value == "", "Clipboard accepts null");
        var windows = Platform.Get<IWindowService>();
        Check(!windows.IsSizeable(null) && windows.GetScaling() == 1f, "Fixed console window services");

        Platform.Current.InitializeClientServices(IntPtr.Zero);
        var firstIme = Platform.Get<IImeService>();
        var textEvent = typeof(TextInputEXT).GetField("TextInput", BindingFlags.Static | BindingFlags.NonPublic);
        int subscriptions = ((Delegate)textEvent.GetValue(null)).GetInvocationList().Length;
        Platform.Current.InitializeClientServices(IntPtr.Zero);
        Check(!ReferenceEquals(firstIme, Platform.Get<IImeService>()), "IME can be recreated");
        Check(((Delegate)textEvent.GetValue(null)).GetInvocationList().Length == subscriptions,
            "IME recreation does not leak text input handlers");

        Check(Terraria.Program.IsFna && !Terraria.Program.IsXna, "Game selects FNA");
        Terraria.Program.StartForceLoad();
        Check(Terraria.Program.LoadedEverything, "AOT preload completes without JIT or engine initialization");
        var game = typeof(Terraria.VitaLaunch).Assembly;
        Check(game.EntryPoint.DeclaringType == typeof(Terraria.VitaLaunch), "Portable game entry point");
        var resources = game.GetManifestResourceNames();
        Check(!resources.Any(n => n.EndsWith(".dll", StringComparison.OrdinalIgnoreCase)),
            "No embedded original ReLogic or dependencies");
        Check(resources.Contains("Terraria.Localization.Content.en-US.json") &&
            resources.Contains("Terraria.Localization.Content.pt-BR.json"),
            "Main localization files are embedded in Terraria");

        Directory.CreateDirectory("Content/Images");
        File.WriteAllText("Content/Images/Tile.xnb", "fixture");
        var contentSource = new XnaContentSource("Content");
        Check(contentSource.HasAsset("Images/Tile"), "Installations without an index still scan for XNBs");

        File.WriteAllText("Content.vita-index", "Images/Tile.xnb\nImages/Indexed.xnb\n");
        contentSource.Refresh();
        Check(contentSource.HasAsset("images/indexed") && contentSource.GetAllAssetsStartingWith("Images").Count == 2,
            "The index supports case-insensitive lookup and prefix enumeration without scanning");

        File.WriteAllText("Content.vita-index", "Images/Indexed.xnb\n../Invalid.xnb\n");
        contentSource.Refresh();
        Check(contentSource.HasAsset("Images/Tile") && !contentSource.HasAsset("Images/Indexed"),
            "A malformed index falls back to scanning without keeping partial results");

        var streamType = typeof(Platform).Assembly.GetType("ReLogic.Content.Readers.VitaFontReader+StreamingLzxStream", true);
        var compressedField = streamType.GetField("_compressedBlock", BindingFlags.Instance | BindingFlags.NonPublic);
        var frameField = streamType.GetField("_frameBuffer", BindingFlags.Instance | BindingFlags.NonPublic);
        var decoderField = streamType.GetField("_decoder", BindingFlags.Instance | BindingFlags.NonPublic);
        Stream MakeLzxStream() => (Stream)Activator.CreateInstance(streamType, new object[] { new MemoryStream(), 0, 0 });
        var firstStream = MakeLzxStream();
        var firstCompressed = compressedField.GetValue(firstStream);
        var firstFrame = frameField.GetValue(firstStream);
        var firstDecoder = decoderField.GetValue(firstStream);
        var decoder = firstDecoder.GetType().GetField("_instance", BindingFlags.Instance | BindingFlags.NonPublic).GetValue(firstDecoder);
        var stateField = decoder.GetType().GetField("m_state", BindingFlags.Instance | BindingFlags.NonPublic);
        var state = stateField.GetValue(decoder);
        var windowField = state.GetType().GetField("window");
        var lengthsField = state.GetType().GetField("MAINTREE_len");
        var blockRemainingField = state.GetType().GetField("block_remaining");
        var window = (byte[])windowField.GetValue(state);
        var lengths = (byte[])lengthsField.GetValue(state);
        window[0] = 28;
        lengths[0] = 7;
        blockRemainingField.SetValue(state, 12u);
        stateField.SetValue(decoder, state);
        var nestedStream = MakeLzxStream();
        Check(!ReferenceEquals(firstCompressed, compressedField.GetValue(nestedStream)) &&
            !ReferenceEquals(firstFrame, frameField.GetValue(nestedStream)), "Concurrent LZX streams have separate buffers");
        Check(!ReferenceEquals(firstDecoder, decoderField.GetValue(nestedStream)),
            "Concurrent LZX streams have separate decompression state");
        firstStream.Dispose();
        var reusedStream = MakeLzxStream();
        Check(ReferenceEquals(firstCompressed, compressedField.GetValue(reusedStream)) &&
            ReferenceEquals(firstFrame, frameField.GetValue(reusedStream)), "Disposed LZX buffers are reused");
        state = stateField.GetValue(decoder);
        Check(ReferenceEquals(firstDecoder, decoderField.GetValue(reusedStream)) &&
            ReferenceEquals(window, windowField.GetValue(state)) && window[0] == 0xDC &&
            ReferenceEquals(lengths, lengthsField.GetValue(state)) && lengths[0] == 0 &&
            (uint)blockRemainingField.GetValue(state) == 0,
            "Reused LZX decoders reset window, Huffman lengths and block state in place");
        firstStream.Dispose();
        bool disposedReadThrows = false;
        try { firstStream.ReadByte(); }
        catch (ObjectDisposedException) { disposedReadThrows = true; }
        Check(disposedReadThrows, "Disposed LZX streams cannot access reused buffers");
        nestedStream.Dispose();
        reusedStream.Dispose();

        var grid = new Terraria.VitaTileGrid(4, 3);
        Check(grid[1, 1] == null, "An unpopulated world cell is absent");
        grid.Reset(4, 3, populate: true);
        var tile = grid[1, 1];
        tile.type = 2;
        tile.frameX = 18;
        grid[1, 1].active(true);
        Check(grid[1, 1].type == 2 && tile.active(), "Tile handles write the same world cell");
        var clone = (Terraria.Tile)tile.Clone();
        clone.frameX = 36;
        Check(tile.frameX == 18, "Cloned tile owns independent data");
        grid[2, 1] = tile;
        grid[2, 1].wall = 7;
        Check(tile.wall == 7, "Grid assignment retains tile identity");
        grid[2, 1] = null;
        Check(grid[2, 1] == null && tile.wall == 7, "Removing an alias preserves the original tile");
        grid.Reset(3, 2, populate: true);
        Check(grid[1, 1].type == 0 && grid[3, 2] == null, "Reset clears old world data and dimensions");
        Check(grid.ReplacementCount == 0, "Reset clears tile replacement tracking");
        var chunkGrid = new Terraria.VitaTileGrid(260, 4);
        chunkGrid.Reset(260, 4, populate: true);
        chunkGrid[127, 2].type = 11;
        chunkGrid[128, 2].type = 22;
        chunkGrid[255, 3].wall = 33;
        chunkGrid[256, 3].wall = 44;
        Check(chunkGrid[127, 2].type == 11 && chunkGrid[128, 2].type == 22 &&
            chunkGrid[255, 3].wall == 33 && chunkGrid[256, 3].wall == 44,
            "Chunk shift boundaries map adjacent columns independently");
        var collectNonSolid = (Func<int, int, int, int[], bool[], bool?[], int>)Delegate.CreateDelegate(
            typeof(Func<int, int, int, int[], bool[], bool?[], int>), chunkGrid,
            typeof(Terraria.VitaTileGrid).GetMethod("CollectNonSolidColumns", BindingFlags.Instance | BindingFlags.NonPublic));
        var drawColumns = new int[5];
        var solidTypes = new bool[32];
        var overrides = new bool?[solidTypes.Length];
        solidTypes[11] = true;
        overrides[11] = false;
        overrides[22] = true;
        chunkGrid[127, 2].active(true);
        chunkGrid[128, 2].active(true);
        chunkGrid[129, 2].active(true);
        Check(collectNonSolid(126, 131, 2, drawColumns, solidTypes, overrides) == 2 &&
            drawColumns[0] == 127 && drawColumns[1] == 129,
            "The non-solid scan honors layer overrides, ignores empty tiles, and preserves left-to-right order across chunks");
        chunkGrid[127, 0].wall = 91;
        chunkGrid[127, 0].liquid = 155;
        chunkGrid[127, 0].wire(true);
        chunkGrid.RepeatTileBelow(127, 0, 3);
        Check(chunkGrid[127, 3].wall == 91 && chunkGrid[127, 3].liquid == 155 &&
            chunkGrid[127, 3].wire() && chunkGrid[128, 0].wall == 0,
            "Tile runs fill through the end of a column without affecting the next chunk");
        chunkGrid[127, 1].wall = 17;
        Check(chunkGrid[127, 0].wall == 91 && chunkGrid[127, 2].wall == 91,
            "Packed tile runs copy values into independent cells");
        chunkGrid[128, 1] = chunkGrid[256, 3];
        Check(collectNonSolid(126, 131, 1, drawColumns, solidTypes, overrides) == -1,
            "The non-solid scan falls back to live handles when tile references have been replaced");
        chunkGrid[128, 0].type = 108;
        chunkGrid.RepeatTileBelow(128, 0, 2);
        Check(chunkGrid[256, 3].type == 108 && chunkGrid[128, 2].type == 108,
            "Tile runs preserve explicitly aliased destination cells");
        bool invalidRunRejected = false;
        try { chunkGrid.RepeatTileBelow(127, 2, 2); }
        catch (IndexOutOfRangeException) { invalidRunRejected = true; }
        Check(invalidRunRejected, "Malformed tile runs cannot spill into the next column");
        var scanGrid = new Terraria.VitaTileGrid(129, 8);
        scanGrid.Reset(129, 8, populate: true);
        for (int row = 0; row < 8; row++)
            scanGrid[128, row].checkingLiquid(true);
        scanGrid[128, 5].liquid = 50;
        int scanRow = 6;
        var wet = scanGrid.FindPreviousLiquidForCheck(128, ref scanRow);
        Check(scanRow == 5 && wet == scanGrid[128, 5] && !wet.checkingLiquid() &&
            !scanGrid[128, 6].checkingLiquid() && scanGrid[128, 4].checkingLiquid(),
            "Liquid scan clears pending bits only through the first wet tile");
        scanGrid[128, 3].liquid = 90;
        scanRow--;
        wet = scanGrid.FindPreviousLiquidForCheck(128, ref scanRow);
        Check(scanRow == 3 && wet.liquid == 90 && !scanGrid[128, 4].checkingLiquid(),
            "Liquid scan sees tiles changed between visits");
        scanGrid[128, 1].skipLiquid(true);
        scanRow--;
        wet = scanGrid.FindPreviousLiquidForCheck(128, ref scanRow);
        Check(scanRow == 0 && wet == null && !scanGrid[128, 1].checkingLiquid() &&
            scanGrid[128, 1].skipLiquid() && scanGrid[128, 0].checkingLiquid() &&
            scanGrid[128, 7].checkingLiquid(), "Liquid scan preserves other bits and the border");
        scanGrid[127, 3] = scanGrid[128, 3];
        scanGrid[128, 3].type = 504;
        scanGrid[128, 3].checkingLiquid(true);
        scanGrid[127, 6].type = 127;
        scanRow = 6;
        wet = scanGrid.FindPreviousLiquidForCheck(127, ref scanRow);
        Check(scanRow == 3 && wet == scanGrid[128, 3] && !wet.checkingLiquid(),
            "Liquid scan follows explicit tile references");
        Check(scanGrid.FindNextTileOfEitherType(127, 0, 8, 127, 504) == 3 &&
            scanGrid.FindNextTileOfEitherType(127, 4, 8, 127, 504) == 6 &&
            scanGrid.FindNextTileOfEitherType(128, 0, 8, 127, 504) == 3 &&
            scanGrid.FindNextTileOfEitherType(128, 4, 8, 127, 504) == 8,
            "Temporary tile scans preserve order across packed and aliased columns");
        scanGrid[128, 2].liquid = 30;
        var rowGrid = new Terraria.VitaTileGrid(260, 8);
        rowGrid.Reset(260, 8, populate: true);
        var tileRow = new Terraria.Tile[132];
        rowGrid.CopyRow(126, 2, tileRow, 131);
        bool rowMatches = tileRow[131] == null;
        for (int i = 0; i < 131; i++)
            rowMatches &= tileRow[i] == rowGrid[126 + i, 2];
        Check(rowMatches, "Packed row copies live handles across chunk boundaries into the requested range");
        rowGrid[128, 2].liquid = 30;
        rowGrid[255, 2].liquid = 70;
        Check(rowGrid.FindNextLiquidInRow(2, 4, 259) == 128 &&
            rowGrid.FindNextLiquidInRow(2, 129, 259) == 255 &&
            rowGrid.FindNextLiquidInRow(2, 129, 255) == 255,
            "Liquid row scans visit increasing columns across chunk boundaries");
        rowGrid[128, 2].liquid = 0;
        rowGrid[130, 2] = scanGrid[128, 2];
        Check(rowGrid.FindNextLiquidInRow(2, 129, 250) == 130 &&
            rowGrid.FindNextLiquidInRow(2, 131, 250) == 250,
            "Liquid row scans observe mutations and honor explicit references and the end bound");
        rowGrid[131, 2] = null;
        rowGrid.CopyRow(129, 2, tileRow, 4);
        Check(tileRow[0] == rowGrid[129, 2] && tileRow[1] == scanGrid[128, 2] &&
            tileRow[2] == null && tileRow[3] == rowGrid[132, 2],
            "Row copies keep explicit aliases and empty slots");
        rowGrid.Reset(130, 8, populate: true);
        rowGrid.CopyRow(129, 2, tileRow, 2);
        Check(tileRow[0] == rowGrid[129, 2] && tileRow[1] == null,
            "Row copies retain empty slots outside the loaded world");
        scanGrid[128, 3].type = 2;
        scanGrid[128, 3].active(true);
        scanGrid[128, 3].inActive(true);
        scanGrid[128, 2].type = 3;
        scanGrid[128, 2].wall = 1;
        var tileTypes = new bool[4];
        var wallTypes = new bool[2];
        Check(scanGrid.CollectColumnTileUsage(128, 2, 4, tileTypes, wallTypes) == 1 &&
            tileTypes[2] && !tileTypes[3] && wallTypes[1] && wallTypes[0],
            "Column usage includes actuated active tiles and walls behind inactive tiles");
        Array.Clear(tileTypes, 0, tileTypes.Length);
        Check(scanGrid.CollectColumnTileUsage(127, 2, 4, tileTypes, wallTypes) == 1 && tileTypes[2],
            "Column usage counts explicitly referenced tiles");
        bool negativeBoundsRejected = false;
        try { _ = chunkGrid[-1, 0]; }
        catch (IndexOutOfRangeException) { negativeBoundsRejected = true; }
        Check(negativeBoundsRejected, "Negative tile coordinates fail bounds check");
        using (Terraria.VitaLaunch.MeasureUpdate()) { }
        using (Terraria.VitaLaunch.MeasureDraw()) { }
        using (Terraria.VitaLaunch.MeasureEndDraw()) { }
        Terraria.VitaLaunch.RecordTimeLoggerSample("TestPhase", 1.25);
        Check(!Terraria.VitaLaunch.ProfileFrames || true, "ProfileFrames property accessible");

        var map = new WorldMap(100, 100);
        Check(!map.IsRevealed(50, 50) && !map.UpdateType(50, 50),
            "An unallocated minimap column behaves like an empty column");
        var discovered = MapTile.Create(42, 200, 7);
        map.SetTile(50, 50, ref discovered);
        map.SetTile(50, 0, ref discovered);
        map.ConsumeUpdate(50, 50);
        Check(map.IsRevealed(50, 50) && map[50, 50].Equals(discovered) &&
            !map[50, 50].IsChanged, "Map updates preserve a revealed tile");
        map.ClearEdges();
        Check(!map.IsRevealed(50, 0) && map.IsRevealed(50, 50),
            "Clearing map edges preserves interior exploration");
        map.Clear();
        Check(!map.IsRevealed(50, 50), "Clearing the minimap removes prior exploration");
        CheckVitaMapSections();
        foreach (Assembly assembly in new[] { game, typeof(Platform).Assembly })
        {
            var references = assembly.GetReferencedAssemblies().Select(n => n.Name).ToArray();
            Check(references.Contains("FNA") && !references.Any(n => n.StartsWith("Microsoft.Xna.Framework")),
                "No XNA assembly references: " + assembly.GetName().Name);
            Check(!references.Contains("WindowsBase"), "No WPF dependency: " + assembly.GetName().Name);
        }
        Check(!typeof(Platform).Assembly.GetReferencedAssemblies().Any(n =>
            n.Name == "System.Windows.Forms" || n.Name == "System.Drawing"), "ReLogic has no Forms/Drawing dependency");
        Check(!typeof(Platform).Assembly.GetTypes().Any(t => t.Namespace == "ReLogic.OS.Windows"),
            "Windows platform implementation excluded");
        Check(MessageBox.Show("test", "Vita test", MessageBoxButtons.YesNo) != DialogResult.Yes,
            "Log-only dialog does not accept a question");
        try
        {
            new Terraria.Testing.FxReader(null).FromStream<object>(Stream.Null);
            throw new Exception("Runtime .fx compilation must be rejected");
        }
        catch (PlatformNotSupportedException)
        {
            _checks++;
        }
        Platform.Current.Dispose();
        Check(textEvent.GetValue(null) == null, "Platform disposal detaches IME event");
        Console.WriteLine("Vita managed checks passed: " + _checks);
    }
}
