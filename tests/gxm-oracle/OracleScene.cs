using System;

internal static unsafe class OracleScene
{
    public const int Width = 960;
    public const int Height = 544;
    public const float ClearR = 0.12f;
    public const float ClearG = 0.22f;
    public const float ClearB = 0.34f;
    public const float ClearA = 1.0f;

    public struct QuadSpec
    {
        public float X, Y, W, H;
        public uint ColorAbgr;
        public int TexId; // 0 = checker, 1 = gradient
        public bool Linear;
        public bool AlphaBlend;
    }

    public static readonly QuadSpec[] Quads = new QuadSpec[]
    {
        new QuadSpec { X = 64,  Y = 80,  W = 180, H = 180, ColorAbgr = 0xFFFFFFFFu, TexId = 0, Linear = false, AlphaBlend = false },
        new QuadSpec { X = 280, Y = 80,  W = 180, H = 180, ColorAbgr = 0xFF4090FFu, TexId = 0, Linear = true,  AlphaBlend = false },
        new QuadSpec { X = 496, Y = 80,  W = 180, H = 180, ColorAbgr = 0xFFFFFF80u, TexId = 1, Linear = false, AlphaBlend = false },
        new QuadSpec { X = 220, Y = 210, W = 520, H = 220, ColorAbgr = 0x8030D0A0u, TexId = 1, Linear = true,  AlphaBlend = true  },
    };

    public static void FillChecker(uint* tex)
    {
        for (int row = 0; row < 4; row++)
            for (int col = 0; col < 4; col++)
                tex[row * 4 + col] = ((row + col) & 1) == 0 ? 0xFFFFFFFFu : 0xFF202020u;
    }

    public static void FillGradient(uint* tex)
    {
        for (int row = 0; row < 4; row++)
        {
            for (int col = 0; col < 4; col++)
            {
                uint r = (uint)(col * 85);
                uint g = (uint)(row * 85);
                uint b = 200u;
                tex[row * 4 + col] = 0xFF000000u | (b << 16) | (g << 8) | r;
            }
        }
    }
}
