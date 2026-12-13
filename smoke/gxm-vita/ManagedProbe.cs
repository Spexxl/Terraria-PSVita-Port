using System;
using System.Runtime.InteropServices;
using System.Threading;

internal static unsafe class ManagedProbe
{
    [StructLayout(LayoutKind.Sequential)]
    private struct Presentation
    {
        public int Width, Height, Format, Samples;
        public IntPtr Window;
        public byte Fullscreen;
        public int Depth, Interval, Orientation, Usage;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Color
    {
        public float R, G, B, A;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Vertex
    {
        public float X, Y, Z;
        public uint Color;
        public float U, V;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Element
    {
        public int Offset, Format, Usage, Index;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Binding
    {
        public IntPtr Buffer;
        public int Stride, Count;
        public Element* Elements;
        public int Offset, Frequency;
    }

    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr FNA3D_CreateDevice(ref Presentation parameters, byte debug);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_DestroyDevice(IntPtr device);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_Clear(IntPtr device, int options, ref Color color, float depth, int stencil);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SwapBuffers(IntPtr device, IntPtr source, IntPtr destination, IntPtr window);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern int gxm_fna_error(IntPtr device);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void gxm_probe_report();
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr FNA3D_GenVertexBuffer(IntPtr device, byte dynamic, int usage, int bytes);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr FNA3D_GenIndexBuffer(IntPtr device, byte dynamic, int usage, int bytes);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_AddDisposeVertexBuffer(IntPtr device, IntPtr buffer);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_AddDisposeIndexBuffer(IntPtr device, IntPtr buffer);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetVertexBufferData(IntPtr device, IntPtr buffer, int offset, Vertex* data,
                                                       int count, int size, int stride, int options);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetIndexBufferData(IntPtr device, IntPtr buffer, int offset, ushort* data,
                                                      int size, int options);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_ApplyVertexBufferBindings(IntPtr device, ref Binding binding, int count, byte updated, int baseVertex);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_VerifySampler(IntPtr device, int slot, IntPtr texture, IntPtr sampler);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_DrawIndexedPrimitives(IntPtr device, int primitive, int baseVertex, int firstVertex,
                                                        int vertices, int firstIndex, int triangles, IntPtr indices, int indexSize);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr FNA3D_CreateTexture2D(IntPtr device, int format, int width, int height, int levels, byte renderTarget);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetTextureData2D(IntPtr device, IntPtr texture, int x, int y, int width,
                                                     int height, int level, uint* data, int length);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_AddDisposeTexture(IntPtr device, IntPtr texture);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern byte FNA3D_SupportsNoOverwrite(IntPtr device);

    private static void DrawQuad(IntPtr device, IntPtr vertices, IntPtr indices, int left, int top, int bottom,
                                 uint color, ushort first, int options)
    {
        Vertex* quad = stackalloc Vertex[4];
        quad[0] = new Vertex { X = left, Y = top, Color = color };
        quad[1] = new Vertex { X = left + 256, Y = top, Color = color, U = 1 };
        quad[2] = new Vertex { X = left, Y = bottom, Color = color, V = 1 };
        quad[3] = new Vertex { X = left + 256, Y = bottom, Color = color, U = 1, V = 1 };
        ushort* elements = stackalloc ushort[6] { first, (ushort)(first + 1), (ushort)(first + 2),
                                                  (ushort)(first + 2), (ushort)(first + 1), (ushort)(first + 3) };
        FNA3D_SetVertexBufferData(device, vertices, first * sizeof(Vertex), quad, 4, sizeof(Vertex), sizeof(Vertex), options);
        FNA3D_SetIndexBufferData(device, indices, 0, elements, 6 * sizeof(ushort), 0);
        FNA3D_DrawIndexedPrimitives(device, 0, 0, first, 4, 0, 2, indices, 0);
    }

    public static int Main()
    {
        var parameters = new Presentation { Width = 960, Height = 544 };
        var device = FNA3D_CreateDevice(ref parameters, 0);
        if (device == IntPtr.Zero) throw new InvalidOperationException("Could not create the native GXM device");
        IntPtr texture = IntPtr.Zero;
        try
        {
            texture = FNA3D_CreateTexture2D(device, 0, 1, 1, 1, 0);
            uint white = uint.MaxValue;
            FNA3D_SetTextureData2D(device, texture, 0, 0, 1, 1, 0, &white, sizeof(uint));
            var vertices = FNA3D_GenVertexBuffer(device, 1, 0, 9 * sizeof(Vertex));
            var indices = FNA3D_GenIndexBuffer(device, 1, 0, 6 * sizeof(ushort));
            Element* declaration = stackalloc Element[3] {
                new Element { Offset = 0, Format = 2, Usage = 0 },
                new Element { Offset = 12, Format = 4, Usage = 1 },
                new Element { Offset = 16, Format = 1, Usage = 2 },
            };
            var binding = new Binding { Buffer = vertices, Stride = sizeof(Vertex), Count = 3, Elements = declaration };
            FNA3D_ApplyVertexBufferBindings(device, ref binding, 1, 1, 0);
            FNA3D_VerifySampler(device, 0, texture, IntPtr.Zero);
            if (FNA3D_SupportsNoOverwrite(device) == 0) throw new InvalidOperationException("Missing NoOverwrite support");
            var color = new Color { R = 0.25f, G = 0.5f, B = 0.75f, A = 1 };
            for (int i = 0; i < 8; i++)
            {
                FNA3D_Clear(device, 1, ref color, 0, 0);
                DrawQuad(device, vertices, indices, 224, 144, 400, 0xFF0000F0, 1, 1);
                DrawQuad(device, vertices, indices, 480, 144, 400, 0xFF00F000, 0, 0);
                DrawQuad(device, vertices, indices, 224, 420, 510, 0xFF00F0F0, 5, 2);
                if (i == 7)
                {
                    FNA3D_AddDisposeVertexBuffer(device, vertices);
                    FNA3D_AddDisposeIndexBuffer(device, indices);
                }
                FNA3D_SwapBuffers(device, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
                int result = gxm_fna_error(device);
                if (result != 0) throw new InvalidOperationException("GXM draw failed: " + result.ToString("X8"));
            }
            gxm_probe_report();
            Thread.Sleep(15000);
            return 0;
        }
        finally
        {
            FNA3D_AddDisposeTexture(device, texture);
            FNA3D_DestroyDevice(device);
        }
    }
}
