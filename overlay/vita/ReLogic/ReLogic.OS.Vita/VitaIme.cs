using Microsoft.Xna.Framework.Input;
using ReLogic.Localization.IME;

namespace ReLogic.OS.Vita;

// SDL text input works for keyboards. The console's on-screen keyboard is a
// separate hardware integration task; candidate composition is not provided yet.
internal sealed class VitaIme : PlatformIme
{
    private bool _disposed;
    public override string CompositionString => string.Empty;
    public override bool IsCandidateListVisible => false;
    public override uint? SelectedCandidate => null;
    public override uint CandidateCount => 0;
    public override string GetCandidate(uint index) => string.Empty;

    public VitaIme() => TextInputEXT.TextInput += HandleText;

    private void HandleText(char character)
    {
        if (IsEnabled)
            OnKeyPress(character);
    }

    protected override void OnEnable() => TextInputEXT.StartTextInput();
    protected override void OnDisable() => TextInputEXT.StopTextInput();

    protected override void Dispose(bool disposing)
    {
        if (!_disposed)
        {
            if (disposing && IsEnabled)
                Disable();
            TextInputEXT.TextInput -= HandleText;
            _disposed = true;
        }
        base.Dispose(disposing);
    }
}
