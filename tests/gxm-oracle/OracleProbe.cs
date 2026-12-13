using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;

internal static unsafe class OracleProbe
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
    private struct SamplerState
    {
        public int Filter, AddressU, AddressV, AddressW;
        public float MipBias;
        public int MaxAnisotropy, MaxMipLevel;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Viewport
    {
        public int X, Y, W, H;
        public float MinDepth, MaxDepth;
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

    [DllImport("SDL3", CallingConvention = CallingConvention.Cdecl)]
    private static extern int SDL_Init(uint flags);
    [DllImport("SDL3", CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr SDL_CreateWindow(string title, int w, int h, ulong flags);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern uint FNA3D_PrepareWindowAttributes();

    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr FNA3D_CreateDevice(ref Presentation parameters, byte debug);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_DestroyDevice(IntPtr device);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_Clear(IntPtr device, int options, ref Color color, float depth, int stencil);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SwapBuffers(IntPtr device, IntPtr source, IntPtr destination, IntPtr window);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetViewport(IntPtr device, ref Viewport viewport);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_ApplyRasterizerState(IntPtr device, ref RasterizerState state);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetDepthStencilState(IntPtr device, ref DepthStencilState state);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr FNA3D_GenVertexBuffer(IntPtr device, byte dynamic, int usage, int bytes);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_AddDisposeVertexBuffer(IntPtr device, IntPtr buffer);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetVertexBufferData(IntPtr device, IntPtr buffer, int offset, void* data, int count, int elementSize, int stride, int options);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr FNA3D_GenIndexBuffer(IntPtr device, byte dynamic, int usage, int bytes);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_AddDisposeIndexBuffer(IntPtr device, IntPtr buffer);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetIndexBufferData(IntPtr device, IntPtr buffer, int offset, void* data, int bytes, int options);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr FNA3D_CreateTexture2D(IntPtr device, int format, int w, int h, int levels, byte renderTarget);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_AddDisposeTexture(IntPtr device, IntPtr texture);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetTextureData2D(IntPtr device, IntPtr texture, int x, int y, int w, int h, int level, void* data, int bytes);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_VerifySampler(IntPtr device, int index, IntPtr texture, ref SamplerState sampler);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_ApplyVertexBufferBindings(IntPtr device, ref Binding bindings, int count, byte bindingsUpdated, int baseVertex);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_SetBlendState(IntPtr device, ref BlendState state);
    [DllImport("FNA3D", CallingConvention = CallingConvention.Cdecl)]
    private static extern void FNA3D_DrawIndexedPrimitives(IntPtr device, int topology, int baseVertex, int minIndex, int numVertices, int startIndex, int primitiveCount, IntPtr indices, int indexSize);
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

    private static void WriteQuad(Vertex* v, int idx, float x, float y, float w, float h, uint color)
    {
        int b = idx * 4;
        v[b + 0] = new Vertex { X = x,     Y = y,     Color = color, U = 0, V = 0 };
        v[b + 1] = new Vertex { X = x + w, Y = y,     Color = color, U = 1, V = 0 };
        v[b + 2] = new Vertex { X = x + w, Y = y + h, Color = color, U = 1, V = 1 };
        v[b + 3] = new Vertex { X = x,     Y = y + h, Color = color, U = 0, V = 1 };
    }

    private static void ApplySpriteMatrix(IntPtr device, IntPtr effect, IntPtr data)
    {
        // Standard SpriteBatch orthographic projection for 960x544
        float* matrix = stackalloc float[16] {
            2f / 960f, 0f,         0f, -1f,
            0f,       -2f / 544f,  0f,  1f,
            0f,        0f,         1f,  0f,
            0f,        0f,         0f,  1f,
        };
        MOJOSHADER_effectSetRawValueName(data, "MatrixTransform", matrix, 0, 16 * sizeof(float));
        var changes = new EffectChanges();
        FNA3D_ApplyEffect(device, effect, 0, ref changes);
    }

    public static int Main()
    {
        IntPtr window = IntPtr.Zero;
        string backend = "gxm";
#if !GXM_ORACLE
        backend = "vitagl";
        SDL_Init(0x20u);
        uint flags = FNA3D_PrepareWindowAttributes();
        window = SDL_CreateWindow("GXM Visual Oracle", 960, 544, flags);
        if (window == IntPtr.Zero) throw new InvalidOperationException("SDL_CreateWindow failed");
#endif
        var presentation = new Presentation
        {
            Width = 960,
            Height = 544,
            Window = window,
            Fullscreen = 1,
            Depth = 1,
            Interval = 1,
        };
        IntPtr device = FNA3D_CreateDevice(ref presentation, 0);
        if (device == IntPtr.Zero) throw new InvalidOperationException("FNA3D_CreateDevice failed");

        IntPtr effect = IntPtr.Zero, effectData = IntPtr.Zero;
        IntPtr checkerTex = IntPtr.Zero, gradTex = IntPtr.Zero;
        try
        {
            byte[] fxb = File.ReadAllBytes("/ux0:/data/Terraria/managed/SpriteEffect.fxb");
            FNA3D_CreateEffect(device, fxb, fxb.Length, out effect, out effectData);
            if (effect == IntPtr.Zero || effectData == IntPtr.Zero)
                throw new InvalidOperationException("FNA3D_CreateEffect(SpriteEffect.fxb) failed");
            var meta = *(EffectData*)effectData;
            if (meta.Errors != 0 || meta.Techniques < 1)
                throw new InvalidOperationException("Invalid SpriteEffect metadata");
            FNA3D_SetEffectTechnique(device, effect, meta.TechniqueData);

            // 4x4 textures from shared OracleScene
            uint* checker = stackalloc uint[16];
            OracleScene.FillChecker(checker);
            checkerTex = FNA3D_CreateTexture2D(device, 0, 4, 4, 1, 0);
            FNA3D_SetTextureData2D(device, checkerTex, 0, 0, 4, 4, 0, checker, 16 * sizeof(uint));

            uint* grad = stackalloc uint[16];
            OracleScene.FillGradient(grad);
            gradTex = FNA3D_CreateTexture2D(device, 0, 4, 4, 1, 0);
            FNA3D_SetTextureData2D(device, gradTex, 0, 0, 4, 4, 0, grad, 16 * sizeof(uint));

            int quadCount = OracleScene.Quads.Length;
            IntPtr vb = FNA3D_GenVertexBuffer(device, 0, 0, quadCount * 4 * sizeof(Vertex));
            IntPtr ib = FNA3D_GenIndexBuffer(device, 0, 0, quadCount * 6 * sizeof(ushort));

            Vertex* verts = stackalloc Vertex[quadCount * 4];
            for (int q = 0; q < quadCount; q++)
            {
                var qs = OracleScene.Quads[q];
                WriteQuad(verts, q, qs.X, qs.Y, qs.W, qs.H, qs.ColorAbgr);
            }

            ushort* indices = stackalloc ushort[quadCount * 6];
            for (int q = 0; q < quadCount; q++)
            {
                ushort v0 = (ushort)(q * 4);
                int i0 = q * 6;
                indices[i0 + 0] = v0;
                indices[i0 + 1] = (ushort)(v0 + 1);
                indices[i0 + 2] = (ushort)(v0 + 2);
                indices[i0 + 3] = v0;
                indices[i0 + 4] = (ushort)(v0 + 2);
                indices[i0 + 5] = (ushort)(v0 + 3);
            }
            FNA3D_SetVertexBufferData(device, vb, 0, verts, quadCount * 4, sizeof(Vertex), sizeof(Vertex), 0);
            FNA3D_SetIndexBufferData(device, ib, 0, indices, quadCount * 6 * sizeof(ushort), 0);

            Element* decl = stackalloc Element[3];
            decl[0] = new Element { Offset = 0,  Format = 2, Usage = 0 }; // Vector3 Position
            decl[1] = new Element { Offset = 12, Format = 4, Usage = 1 }; // Color
            decl[2] = new Element { Offset = 16, Format = 1, Usage = 2 }; // Vector2 TexCoord
            var binding = new Binding { Buffer = vb, Stride = sizeof(Vertex), Count = 3, Elements = decl };

            var viewport = new Viewport { X = 0, Y = 0, W = 960, H = 544, MinDepth = 0f, MaxDepth = 1f };
            var rasterizer = new RasterizerState { MultiSampleAA = 0 };
            var depthOff = new DepthStencilState { StencilMask = -1, StencilWriteMask = -1 };
            var opaque = new BlendState { ColorDestination = 1, AlphaDestination = 1, WriteMask = 15, SampleMask = -1 };
            // Blend.SourceAlpha = 4, Blend.InverseSourceAlpha = 5 (FNA Blend enum)
            var alphaBlend = new BlendState
            {
                ColorSource = 4, ColorDestination = 5, ColorFunction = 0,
                AlphaSource = 4, AlphaDestination = 5, AlphaFunction = 0,
                WriteMask = 15, SampleMask = -1,
            };
            var pointClamp = new SamplerState { Filter = 1, AddressU = 1, AddressV = 1, AddressW = 1, MaxAnisotropy = 1 };
            var linearClamp = new SamplerState { Filter = 0, AddressU = 1, AddressV = 1, AddressW = 1, MaxAnisotropy = 1 };
            var clearColor = new Color { R = OracleScene.ClearR, G = OracleScene.ClearG, B = OracleScene.ClearB, A = OracleScene.ClearA };

            for (int frame = 0; frame < 8; frame++)
            {
                FNA3D_SetViewport(device, ref viewport);
                FNA3D_ApplyRasterizerState(device, ref rasterizer);
                FNA3D_SetDepthStencilState(device, ref depthOff);
                FNA3D_SetBlendState(device, ref opaque);
                FNA3D_Clear(device, 3, ref clearColor, 1f, 0);

                FNA3D_ApplyVertexBufferBindings(device, ref binding, 1, 1, 0);
                ApplySpriteMatrix(device, effect, effectData);

                for (int q = 0; q < quadCount; q++)
                {
                    var qs = OracleScene.Quads[q];
                    if (qs.AlphaBlend) FNA3D_SetBlendState(device, ref alphaBlend);
                    else FNA3D_SetBlendState(device, ref opaque);
                    IntPtr tex = qs.TexId == 0 ? checkerTex : gradTex;
                    if (qs.Linear) FNA3D_VerifySampler(device, 0, tex, ref linearClamp);
                    else FNA3D_VerifySampler(device, 0, tex, ref pointClamp);
                    FNA3D_DrawIndexedPrimitives(device, 0, 0, q * 4, 4, q * 6, 2, ib, 0);
                }

                FNA3D_SwapBuffers(device, IntPtr.Zero, IntPtr.Zero, window);
            }

            FNA3D_AddDisposeVertexBuffer(device, vb);
            FNA3D_AddDisposeIndexBuffer(device, ib);
            File.WriteAllText("/ux0:/data/Terraria/oracle-done.txt", backend + "\n");
            Console.WriteLine("PASS oracle SpriteEffect " + backend + ": 8 frames");
            Console.Out.Flush();
            Thread.Sleep(15000);
            return 0;
        }
        finally
        {
            if (effect != IntPtr.Zero) FNA3D_AddDisposeEffect(device, effect);
            if (gradTex != IntPtr.Zero) FNA3D_AddDisposeTexture(device, gradTex);
            if (checkerTex != IntPtr.Zero) FNA3D_AddDisposeTexture(device, checkerTex);
            FNA3D_DestroyDevice(device);
        }
    }
}
