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
    private const int ColumnsPerChunk = 128;
    private readonly Cell[][] _chunks;
    private readonly int _width;
    private readonly int _height;
    private int _loadedWidth;
    private int _loadedHeight;
    // Assigning a Tile to the grid used to assign a reference. Preserve that
    // behavior for explicit replacements, without storing one handle per cell.
    private readonly ConcurrentDictionary<int, Tile> _replacements = new ConcurrentDictionary<int, Tile>();
    private volatile bool _hasReplacements;

    public VitaTileGrid(int width, int height)
    {
        _chunks = new Cell[(width + ColumnsPerChunk - 1) / ColumnsPerChunk][];
        _width = width;
        _height = height;
    }

    public Tile this[int x, int y]
    {
        get
        {
            if ((uint)x >= (uint)_width || (uint)y >= (uint)_height)
                throw new IndexOutOfRangeException();
            if (_hasReplacements && _replacements.TryGetValue(x * _height + y, out var value))
                return value;
            if (x >= _loadedWidth || y >= _loadedHeight)
                return default;
            Cell[] chunk = _chunks[x / ColumnsPerChunk];
            int offset = (x % ColumnsPerChunk) * _loadedHeight + y;
            return new Tile(chunk, offset);
        }
        set
        {
            if (this[x, y] == value)
                return;
            _replacements[x * _height + y] = value;
            _hasReplacements = true;
        }
    }

    public void Reset(int width, int height, bool populate)
    {
        if ((uint)width > (uint)_width || (uint)height > (uint)_height)
            throw new ArgumentOutOfRangeException(nameof(width), "World exceeds the Vita tile grid");
        _replacements.Clear();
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
