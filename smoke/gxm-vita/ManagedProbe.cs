using System;
using System.Runtime.InteropServices;
using System.Threading;

internal static class ManagedProbe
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

    public static int Main()
    {
        var parameters = new Presentation { Width = 960, Height = 544 };
        var device = FNA3D_CreateDevice(ref parameters, 0);
        if (device == IntPtr.Zero) throw new InvalidOperationException("Could not create the native GXM device");
        try
        {
            var color = new Color { R = 0.25f, G = 0.5f, B = 0.75f, A = 1 };
            for (int i = 0; i < 8; i++)
            {
                FNA3D_Clear(device, 1, ref color, 0, 0);
                FNA3D_SwapBuffers(device, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
                int result = gxm_fna_error(device);
                if (result != 0) throw new InvalidOperationException("GXM draw failed: " + result.ToString("X8"));
            }
            gxm_probe_report();
            Thread.Sleep(15000);
            return 0;
        }
        finally { FNA3D_DestroyDevice(device); }
    }
}
