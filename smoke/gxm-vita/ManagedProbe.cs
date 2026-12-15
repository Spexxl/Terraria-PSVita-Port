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

    private static void ApplyDefaultPass(IntPtr device, IntPtr effect)
    {
        /* The Default fragment passes only multiply texel by vertex color. */
        var changes = new EffectChanges();
        FNA3D_ApplyEffect(device, effect, 0, ref changes);
    }

    private static void ApplySpriteAffine(IntPtr device, IntPtr effect, IntPtr data,
                                          float a00, float a01, float a02, float a10, float a11, float a12)
    {
        /* Pixel-space affine A, then pixels to NDC, as DX9 rows c0..c3. */
        float* rows = stackalloc float[16] {
            2f * a00 / 960, 2f * a01 / 960, 0, 2f * a02 / 960 - 1,
            -2f * a10 / 544, -2f * a11 / 544, 0, 1 - 2f * a12 / 544,
            0, 0, 1, 0, 0, 0, 0, 1,
        };
        MOJOSHADER_effectSetRawValueName(data, "MatrixTransform", rows, 0, 16 * sizeof(float));
        var changes = new EffectChanges();
        FNA3D_ApplyEffect(device, effect, 0, ref changes);
        if (changes.RenderCount != 2) throw new InvalidOperationException("SpriteEffect did not set both shader stages");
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

    [StructLayout(LayoutKind.Sequential)]
    private struct Viewport
    {
        public int X, Y, W, H;
        public float MinDepth, MaxDepth;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Rect
    {
        public int X, Y, W, H;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct RasterizerState
    {
        public int FillMode, CullMode;
        public float DepthBias, SlopeScaleDepthBias;
        public byte ScissorEnable, MultiSampleAA;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct DepthStencilState
    {
        public byte DepthEnable, DepthWriteEnable;
        public int DepthFunction;
        public byte StencilEnable;
        public int StencilMask, StencilWriteMask;
        public byte TwoSided;
        public int StencilFail, StencilDepthFail, StencilPass, StencilFunction;
        public int CcwStencilFail, CcwStencilDepthFail, CcwStencilPass, CcwStencilFunction;
        public int ReferenceStencil;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct SamplerState
    {
        public int Filter, AddressU, AddressV, AddressW;
        public float MipBias;
        public int MaxAnisotropy, MaxMipLevel;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct ByteColor
    {
        public byte R, G, B, A;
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
    private static extern void FNA3D_VerifySampler(IntPtr device, int slot, IntPtr texture, ref SamplerState sampler);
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
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetViewport(IntPtr device, ref Viewport viewport);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetScissorRect(IntPtr device, ref Rect rect);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_ApplyRasterizerState(IntPtr device, ref RasterizerState state);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetDepthStencilState(IntPtr device, ref DepthStencilState state);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_DrawPrimitives(IntPtr device, int primitive, int vertexStart, int primitiveCount);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr FNA3D_GenDepthStencilRenderbuffer(IntPtr device, int width, int height, int format, int samples);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_AddDisposeRenderbuffer(IntPtr device, IntPtr renderbuffer);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetRenderTargets(IntPtr device, IntPtr targets, int count, IntPtr depthBuffer, int depthFormat, byte preserve);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_GetBackbufferSize(IntPtr device, out int width, out int height);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern int FNA3D_GetBackbufferSurfaceFormat(IntPtr device);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern int FNA3D_GetBackbufferDepthFormat(IntPtr device);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern int FNA3D_GetBackbufferMultiSampleCount(IntPtr device);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_GetMaxTextureSlots(IntPtr device, out int textures, out int vertexTextures);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern int FNA3D_GetMaxMultiSampleCount(IntPtr device, int format, int preferred);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetBlendFactor(IntPtr device, ref ByteColor factor);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_GetBlendFactor(IntPtr device, out ByteColor factor);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetMultiSampleMask(IntPtr device, int mask);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern int FNA3D_GetMultiSampleMask(IntPtr device);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetReferenceStencil(IntPtr device, int reference);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern int FNA3D_GetReferenceStencil(IntPtr device);

    private static void DrawQuad(IntPtr device, IntPtr vertices, IntPtr indices, int left, int top, int bottom,
                                 uint color, ushort first, int options)
    {
        DrawQuadSized(device, vertices, indices, left, top, 256, bottom - top, color, first, options);
    }

    private static void DrawQuadSized(IntPtr device, IntPtr vertices, IntPtr indices, int left, int top,
                                      int width, int height, uint color, ushort first, int options)
    {
        Vertex* quad = stackalloc Vertex[4];
        quad[0] = new Vertex { X = left, Y = top, Color = color };
        quad[1] = new Vertex { X = left + width, Y = top, Color = color, U = 1 };
        quad[2] = new Vertex { X = left, Y = top + height, Color = color, V = 1 };
        quad[3] = new Vertex { X = left + width, Y = top + height, Color = color, U = 1, V = 1 };
        ushort* elements = stackalloc ushort[6] { first, (ushort)(first + 1), (ushort)(first + 2),
                                                  (ushort)(first + 2), (ushort)(first + 1), (ushort)(first + 3) };
        FNA3D_SetVertexBufferData(device, vertices, first * sizeof(Vertex), quad, 4, sizeof(Vertex), sizeof(Vertex), options);
        FNA3D_SetIndexBufferData(device, indices, 0, elements, 6 * sizeof(ushort), 0);
        FNA3D_DrawIndexedPrimitives(device, 0, 0, first, 4, 0, 2, indices, 0);
    }

    public static int Main()
    {
        var parameters = new Presentation { Width = 960, Height = 544, Depth = 1 };
        var device = FNA3D_CreateDevice(ref parameters, 0);
        if (device == IntPtr.Zero) throw new InvalidOperationException("Could not create the native GXM device");
        IntPtr texture = IntPtr.Zero;
        IntPtr samplerTexture = IntPtr.Zero;
        IntPtr depthBuffer = IntPtr.Zero;
#if GXMEFFECT
        IntPtr effect = IntPtr.Zero;
        IntPtr sprite = IntPtr.Zero;
        IntPtr pixelEffect = IntPtr.Zero;
        IntPtr tileEffect = IntPtr.Zero;
#endif
        try
        {
            FNA3D_GetBackbufferSize(device, out int bbWidth, out int bbHeight);
            FNA3D_GetMaxTextureSlots(device, out int maxTextures, out int maxVertexTextures);
            if (bbWidth != 960 || bbHeight != 544 || FNA3D_GetBackbufferSurfaceFormat(device) != 0 ||
                FNA3D_GetBackbufferDepthFormat(device) != 1 || FNA3D_GetBackbufferMultiSampleCount(device) != 0 ||
                maxTextures != 16 || maxVertexTextures != 0 || FNA3D_GetMaxMultiSampleCount(device, 0, 4) != 0)
                throw new InvalidOperationException("Unexpected backbuffer or feature info from the GXM device");
            var blendFactor = new ByteColor { R = 128, G = 64, B = 32, A = 255 };
            FNA3D_SetBlendFactor(device, ref blendFactor);
            FNA3D_GetBlendFactor(device, out ByteColor readFactor);
            FNA3D_SetMultiSampleMask(device, 7);
            int multiSampleMask = FNA3D_GetMultiSampleMask(device);
            FNA3D_SetMultiSampleMask(device, -1);
            FNA3D_SetReferenceStencil(device, 5);
            int referenceStencil = FNA3D_GetReferenceStencil(device);
            FNA3D_SetReferenceStencil(device, 0);
            if (readFactor.R != 128 || readFactor.G != 64 || readFactor.B != 32 || readFactor.A != 255 ||
                multiSampleMask != 7 || referenceStencil != 5)
                throw new InvalidOperationException("Blend factor, sample mask or reference stencil did not round-trip");
#if GXMEFFECT
            effect = LoadEffect(device, "ScreenShader", out var effectData);
            sprite = LoadEffect(device, "SpriteEffect", out var spriteData);
            pixelEffect = LoadEffect(device, "PixelShader", out var pixelData);
            tileEffect = LoadEffect(device, "TileShader", out var tileData);
#endif
            texture = FNA3D_CreateTexture2D(device, 0, 1, 1, 1, 0);
            uint white = uint.MaxValue;
            FNA3D_SetTextureData2D(device, texture, 0, 0, 1, 1, 0, &white, sizeof(uint));
            samplerTexture = FNA3D_CreateTexture2D(device, 0, 2, 2, 1, 0);
            byte* pattern = stackalloc byte[16] {
                255, 255, 255, 255, 0, 0, 0, 255,
                0, 0, 0, 255, 255, 255, 255, 255,
            };
            FNA3D_SetTextureData2D(device, samplerTexture, 0, 0, 2, 2, 0, (uint*)pattern, 16);
            depthBuffer = FNA3D_GenDepthStencilRenderbuffer(device, 960, 544, 1, 0);
            if (depthBuffer == IntPtr.Zero) throw new InvalidOperationException("Could not create the depth renderbuffer");
            FNA3D_SetRenderTargets(device, IntPtr.Zero, 0, depthBuffer, 1, 0);
            var vertices = FNA3D_GenVertexBuffer(device, 1, 0, 40 * sizeof(Vertex));
            var indices = FNA3D_GenIndexBuffer(device, 1, 0, 6 * sizeof(ushort));
            Element* declaration = stackalloc Element[3] {
                new Element { Offset = 0, Format = 2, Usage = 0 },
                new Element { Offset = 12, Format = 4, Usage = 1 },
                new Element { Offset = 16, Format = 1, Usage = 2 },
            };
            var binding = new Binding { Buffer = vertices, Stride = sizeof(Vertex), Count = 3, Elements = declaration };
            FNA3D_ApplyVertexBufferBindings(device, ref binding, 1, 1, 0);
            var pointClamp = new SamplerState { Filter = 1, AddressU = 1, AddressV = 1, AddressW = 1, MaxAnisotropy = 4 };
            FNA3D_VerifySampler(device, 0, texture, ref pointClamp);
            if (FNA3D_SupportsNoOverwrite(device) == 0) throw new InvalidOperationException("Missing NoOverwrite support");
            var color = new Color { R = 0.25f, G = 0.5f, B = 0.75f, A = 1 };
            var opaque = new BlendState { ColorDestination = 1, AlphaDestination = 1, WriteMask = 15, SampleMask = -1 };
#if GXMEFFECT
            var alphaBlend = new BlendState { ColorDestination = 5, AlphaDestination = 5, WriteMask = 15, SampleMask = -1 };
#endif
            for (int i = 0; i < 8; i++)
            {
                FNA3D_SetBlendState(device, ref opaque);
                FNA3D_Clear(device, 3, ref color, 1, 0);
#if GXMEFFECT
                const uint firstTint = uint.MaxValue, secondTint = uint.MaxValue, thirdTint = uint.MaxValue;
                ApplySprite(device, sprite, spriteData, -96);
                ApplyDefaultPass(device, effect);
                ApplyDefaultPass(device, pixelEffect);
                ApplyDefaultPass(device, tileEffect);
                ApplyMonoFix(device, effect, effectData, new Color { R = 0.94f, A = 1 });
#else
                const uint firstTint = 0xFF0000F0, secondTint = 0xFF00F000, thirdTint = 0xFF00F0F0;
#endif
                int shift = 0;
#if GXMEFFECT
                shift = 96;
#endif
#if !GXMEFFECT
                /* Phase 1 state tests in free screen areas; they restore every
                 * piece of state before the original quads below. */
                var depthLessEqual = new DepthStencilState {
                    DepthEnable = 1, DepthWriteEnable = 1, DepthFunction = 3,
                    StencilMask = -1, StencilWriteMask = -1,
                };
                var depthLess = new DepthStencilState {
                    DepthEnable = 1, DepthWriteEnable = 0, DepthFunction = 2,
                    StencilMask = -1, StencilWriteMask = -1,
                };
                var depthOff = new DepthStencilState { StencilMask = -1, StencilWriteMask = -1 };
                FNA3D_SetDepthStencilState(device, ref depthLessEqual);
                DrawQuad(device, vertices, indices, 224, 16, 116, firstTint, 13, 0);
                DrawQuad(device, vertices, indices, 480, 16, 116, firstTint, 17, 0);
                FNA3D_SetDepthStencilState(device, ref depthLess);
                DrawQuad(device, vertices, indices, 224, 16, 116, secondTint, 13, 0);
                FNA3D_SetDepthStencilState(device, ref depthLessEqual);
                DrawQuad(device, vertices, indices, 480, 16, 116, secondTint, 17, 0);
                FNA3D_SetDepthStencilState(device, ref depthOff);

                var quarterViewport = new Viewport { X = 480, Y = 272, W = 480, H = 272, MinDepth = 0, MaxDepth = 1 };
                FNA3D_SetViewport(device, ref quarterViewport);
                DrawQuadSized(device, vertices, indices, 0, 0, 960, 544, secondTint, 21, 0);
                var fullViewport = new Viewport { X = 0, Y = 0, W = 960, H = 544, MinDepth = 0, MaxDepth = 1 };
                FNA3D_SetViewport(device, ref fullViewport);

                var rasterizerOn = new RasterizerState { ScissorEnable = 1, MultiSampleAA = 1 };
                var rasterizerOff = new RasterizerState { MultiSampleAA = 1 };
                FNA3D_ApplyRasterizerState(device, ref rasterizerOn);
                var scissorStrip = new Rect { X = 0, Y = 272, W = 480, H = 272 };
                FNA3D_SetScissorRect(device, ref scissorStrip);
                DrawQuadSized(device, vertices, indices, 0, 0, 960, 544, secondTint, 25, 0);
                FNA3D_ApplyRasterizerState(device, ref rasterizerOff);

                Vertex* triangle = stackalloc Vertex[3];
                triangle[0] = new Vertex { X = 800, Y = 16, Color = firstTint };
                triangle[1] = new Vertex { X = 940, Y = 16, Color = firstTint };
                triangle[2] = new Vertex { X = 800, Y = 116, Color = firstTint };
                FNA3D_SetVertexBufferData(device, vertices, 29 * sizeof(Vertex), triangle, 3,
                                          sizeof(Vertex), sizeof(Vertex), 0);
                FNA3D_DrawPrimitives(device, 0, 29, 1);

                var linearClamp = new SamplerState { Filter = 0, AddressU = 1, AddressV = 1, AddressW = 1, MaxAnisotropy = 4 };
                FNA3D_VerifySampler(device, 0, samplerTexture, ref pointClamp);
                DrawQuadSized(device, vertices, indices, 500, 420, 160, 90, uint.MaxValue, 32, 0);
                FNA3D_VerifySampler(device, 0, samplerTexture, ref linearClamp);
                DrawQuadSized(device, vertices, indices, 680, 420, 160, 90, uint.MaxValue, 36, 0);
                FNA3D_VerifySampler(device, 0, texture, ref pointClamp);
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
                /* Full SpriteEffect: general affine (45-degree rotation about
                 * the quad centre) over the 2x2 atlas texture. */
                const float cos45 = 0.70710678f, sin45 = 0.70710678f;
                ApplySpriteAffine(device, sprite, spriteData,
                                  cos45, -sin45, 104f * (1 - cos45) + sin45 * 104f,
                                  sin45, cos45, 104f * (1 - cos45) - sin45 * 104f);
                FNA3D_VerifySampler(device, 0, samplerTexture, ref pointClamp);
                FNA3D_SetBlendState(device, ref opaque);
                DrawQuadSized(device, vertices, indices, 24, 24, 160, 160, uint.MaxValue, 13, 0);
                FNA3D_VerifySampler(device, 0, texture, ref pointClamp);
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
            FNA3D_AddDisposeEffect(device, tileEffect);
            FNA3D_AddDisposeEffect(device, pixelEffect);
            FNA3D_AddDisposeEffect(device, sprite);
            FNA3D_AddDisposeEffect(device, effect);
#endif
            FNA3D_AddDisposeTexture(device, samplerTexture);
            FNA3D_AddDisposeTexture(device, texture);
            if (depthBuffer != IntPtr.Zero) FNA3D_AddDisposeRenderbuffer(device, depthBuffer);
            FNA3D_DestroyDevice(device);
        }
    }
}
