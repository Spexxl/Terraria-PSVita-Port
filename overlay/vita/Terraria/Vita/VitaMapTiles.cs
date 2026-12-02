using System;
using System.Threading;

namespace Terraria.Map;

// Unallocated map columns read as empty.
internal sealed class VitaMapTiles
{
    private readonly MapTile[][] _columns;
    private readonly int _height;

    public VitaMapTiles(int width, int height)
    {
        _columns = new MapTile[width][];
        _height = height;
    }

    public MapTile[] GetColumn(int x, int y)
    {
        if ((uint)y >= (uint)_height)
            throw new IndexOutOfRangeException();
        return Volatile.Read(ref _columns[x]);
    }

    public MapTile this[int x, int y]
    {
        get
        {
            var column = GetColumn(x, y);
            return column == null ? default : column[y];
        }
        set
        {
            var column = GetColumn(x, y);
            if (column == null)
            {
                if (value.Light == 0 && value.Type == 0 && value.Color == 0 &&
                    !value.IsChanged && !value.UpdateQueued)
                    return;

                var newColumn = new MapTile[_height];
                column = Interlocked.CompareExchange(ref _columns[x], newColumn, null) ?? newColumn;
            }
            column[y] = value;
        }
    }

    public void Clear() => Array.Clear(_columns, 0, _columns.Length);
}
