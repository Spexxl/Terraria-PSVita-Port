using System;
using System.Runtime.InteropServices;
using System.Threading;
#if GXMEFFECT
using System.IO;
#endif

internal static unsafe class ManagedProbe
{
#if GXMEFFECT
    [StructLayout(LayoutKind.Sequential)]
    private struct EffectData
    {
        public int Errors;
        public IntPtr ErrorData;
        public int Parameters;
        public IntPtr ParameterData;
        public int Techniques;
        public IntPtr TechniqueData;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct EffectChanges
    {
        public uint RenderCount;
        public IntPtr Render;
        public uint SamplerCount;
        public IntPtr Sampler;
        public uint VertexSamplerCount;
        public IntPtr VertexSampler;
    }

    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_CreateEffect(IntPtr device, byte[] bytes, int length, out IntPtr effect, out IntPtr data);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetEffectTechnique(IntPtr device, IntPtr effect, IntPtr technique);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_ApplyEffect(IntPtr device, IntPtr effect, uint pass, ref EffectChanges changes);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_AddDisposeEffect(IntPtr device, IntPtr effect);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void MOJOSHADER_effectSetRawValueName(IntPtr effectData, string name, void* data, uint offset, uint length);

    private static void ApplyMonoFix(IntPtr device, IntPtr effect, IntPtr data, Color color)
    {
        float one = 1;
        float* ones = stackalloc float[3] { 1, 1, 1 };
        MOJOSHADER_effectSetRawValueName(data, "uColor", &color, 0, 3 * sizeof(float));
        MOJOSHADER_effectSetRawValueName(data, "uSecondaryColor", ones, 0, 3 * sizeof(float));
        MOJOSHADER_effectSetRawValueName(data, "uScreenPosition", ones, 0, 2 * sizeof(float));
        MOJOSHADER_effectSetRawValueName(data, "uScreenResolution", ones, 0, 2 * sizeof(float));
        MOJOSHADER_effectSetRawValueName(data, "uTargetPosition", ones, 0, 2 * sizeof(float));
        MOJOSHADER_effectSetRawValueName(data, "uOpacity", &one, 0, sizeof(float));
        MOJOSHADER_effectSetRawValueName(data, "uTime", &one, 0, sizeof(float));
        var changes = new EffectChanges();
        FNA3D_ApplyEffect(device, effect, 9, ref changes);
        if (changes.RenderCount != 1 || changes.SamplerCount != 0 || changes.VertexSamplerCount != 0)
            throw new InvalidOperationException("Unexpected state changes from the MonoFix pass");
    }

    private static IntPtr LoadEffect(IntPtr device, string name, out IntPtr data)
    {
        var bytes = File.ReadAllBytes("/ux0:/data/Terraria/managed/" + name + ".fxb");
        FNA3D_CreateEffect(device, bytes, bytes.Length, out var effect, out data);
        if (effect == IntPtr.Zero || data == IntPtr.Zero) throw new InvalidOperationException("Missing XNA effect " + name);
        var metadata = *(EffectData*)data;
        if (metadata.Errors != 0 || metadata.Techniques != 1) throw new InvalidOperationException("Invalid XNA effect " + name);
        FNA3D_SetEffectTechnique(device, effect, metadata.TechniqueData);
        return effect;
    }

    private static void ApplySprite(IntPtr device, IntPtr effect, IntPtr data, float translation)
    {
        float* rows = stackalloc float[16] {
            2f / 960, 0, 0, -1 + (2 * translation / 960), 0, -2f / 544, 0, 1,
            0, 0, 1, 0, 0, 0, 0, 1,
        };
        MOJOSHADER_effectSetRawValueName(data, "MatrixTransform", rows, 0, 16 * sizeof(float));
        var changes = new EffectChanges();
        FNA3D_ApplyEffect(device, effect, 0, ref changes);
        if (changes.RenderCount != 2) throw new InvalidOperationException("SpriteEffect did not set both shader stages");
    }
#endif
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

    [StructLayout(LayoutKind.Sequential)]
    private struct BlendState
    {
        public int ColorSource, ColorDestination, ColorFunction;
        public int AlphaSource, AlphaDestination, AlphaFunction;
        public int WriteMask, WriteMask1, WriteMask2, WriteMask3;
        public uint Constant;
        public int SampleMask;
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
    private static extern void FNA3D_SetBlendState(IntPtr device, ref BlendState state);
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
#if GXMEFFECT
        IntPtr effect = IntPtr.Zero;
        IntPtr sprite = IntPtr.Zero;
#endif
        try
        {
#if GXMEFFECT
            effect = LoadEffect(device, "ScreenShader", out var effectData);
            sprite = LoadEffect(device, "SpriteEffect", out var spriteData);
#endif
            texture = FNA3D_CreateTexture2D(device, 0, 1, 1, 1, 0);
            uint white = uint.MaxValue;
            FNA3D_SetTextureData2D(device, texture, 0, 0, 1, 1, 0, &white, sizeof(uint));
            var vertices = FNA3D_GenVertexBuffer(device, 1, 0, 13 * sizeof(Vertex));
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
            var opaque = new BlendState { ColorDestination = 1, AlphaDestination = 1, WriteMask = 15, SampleMask = -1 };
#if GXMEFFECT
            var alphaBlend = new BlendState { ColorDestination = 5, AlphaDestination = 5, WriteMask = 15, SampleMask = -1 };
#endif
            for (int i = 0; i < 8; i++)
            {
                FNA3D_SetBlendState(device, ref opaque);
                FNA3D_Clear(device, 1, ref color, 0, 0);
#if GXMEFFECT
                const uint firstTint = uint.MaxValue, secondTint = uint.MaxValue, thirdTint = uint.MaxValue;
                ApplySprite(device, sprite, spriteData, -96);
                ApplyMonoFix(device, effect, effectData, new Color { R = 0.94f, A = 1 });
#else
                const uint firstTint = 0xFF0000F0, secondTint = 0xFF00F000, thirdTint = 0xFF00F0F0;
#endif
                int shift = 0;
#if GXMEFFECT
                shift = 96;
#endif
                DrawQuad(device, vertices, indices, 224 + shift, 144, 400, firstTint, 1, 1);
#if GXMEFFECT
                ApplyMonoFix(device, effect, effectData, new Color { G = 0.94f, A = 1 });
#endif
                DrawQuad(device, vertices, indices, 480 + shift, 144, 400, secondTint, 0, 0);
#if GXMEFFECT
                ApplyMonoFix(device, effect, effectData, new Color { R = 0.94f, G = 0.94f, A = 1 });
#endif
                DrawQuad(device, vertices, indices, 224 + shift, 420, 510, thirdTint, 5, 2);
#if GXMEFFECT
                ApplySprite(device, sprite, spriteData, -96);
                FNA3D_SetBlendState(device, ref alphaBlend);
                DrawQuad(device, vertices, indices, 600, 420, 510, 0x80787800, 9, 2);
#endif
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
#if GXMEFFECT
            FNA3D_AddDisposeEffect(device, sprite);
            FNA3D_AddDisposeEffect(device, effect);
#endif
            FNA3D_AddDisposeTexture(device, texture);
            FNA3D_DestroyDevice(device);
        }
    }
}
