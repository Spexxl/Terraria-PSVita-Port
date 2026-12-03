using System;
using System.IO;
using System.Text;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Content;
using Microsoft.Xna.Framework.Graphics;

namespace ReLogic.Content.Readers;

// Terraria's color textures are large, highly compressed XNBs. Upload them a
// few rows at a time instead of holding the entire decoded XNB on the GC heap.
internal static class VitaTextureReader
{
    private const int UploadBufferSize = 128 * 1024;
    [ThreadStatic] private static byte[] _uploadBuffer;

    public static bool TryRead(Stream source, IServiceProvider services, out Texture2D texture)
    {
        texture = null;
        if (!source.CanSeek)
            return false;
        long start = source.Position;
        byte[] header = new byte[10];
        VitaFontReader.ReadExact(source, header, 0, header.Length);
        byte version = header[4];
        if (header[0] != 'X' || header[1] != 'N' || header[2] != 'B' ||
            header[3] == 'x' || (version != 4 && version != 5))
        {
            source.Position = start;
            return false;
        }
        int length = BitConverter.ToInt32(header, 6);
        VitaFontReader.StreamingLzxStream lzx = null;
        Stream payload = source;
        if ((header[5] & 0x80) != 0)
        {
            byte[] size = new byte[4];
            VitaFontReader.ReadExact(source, size, 0, size.Length);
            lzx = new VitaFontReader.StreamingLzxStream(source, length - 14, BitConverter.ToInt32(size, 0));
            payload = lzx;
        }
        try
        {
            using var reader = new BinaryReader(payload, Encoding.UTF8, leaveOpen: true);
            int types = VitaFontReader.Read7BitEncodedInt(reader);
            var names = new string[types];
            for (int i = 0; i < types; i++)
            {
                names[i] = reader.ReadString();
                reader.ReadInt32();
            }
            int shared = VitaFontReader.Read7BitEncodedInt(reader);
            int root = VitaFontReader.Read7BitEncodedInt(reader);
            if (root <= 0 || root > types || shared != 0 ||
                !names[root - 1].StartsWith("Microsoft.Xna.Framework.Content.Texture2DReader", StringComparison.Ordinal))
            {
                source.Position = start;
                return false;
            }
            int format = reader.ReadInt32();
            int width = reader.ReadInt32();
            int height = reader.ReadInt32();
            int levels = reader.ReadInt32();
            if ((version >= 5 ? format != (int)SurfaceFormat.Color : format != 1) ||
                width <= 0 || height <= 0 || levels <= 0)
            {
                source.Position = start;
                return false;
            }
            SurfaceFormat surfaceFormat = version >= 5 ? SurfaceFormat.Color : SurfaceFormat.ColorBgraEXT;
            GraphicsDevice device = (services?.GetService(typeof(IGraphicsDeviceService)) as IGraphicsDeviceService)?.GraphicsDevice
                ?? throw new InvalidOperationException("No Graphics Device Service");
            texture = new Texture2D(device, width, height, levels > 1, surfaceFormat);
            try
            {
                int bufferSize = Math.Max(UploadBufferSize, checked(width * 4));
                byte[] buffer = _uploadBuffer;
                _uploadBuffer = null;
                if (buffer == null || buffer.Length < bufferSize)
                    buffer = new byte[bufferSize];
                try
                {
                    for (int level = 0; level < levels; level++)
                    {
                        int w = Math.Max(1, width >> level);
                        int h = Math.Max(1, height >> level);
                        int rowBytes = checked(w * 4);
                        int dataSize = reader.ReadInt32();
                        if (dataSize != checked(rowBytes * h))
                            throw new ContentLoadException("Invalid texture mip data size");
                        int rowsPerBatch = Math.Max(1, buffer.Length / rowBytes);
                        for (int y = 0; y < h; y += rowsPerBatch)
                        {
                            int rows = Math.Min(rowsPerBatch, h - y);
                            int count = rows * rowBytes;
                            VitaFontReader.ReadExact(payload, buffer, 0, count);
                            texture.SetData(level, new Rectangle(0, y, w, rows), buffer, 0, count);
                        }
                    }
                }
                finally
                {
                    // Keep a bounded scratch buffer per thread, even when a texture fails.
                    if (buffer.Length == UploadBufferSize)
                        _uploadBuffer = buffer;
                }
                return true;
            }
            catch
            {
                texture.Dispose();
                texture = null;
                throw;
            }
        }
        finally
        {
            lzx?.Dispose();
        }
    }
}
