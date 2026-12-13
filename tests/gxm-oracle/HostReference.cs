using System;
using System.IO;

internal static unsafe class HostReference
{
    private static void UnpackAbgr(uint abgr, out float r, out float g, out float b, out float a)
    {
        r = (abgr & 0xFFu) / 255f;
        g = ((abgr >> 8) & 0xFFu) / 255f;
        b = ((abgr >> 16) & 0xFFu) / 255f;
        a = ((abgr >> 24) & 0xFFu) / 255f;
    }

    private static void SampleTex(uint* tex, int tw, int th, float u, float v, bool linear,
                                  out float r, out float g, out float b, out float a)
    {
        if (!linear)
        {
            int ix = (int)Math.Floor(u * tw);
            int iy = (int)Math.Floor(v * th);
            if (ix < 0) ix = 0; else if (ix >= tw) ix = tw - 1;
            if (iy < 0) iy = 0; else if (iy >= th) iy = th - 1;
            UnpackAbgr(tex[iy * tw + ix], out r, out g, out b, out a);
            return;
        }

        float fx = u * tw - 0.5f;
        float fy = v * th - 0.5f;
        int x0 = (int)Math.Floor(fx);
        int y0 = (int)Math.Floor(fy);
        float tx = fx - x0;
        float ty = fy - y0;
        int x1 = x0 + 1;
        int y1 = y0 + 1;
        if (x0 < 0) x0 = 0; else if (x0 >= tw) x0 = tw - 1;
        if (x1 < 0) x1 = 0; else if (x1 >= tw) x1 = tw - 1;
        if (y0 < 0) y0 = 0; else if (y0 >= th) y0 = th - 1;
        if (y1 < 0) y1 = 0; else if (y1 >= th) y1 = th - 1;

        UnpackAbgr(tex[y0 * tw + x0], out float r00, out float g00, out float b00, out float a00);
        UnpackAbgr(tex[y0 * tw + x1], out float r10, out float g10, out float b10, out float a10);
        UnpackAbgr(tex[y1 * tw + x0], out float r01, out float g01, out float b01, out float a01);
        UnpackAbgr(tex[y1 * tw + x1], out float r11, out float g11, out float b11, out float a11);

        float w00 = (1f - tx) * (1f - ty);
        float w10 = tx * (1f - ty);
        float w01 = (1f - tx) * ty;
        float w11 = tx * ty;
        r = r00 * w00 + r10 * w10 + r01 * w01 + r11 * w11;
        g = g00 * w00 + g10 * w10 + g01 * w01 + g11 * w11;
        b = b00 * w00 + b10 * w10 + b01 * w01 + b11 * w11;
        a = a00 * w00 + a10 * w10 + a01 * w01 + a11 * w11;
    }

    private static byte ToByte(float v)
    {
        if (v <= 0f) return 0;
        if (v >= 1f) return 255;
        return (byte)(v * 255f + 0.5f);
    }

    public static int Main(string[] args)
    {
        if (args.Length < 1)
        {
            Console.Error.WriteLine("usage: HostReference.exe <out.rgb>");
            return 1;
        }

        const int W = OracleScene.Width;
        const int H = OracleScene.Height;
        float[] fbR = new float[W * H];
        float[] fbG = new float[W * H];
        float[] fbB = new float[W * H];
        for (int i = 0; i < W * H; i++)
        {
            fbR[i] = OracleScene.ClearR;
            fbG[i] = OracleScene.ClearG;
            fbB[i] = OracleScene.ClearB;
        }

        uint* checker = stackalloc uint[16];
        uint* grad = stackalloc uint[16];
        OracleScene.FillChecker(checker);
        OracleScene.FillGradient(grad);

        for (int q = 0; q < OracleScene.Quads.Length; q++)
        {
            var quad = OracleScene.Quads[q];
            uint* tex = quad.TexId == 0 ? checker : grad;
            UnpackAbgr(quad.ColorAbgr, out float vr, out float vg, out float vb, out float va);

            int minX = Math.Max(0, (int)Math.Floor(quad.X));
            int maxX = Math.Min(W, (int)Math.Ceiling(quad.X + quad.W));
            int minY = Math.Max(0, (int)Math.Floor(quad.Y));
            int maxY = Math.Min(H, (int)Math.Ceiling(quad.Y + quad.H));

            for (int py = minY; py < maxY; py++)
            {
                float v = ((py + 0.5f) - quad.Y) / quad.H;
                if (v < 0f || v >= 1f) continue;
                for (int px = minX; px < maxX; px++)
                {
                    float u = ((px + 0.5f) - quad.X) / quad.W;
                    if (u < 0f || u >= 1f) continue;

                    SampleTex(tex, 4, 4, u, v, quad.Linear, out float tr, out float tg, out float tb, out float ta);
                    float sr = tr * vr;
                    float sg = tg * vg;
                    float sb = tb * vb;
                    float sa = ta * va;

                    int idx = py * W + px;
                    if (quad.AlphaBlend)
                    {
                        float inv = 1f - sa;
                        fbR[idx] = sr * sa + fbR[idx] * inv;
                        fbG[idx] = sg * sa + fbG[idx] * inv;
                        fbB[idx] = sb * sa + fbB[idx] * inv;
                    }
                    else
                    {
                        fbR[idx] = sr;
                        fbG[idx] = sg;
                        fbB[idx] = sb;
                    }
                }
            }
        }

        byte[] rgb = new byte[W * H * 3];
        for (int i = 0; i < W * H; i++)
        {
            rgb[i * 3 + 0] = ToByte(fbR[i]);
            rgb[i * 3 + 1] = ToByte(fbG[i]);
            rgb[i * 3 + 2] = ToByte(fbB[i]);
        }
        File.WriteAllBytes(args[0], rgb);
        return 0;
    }
}
