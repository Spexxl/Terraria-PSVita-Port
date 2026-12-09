using System;
using System.Collections.Concurrent;
using System.Runtime.InteropServices;

namespace Terraria;

// Keep the world data in columns rather than allocating an object per cell.
// A Tile is a reference to a slot, so its fields remain writable through copies.
public sealed class VitaTileGrid
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct Cell
    {
        public ushort Type;
        public ushort Wall;
        public ushort Header;
        public short FrameX;
        public short FrameY;
        public byte Liquid;
        public byte Header1;
        public byte Header2;
        public byte Header3;
    }

    // A small-world chunk uses about two MiB. This avoids Mono's one-MiB
    // aligned sections for smaller large objects, which leave unused gaps.
    private const int ChunkShift = 7;
    private const int ColumnsPerChunk = 1 << ChunkShift;
    private const byte CheckingLiquid = 0x08; // Tile.checkingLiquid in Header3.
    private const ushort Active = 0x20; // Tile.active in Header.
    private readonly Cell[][] _chunks;
    private readonly int _width;
    private readonly int _height;
    private int _loadedWidth;
    private int _loadedHeight;
    // Assigning a Tile to the grid used to assign a reference. Preserve that
    // behavior for explicit replacements, without storing one handle per cell.
    private readonly ConcurrentDictionary<int, Tile> _replacements = new ConcurrentDictionary<int, Tile>();
    private readonly byte[] _columnReplacements;
    private volatile bool _hasReplacements;

    public int ReplacementCount => _replacements.Count;

    public VitaTileGrid(int width, int height)
    {
        _chunks = new Cell[(width + ColumnsPerChunk - 1) / ColumnsPerChunk][];
        _columnReplacements = new byte[width];
        _width = width;
        _height = height;
    }

    public void CopyRow(int x, int y, Tile[] destination, int count)
    {
        if ((uint)count > (uint)destination.Length)
            throw new ArgumentOutOfRangeException(nameof(count));

        int height = _loadedHeight;
        if ((uint)y >= (uint)height || x < 0 || count > _loadedWidth - x || _hasReplacements)
        {
            for (int i = 0; i < count; i++)
                destination[i] = this[x + i, y];
            return;
        }

        for (int written = 0; written < count;)
        {
            Cell[] chunk = _chunks[x >> ChunkShift];
            int column = x & (ColumnsPerChunk - 1);
            int length = Math.Min(count - written, ColumnsPerChunk - column);
            int index = column * height + y;
            int end = written + length;
            for (; written < end; written++, index += height)
                destination[written] = new Tile(chunk, index);
            x += length;
        }
    }

    internal int CollectNonSolidColumns(int x, int endX, int y, int[] columns,
        bool[] solidTypes, bool?[] layerOverrides)
    {
        // Use the regular tile loop for missing cells or replaced handles.
        int height = _loadedHeight;
        if ((uint)y >= (uint)height || x < 0 || endX > _loadedWidth || _hasReplacements)
            return -1;

        int count = 0;
        while (x < endX)
        {
            int chunkIndex = x >> ChunkShift;
            Cell[] chunk = _chunks[chunkIndex];
            int limit = Math.Min(endX, (chunkIndex + 1) * ColumnsPerChunk);
            int index = (x & (ColumnsPerChunk - 1)) * height + y;
            for (; x < limit; x++, index += height)
            {
                ref Cell cell = ref chunk[index];
                if ((cell.Header & Active) != 0 && !(layerOverrides[cell.Type] ?? solidTypes[cell.Type]))
                    columns[count++] = x;
            }
        }

        return count;
    }

    public int FindNextLiquidInRow(int y, int x, int endX)
    {
        if ((uint)y >= (uint)_loadedHeight || x < 0 || endX > _loadedWidth || _hasReplacements)
        {
            for (; x < endX; x++)
                if (this[x, y].liquid != 0)
                    return x;
            return endX;
        }

        while (x < endX)
        {
            int chunkIndex = x >> ChunkShift;
            Cell[] chunk = _chunks[chunkIndex];
            int limit = Math.Min(endX, (chunkIndex + 1) * ColumnsPerChunk);
            int index = (x & (ColumnsPerChunk - 1)) * _loadedHeight + y;
            for (; x < limit; x++, index += _loadedHeight)
                if (chunk[index].Liquid != 0)
                    return x;
        }
        return endX;
    }

    private uint _liquidScanTick = uint.MaxValue;
    private int _liquidScanY0;
    private int _liquidScanY1;
    private int _liquidScanX0;
    private int _liquidScanX1;
    private bool _liquidScanResult;

    public bool AnyLiquidInRows(int y0, int y1, int x, int endX)
    {
        uint tick = Main.GameUpdateCount;
        if (_liquidScanTick == tick && _liquidScanY0 == y0 && _liquidScanY1 == y1 &&
            _liquidScanX0 == x && _liquidScanX1 == endX)
            return _liquidScanResult;
        int start = Math.Max(0, y0);
        int limit = Math.Min(_height, y1);
        bool found = false;
        for (int y = start; y < limit && !found; y++)
            found = RowHasLiquid(y, x, endX);
        _liquidScanTick = tick;
        _liquidScanY0 = y0;
        _liquidScanY1 = y1;
        _liquidScanX0 = x;
        _liquidScanX1 = endX;
        _liquidScanResult = found;
        return found;
    }

    public bool RowHasLiquid(int y, int x, int endX)
    {
        if ((uint)y >= (uint)_height)
            return false;
        if (x < 0)
            x = 0;
        if (endX > _width)
            endX = _width;
        return x < endX && FindNextLiquidInRow(y, x, endX) < endX;
    }

    public Tile this[int x, int y]
    {
        get
        {
            if ((uint)x >= (uint)_width || (uint)y >= (uint)_height)
                throw new IndexOutOfRangeException();
            if (_hasReplacements && _columnReplacements[x] != 0 && _replacements.TryGetValue(x * _height + y, out var value))
                return value;
            if (x >= _loadedWidth || y >= _loadedHeight)
                return default;
            // The unsigned bounds check above guarantees x >= 0.
            Cell[] chunk = _chunks[x >> ChunkShift];
            int offset = (x & (ColumnsPerChunk - 1)) * _loadedHeight + y;
            return new Tile(chunk, offset);
        }
        set
        {
            if (this[x, y] == value)
                return;
            _replacements[x * _height + y] = value;
            _columnReplacements[x] = 1;
            _hasReplacements = true;
        }
    }

    public Tile FindPreviousLiquidForCheck(int x, ref int y)
    {
        if ((uint)x >= (uint)_loadedWidth || (uint)y >= (uint)_loadedHeight ||
            (_hasReplacements && _columnReplacements[x] != 0))
        {
            for (; y > 0; y--)
            {
                Tile tile = this[x, y];
                tile.checkingLiquid(false);
                if (tile.liquid != 0)
                    return tile;
            }
            return default;
        }

        // Stop at the first liquid so its processing can change the next cells
        // before they are visited. Dry cells still have their pending bit reset.
        Cell[] chunk = _chunks[x >> ChunkShift];
        int index = (x & (ColumnsPerChunk - 1)) * _loadedHeight + y;
        for (; y > 0; y--, index--)
        {
            ref Cell cell = ref chunk[index];
            if ((cell.Header3 & CheckingLiquid) != 0)
                cell.Header3 = (byte)(cell.Header3 & ~CheckingLiquid);
            if (cell.Liquid != 0)
                return new Tile(chunk, index);
        }
        return default;
    }

    public int FindNextTileOfEitherType(int x, int y, int endY, ushort first, ushort second)
    {
        if ((uint)x >= (uint)_loadedWidth || y < 0 || endY > _loadedHeight ||
            (_hasReplacements && _columnReplacements[x] != 0))
        {
            for (; y < endY; y++)
            {
                ushort type = this[x, y].type;
                if (type == first || type == second)
                    return y;
            }
            return endY;
        }

        Cell[] chunk = _chunks[x >> ChunkShift];
        int index = (x & (ColumnsPerChunk - 1)) * _loadedHeight + y;
        for (; y < endY; y++, index++)
        {
            ushort type = chunk[index].Type;
            if (type == first || type == second)
                return y;
        }
        return endY;
    }

    public int CollectColumnTileUsage(int x, int startY, int endY, bool[] tileTypes, bool[] wallTypes)
    {
        int active = 0;
        if ((uint)x >= (uint)_loadedWidth || startY < 0 || endY > _loadedHeight ||
            (_hasReplacements && _columnReplacements[x] != 0))
        {
            for (int y = startY; y < endY; y++)
            {
                Tile tile = this[x, y];
                if (tile.active())
                {
                    active++;
                    tileTypes[tile.type] = true;
                }
                wallTypes[tile.wall] = true;
            }
            return active;
        }

        Cell[] chunk = _chunks[x >> ChunkShift];
        int columnStart = (x & (ColumnsPerChunk - 1)) * _loadedHeight;
        for (int index = columnStart + startY; index < columnStart + endY; index++)
        {
            ref Cell cell = ref chunk[index];
            if ((cell.Header & Active) != 0)
            {
                active++;
                tileTypes[cell.Type] = true;
            }
            wallTypes[cell.Wall] = true;
        }
        return active;
    }

    // The world file stores runs of identical tiles within a column.
    public void RepeatTileBelow(int x, int y, int count)
    {
        if ((uint)x >= (uint)_loadedWidth || (uint)y >= (uint)_loadedHeight ||
            count < 0 || count >= _loadedHeight - y)
            throw new IndexOutOfRangeException();

        if (_hasReplacements && _columnReplacements[x] != 0)
        {
            Tile source = this[x, y];
            for (int i = 1; i <= count; i++)
                this[x, y + i].CopyFrom(source);
            return;
        }

        Cell[] chunk = _chunks[x >> ChunkShift];
        int sourceIndex = (x & (ColumnsPerChunk - 1)) * _loadedHeight + y;
        Cell value = chunk[sourceIndex];
        for (int i = 1; i <= count; i++)
            chunk[sourceIndex + i] = value;
    }

    public void Reset(int width, int height, bool populate)
    {
        if ((uint)width > (uint)_width || (uint)height > (uint)_height)
            throw new ArgumentOutOfRangeException(nameof(width), "World exceeds the Vita tile grid");
        _replacements.Clear();
        Array.Clear(_columnReplacements, 0, _columnReplacements.Length);
        _hasReplacements = false;
        _loadedWidth = 0;
        _loadedHeight = 0;
        int count = populate ? (width + ColumnsPerChunk - 1) / ColumnsPerChunk : 0;
        for (int i = 0; i < count; i++)
        {
            int columns = Math.Min(ColumnsPerChunk, width - i * ColumnsPerChunk);
            int length = columns * height;
            Cell[] chunk = _chunks[i];
            if (chunk == null || chunk.Length != length)
            {
                try
                {
                    _chunks[i] = new Cell[length];
                }
                catch (OutOfMemoryException)
                {
                    Console.Error.WriteLine($"Vita: world allocation failed at chunk {i}/{count}, {length} cells, {GC.GetTotalMemory(false)} managed bytes");
                    throw;
                }
            }
            else
                Array.Clear(chunk, 0, length);
        }
        Array.Clear(_chunks, count, _chunks.Length - count);
        if (populate)
        {
            _loadedWidth = width;
            _loadedHeight = height;
        }
    }
}
