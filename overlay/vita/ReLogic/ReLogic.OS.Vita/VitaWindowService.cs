using Microsoft.Xna.Framework;

namespace ReLogic.OS.Vita;

internal sealed class VitaWindowService : IWindowService
{
    public void SetUnicodeTitle(GameWindow window, string title) => window.Title = title;
    public float GetScaling() => 1f;
    public bool IsSizeable(GameWindow window) => false;
    public Rectangle GetBounds(GameWindow window) => window.ClientBounds;
    public void StartFlashingIcon(GameWindow window) { }
    public void StopFlashingIcon(GameWindow window) { }
    public void SetQuickEditEnabled(bool enabled) { }
    public void Activate(GameWindow window) { }
    public void SetPosition(GameWindow window, int x, int y) { }
}
