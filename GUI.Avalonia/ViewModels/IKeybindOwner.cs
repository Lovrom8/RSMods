using System.Threading.Tasks;

namespace RSMods.ViewModels;

/// <summary>A page whose key bind buttons capture keys; <see cref="Views.KeyCaptureButton"/> finds it up its visual tree.</summary>
internal interface IKeybindOwner
{
    /// <summary>
    /// Offers a captured key to a row waiting for one. Returns false when the key isn't accepted in this phase,
    /// so the row keeps waiting.
    /// </summary>
    Task<bool> CaptureKeybindAsync(KeybindRowViewModel row, string frameworkKeyName, KeyCapturePhase phase);
}
