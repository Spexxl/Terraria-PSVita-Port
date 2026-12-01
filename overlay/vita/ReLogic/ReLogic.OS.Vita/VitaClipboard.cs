namespace ReLogic.OS.Vita;

internal sealed class VitaClipboard : IClipboard
{
    private string _value = string.Empty;

    public string Value
    {
        get => _value.Replace("\r", "").Replace("\n", "");
        set => _value = value ?? string.Empty;
    }

    public string MultiLineValue => _value;
}
