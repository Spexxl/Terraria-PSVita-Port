using System;
using ReLogic.Localization.IME;

namespace ReLogic.OS.Vita;

internal sealed class VitaPlatform : Platform
{
    public VitaPlatform() : base(PlatformType.Vita)
    {
        RegisterService<IPathService>(new VitaPathService());
        RegisterService<IClipboard>(new VitaClipboard());
        RegisterService<IWindowService>(new VitaWindowService());
        RegisterService<IImeService>(new UnsupportedPlatformIme());
    }

    public override void InitializeClientServices(IntPtr windowHandle)
    {
        // Initialization is called after FNA has created its SDL window.
        if (Platform.Get<IImeService>() is IDisposable previous)
            previous.Dispose();
        RegisterService<IImeService>(new VitaIme());
    }
}
