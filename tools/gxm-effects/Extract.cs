using System;
using System.IO;
using Microsoft.Xna.Framework.Content;

internal static class Extract
{
    private const int MaxPayload = 64 * 1024 * 1024;

    private static byte[] ReadExact(BinaryReader reader, int size)
    {
        if (size < 0 || size > reader.BaseStream.Length - reader.BaseStream.Position)
            throw new InvalidDataException("Truncated XNB payload");
        return reader.ReadBytes(size);
    }

    private static MemoryStream OpenPayload(BinaryReader xnb)
    {
        var stream = xnb.BaseStream;
        if (xnb.ReadByte() != 'X' || xnb.ReadByte() != 'N' || xnb.ReadByte() != 'B' ||
            xnb.ReadByte() != 'w' || xnb.ReadByte() != 5)
            throw new InvalidDataException("Expected an XNA 4 Windows XNB");
        int flags = xnb.ReadByte();
        if (xnb.ReadInt32() != stream.Length || (flags & ~0x81) != 0)
            throw new InvalidDataException("Unsupported XNB flags or file length");
        if ((flags & 0x80) == 0)
            return new MemoryStream(ReadExact(xnb, (int)(stream.Length - stream.Position)));

        int decodedLength = xnb.ReadInt32();
        if (decodedLength <= 0 || decodedLength > MaxPayload)
            throw new InvalidDataException("Invalid XNB decoded size");
        var output = new MemoryStream(decodedLength);
        var decoder = new LzxDecoder(16);
        while (output.Length < decodedLength)
        {
            int high = xnb.ReadByte();
            int low = xnb.ReadByte();
            int frameLength = 0x8000;
            int compressed = (high << 8) | low;
            if (high == 0xff)
            {
                frameLength = (low << 8) | xnb.ReadByte();
                compressed = (xnb.ReadByte() << 8) | xnb.ReadByte();
            }
            if (compressed == 0 || frameLength <= 0 || frameLength > decodedLength - output.Length)
                throw new InvalidDataException("Invalid XNB LZX frame");
            long start = stream.Position;
            if (compressed > stream.Length - start || decoder.Decompress(stream, compressed, output, frameLength) != 0)
                throw new InvalidDataException("Could not decode XNB LZX frame");
            stream.Position = start + compressed;
        }
        if (output.Length != decodedLength) throw new InvalidDataException("Unexpected decoded length");
        output.Position = 0;
        return output;
    }

    public static int Main(string[] args)
    {
        try
        {
            using var input = new BinaryReader(File.OpenRead(args[0]));
            using var data = new BinaryReader(OpenPayload(input));
            int readers = data.Read7BitEncodedInt();
            if (readers <= 0 || readers > 1024) throw new InvalidDataException("Invalid reader table");
            var names = new string[readers];
            for (int i = 0; i < readers; ++i)
            {
                names[i] = data.ReadString().Split(',')[0];
                data.ReadInt32();
            }
            int shared = data.Read7BitEncodedInt();
            int root = data.Read7BitEncodedInt();
            if (shared != 0 || root <= 0 || root > readers || names[root - 1] != "Microsoft.Xna.Framework.Content.EffectReader")
                throw new InvalidDataException("Expected a standalone EffectReader object");
            int length = data.ReadInt32();
            byte[] bytecode = ReadExact(data, length);
            if (length < 4 || data.BaseStream.Position != data.BaseStream.Length)
                throw new InvalidDataException("Invalid effect bytecode length");
            File.WriteAllBytes(args[1], bytecode);
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("XNB effect extraction failed: " + ex.Message);
            return 1;
        }
    }
}
