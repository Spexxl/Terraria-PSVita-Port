using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Text;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Content;
using Microsoft.Xna.Framework.Graphics;
using ReLogic.Graphics;

namespace ReLogic.Content.Readers;

internal static class VitaFontReader
{
	private const int CachedPageLimit = 128 * 1024;
	[ThreadStatic] private static byte[] _cachedPage;
	internal sealed class StreamingLzxStream : Stream
	{
		private static readonly ConstructorInfo LzxCtor;
		private static readonly MethodInfo LzxDecompressMethod;
		private static readonly FieldInfo LzxState;
		[ThreadStatic] private static DecoderWorkspace _cachedDecoder;
		[ThreadStatic] private static byte[] _cachedCompressedBlock;
		[ThreadStatic] private static byte[] _cachedFrameBuffer;

		static StreamingLzxStream()
		{
			Type lzxType = typeof(ContentManager).Assembly.GetType("Microsoft.Xna.Framework.Content.LzxDecoder", throwOnError: true);
			LzxCtor = lzxType.GetConstructor(new[] { typeof(int) })
				?? throw new InvalidOperationException("LzxDecoder(int) constructor not found");
			LzxDecompressMethod = lzxType.GetMethod("Decompress", new[] { typeof(Stream), typeof(int), typeof(Stream), typeof(int) })
				?? throw new InvalidOperationException("LzxDecoder.Decompress method not found");
			LzxState = lzxType.GetField("m_state", BindingFlags.Instance | BindingFlags.NonPublic)
				?? throw new InvalidOperationException("LzxDecoder state not found");
		}

		private sealed class DecoderWorkspace
		{
			private readonly object _instance;
			private readonly object _initialState;
			private readonly byte[] _window;
			private readonly List<Array> _tables = new List<Array>();
			public readonly Func<Stream, int, Stream, int, int> Decompress;

			public DecoderWorkspace()
			{
				_instance = LzxCtor.Invoke(new object[] { 16 });
				// FNA stores the decoder state in a struct. Capture its initial counters
				// without allocating a second set of the window and Huffman tables.
				_initialState = LzxState.GetValue(_instance);
				_window = (byte[])LzxState.FieldType.GetField("window").GetValue(_initialState);
				foreach (FieldInfo field in LzxState.FieldType.GetFields())
					if (field.GetValue(_initialState) is Array table && table != _window)
						_tables.Add(table);
				Decompress = (Func<Stream, int, Stream, int, int>)Delegate.CreateDelegate(
					typeof(Func<Stream, int, Stream, int, int>), _instance, LzxDecompressMethod);
			}

			public void Reset()
			{
				for (int i = 0; i < _window.Length; i++)
					_window[i] = 0xDC; // The same initial dictionary as FNA's constructor.
				foreach (Array table in _tables)
					Array.Clear(table, 0, table.Length);
				LzxState.SetValue(_instance, _initialState);
			}
		}

		private readonly Stream _source;
		private readonly int _compressedSize;
		private readonly int _decompressedSize;
		private DecoderWorkspace _decoder;
		private byte[] _compressedBlock;
		private byte[] _frameBuffer;
		private readonly MemoryStream _frameStream;
		private int _compressedRead;
		private int _totalDecompressed;
		private int _frameOffset;
		private int _frameLength;
		private bool _eof;

		public StreamingLzxStream(Stream source, int compressedSize, int decompressedSize)
		{
			_source = source;
			_compressedSize = compressedSize;
			_decompressedSize = decompressedSize;
			_decoder = _cachedDecoder;
			_cachedDecoder = null;
			if (_decoder == null)
				_decoder = new DecoderWorkspace();
			else
				_decoder.Reset();
			_compressedBlock = _cachedCompressedBlock ?? new byte[65536];
			_frameBuffer = _cachedFrameBuffer ?? new byte[32768];
			_cachedCompressedBlock = null;
			_cachedFrameBuffer = null;
			_frameStream = new MemoryStream(_frameBuffer, 0, _frameBuffer.Length, writable: true, publiclyVisible: true);
		}

		public override bool CanRead => true;
		public override bool CanSeek => false;
		public override bool CanWrite => false;
		public override long Length => _decompressedSize;
		public override long Position
		{
			get => _totalDecompressed - (_frameLength - _frameOffset);
			set => throw new NotSupportedException();
		}

		protected override void Dispose(bool disposing)
		{
			if (disposing && _frameBuffer != null)
			{
				_frameStream.Dispose();
				_cachedDecoder = _decoder;
				_decoder = null;
				_cachedCompressedBlock = _compressedBlock;
				_cachedFrameBuffer = _frameBuffer;
				_compressedBlock = null;
				_frameBuffer = null;
			}
			base.Dispose(disposing);
		}

		public override void Flush() { }
		public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();
		public override void SetLength(long value) => throw new NotSupportedException();
		public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();

		public override int Read(byte[] buffer, int offset, int count)
		{
			if (_frameBuffer == null)
				throw new ObjectDisposedException(nameof(StreamingLzxStream));
			int totalRead = 0;
			while (totalRead < count)
			{
				if (_frameOffset >= _frameLength)
				{
					if (!DecodeNextFrame())
					{
						break;
					}
				}
				int available = _frameLength - _frameOffset;
				int toCopy = Math.Min(available, count - totalRead);
				Buffer.BlockCopy(_frameBuffer, _frameOffset, buffer, offset + totalRead, toCopy);
				_frameOffset += toCopy;
				totalRead += toCopy;
			}
			return totalRead;
		}

		public override int ReadByte()
		{
			if (_frameBuffer == null)
				throw new ObjectDisposedException(nameof(StreamingLzxStream));
			if (_frameOffset >= _frameLength && !DecodeNextFrame())
				return -1;
			return _frameBuffer[_frameOffset++];
		}

		private bool DecodeNextFrame()
		{
			if (_eof || _compressedRead >= _compressedSize || _totalDecompressed >= _decompressedSize)
			{
				_eof = true;
				return false;
			}

			int hi = _source.ReadByte();
			int lo = _source.ReadByte();
			if (hi < 0 || lo < 0)
			{
				_eof = true;
				return false;
			}

			int blockSize = (hi << 8) | lo;
			int frameSize = 0x8000;
			if (hi == 0xFF)
			{
				hi = lo;
				int b2 = _source.ReadByte();
				int b3 = _source.ReadByte();
				int b4 = _source.ReadByte();
				if (b2 < 0 || b3 < 0 || b4 < 0)
				{
					_eof = true;
					return false;
				}
				frameSize = (hi << 8) | b2;
				blockSize = (b3 << 8) | b4;
				_compressedRead += 5;
			}
			else
			{
				_compressedRead += 2;
			}

			if (blockSize == 0 || frameSize == 0)
			{
				_eof = true;
				return false;
			}

			if (frameSize > _frameBuffer.Length)
			{
				throw new ContentLoadException($"LZX frame exceeds buffer bounds (block={blockSize}, frame={frameSize})");
			}
			if (blockSize > _compressedBlock.Length)
			{
				_compressedBlock = new byte[blockSize];
			}

			ReadExact(_source, _compressedBlock, 0, blockSize);
			_compressedRead += blockSize;

			_frameStream.Position = 0;
			using (MemoryStream blockStream = new MemoryStream(_compressedBlock, 0, blockSize, writable: false))
			{
				_decoder.Decompress(blockStream, blockSize, _frameStream, frameSize);
			}

			_frameOffset = 0;
			_frameLength = (int)_frameStream.Position;
			_totalDecompressed += _frameLength;
			return _frameLength > 0;
		}
	}

	public static DynamicSpriteFont Read(Stream stream, IServiceProvider services)
	{
		GraphicsDevice device = (services?.GetService(typeof(IGraphicsDeviceService)) as IGraphicsDeviceService)?.GraphicsDevice
			?? throw new InvalidOperationException("No Graphics Device Service");

		byte[] header = new byte[10];
		ReadExact(stream, header, 0, header.Length);
		if (header[0] != (byte)'X' || header[1] != (byte)'N' || header[2] != (byte)'B')
		{
			throw new ContentLoadException("Invalid XNB magic header for DynamicSpriteFont");
		}
		byte version = header[4];
		byte flags = header[5];
		if (version != 4 && version != 5)
		{
			throw new ContentLoadException("Invalid XNB version: " + version);
		}
		int xnbLength = BitConverter.ToInt32(header, 6);
		bool compressed = (flags & 0x80) != 0;

		Stream payload = stream;
		StreamingLzxStream lzxStream = null;
		if (compressed)
		{
			byte[] sizeBytes = new byte[4];
			ReadExact(stream, sizeBytes, 0, 4);
			int decompressedSize = BitConverter.ToInt32(sizeBytes, 0);
			int compressedSize = xnbLength - 14;
			lzxStream = new StreamingLzxStream(stream, compressedSize, decompressedSize);
			payload = lzxStream;
		}

		byte[] cachedPage = _cachedPage;
		_cachedPage = null;
		byte[] texScratch = cachedPage ?? Array.Empty<byte>();
		List<FontPage> keptPages = new List<FontPage>();
		Texture2D pendingTexture = null;
		try
		{
			using BinaryReader reader = new BinaryReader(payload, Encoding.UTF8, leaveOpen: true);
			int typeCount = Read7BitEncodedInt(reader);
			for (int i = 0; i < typeCount; i++)
			{
				reader.ReadString();
				reader.ReadInt32();
			}
			Read7BitEncodedInt(reader); // shared resource count
			Read7BitEncodedInt(reader); // root type index

			float spacing = reader.ReadSingle();
			int lineSpacing = reader.ReadInt32();
			char defaultCharacter = reader.ReadChar();
			int pageCount = reader.ReadInt32();

			DynamicSpriteFont font = new DynamicSpriteFont(spacing, lineSpacing, defaultCharacter);

			for (int p = 0; p < pageCount; p++)
			{
				Read7BitEncodedInt(reader); // Texture2D type index
				SurfaceFormat format = ReadSurfaceFormat(reader, version);
				int width = reader.ReadInt32();
				int height = reader.ReadInt32();
				int levelCount = reader.ReadInt32();

				int level0Length = 0;
				List<(int Length, byte[] Data)> extraMips = null;
				for (int level = 0; level < levelCount; level++)
				{
					int dataSize = reader.ReadInt32();
					if (level == 0)
					{
						if (texScratch.Length < dataSize)
						{
							// VitaGL uploads DXT textures one whole mip at a time.
							// Size the buffer to the largest page seen so far and
							// retain only the scratch used by common small fonts.
							texScratch = new byte[dataSize];
							if (dataSize <= CachedPageLimit)
								cachedPage = texScratch;
						}
						ReadExact(payload, texScratch, 0, dataSize);
						level0Length = dataSize;
					}
					else
					{
						byte[] mipData = new byte[dataSize];
						ReadExact(payload, mipData, 0, dataSize);
						extraMips ??= new List<(int, byte[])>();
						extraMips.Add((dataSize, mipData));
					}
				}

				List<Rectangle> glyphs = ReadRectangleList(reader);
				List<Rectangle> padding = ReadRectangleList(reader);
				List<char> characters = ReadCharList(reader);
				List<Vector3> kerning = ReadVector3List(reader);

				if (ShouldKeepPage(p, characters))
				{
					pendingTexture = new Texture2D(device, width, height, levelCount > 1, format);
					pendingTexture.SetData(0, null, texScratch, 0, level0Length);
					if (extraMips != null)
					{
						for (int i = 0; i < extraMips.Count; i++)
						{
							pendingTexture.SetData(i + 1, null, extraMips[i].Data, 0, extraMips[i].Length);
						}
					}
					keptPages.Add(new FontPage(pendingTexture, glyphs, padding, characters, kerning));
					pendingTexture = null;
				}

				if (p >= 24 && keptPages.Count > 0)
				{
					break;
				}
			}

			font.SetPages(keptPages.ToArray());
			return font;
		}
		catch
		{
			pendingTexture?.Dispose();
			foreach (FontPage page in keptPages)
				page.Texture.Dispose();
			throw;
		}
		finally
		{
			_cachedPage = cachedPage;
			lzxStream?.Dispose();
		}
	}

	private static bool ShouldKeepPage(int pageIndex, List<char> characters)
	{
		if (pageIndex == 0)
		{
			return true;
		}
		for (int i = 0; i < characters.Count; i++)
		{
			char ch = characters[i];
			if (ch < 0x0500 || (ch >= 0x2000 && ch <= 0x206F))
			{
				return true;
			}
		}
		return false;
	}

	private static SurfaceFormat ReadSurfaceFormat(BinaryReader reader, byte version)
	{
		int raw = reader.ReadInt32();
		if (version >= 5)
		{
			return (SurfaceFormat)raw;
		}
		return raw switch
		{
			1 => SurfaceFormat.ColorBgraEXT,
			28 => SurfaceFormat.Dxt1,
			30 => SurfaceFormat.Dxt3,
			32 => SurfaceFormat.Dxt5,
			_ => throw new NotSupportedException("Unsupported legacy surface format: " + raw)
		};
	}

	private static List<Rectangle> ReadRectangleList(BinaryReader reader)
	{
		Read7BitEncodedInt(reader);
		int count = reader.ReadInt32();
		List<Rectangle> list = new List<Rectangle>(count);
		for (int i = 0; i < count; i++)
		{
			list.Add(new Rectangle(reader.ReadInt32(), reader.ReadInt32(), reader.ReadInt32(), reader.ReadInt32()));
		}
		return list;
	}

	private static List<char> ReadCharList(BinaryReader reader)
	{
		Read7BitEncodedInt(reader);
		int count = reader.ReadInt32();
		List<char> list = new List<char>(count);
		for (int i = 0; i < count; i++)
		{
			list.Add(reader.ReadChar());
		}
		return list;
	}

	private static List<Vector3> ReadVector3List(BinaryReader reader)
	{
		Read7BitEncodedInt(reader);
		int count = reader.ReadInt32();
		List<Vector3> list = new List<Vector3>(count);
		for (int i = 0; i < count; i++)
		{
			list.Add(new Vector3(reader.ReadSingle(), reader.ReadSingle(), reader.ReadSingle()));
		}
		return list;
	}

	internal static int Read7BitEncodedInt(BinaryReader reader)
	{
		int value = 0;
		int shift = 0;
		while (true)
		{
			byte b = reader.ReadByte();
			value |= (b & 0x7F) << shift;
			if ((b & 0x80) == 0)
			{
				return value;
			}
			shift += 7;
		}
	}

	internal static void ReadExact(Stream stream, byte[] buffer, int offset, int count)
	{
		int read = 0;
		while (read < count)
		{
			int chunk = stream.Read(buffer, offset + read, count - read);
			if (chunk <= 0)
			{
				throw new EndOfStreamException($"Unexpected end of XNB stream (wanted {count}, got {read})");
			}
			read += chunk;
		}
	}
}
