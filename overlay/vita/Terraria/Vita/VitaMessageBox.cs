using System;

namespace Terraria.Utilities;

public static class MessageBox
{
    public static DialogResult Show(string message, string title,
        MessageBoxButtons buttons = MessageBoxButtons.OK, MessageBoxIcon icon = MessageBoxIcon.None)
    {
        Console.Error.WriteLine(title + ": " + message);
        // Log-only dialogs must not approve destructive/retry questions.
        if (buttons == MessageBoxButtons.OK)
            return DialogResult.OK;
        return buttons == MessageBoxButtons.YesNo ? DialogResult.No : DialogResult.Cancel;
    }
}
