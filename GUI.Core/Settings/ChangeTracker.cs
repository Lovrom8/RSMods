#nullable enable
using System;
using System.Collections.Generic;

namespace RSMods.Core.Settings;

public sealed class ChangeTracker
{
    private enum Mode { Editing, Undoing, Redoing, Reverting }

    private readonly Stack<Action> _undo = [];
    private readonly Stack<Action> _redo = [];
    private Mode _mode = Mode.Editing;
    private List<Action>? _captured;

    public int ChangeCount => _undo.Count;

    public bool CanRedo => _redo.Count > 0;

    public event EventHandler? Changed;

    // An undo or redo sets values back, and those edits record their own inverse: captured, that inverse is the step
    // that goes the other way. A fresh edit forgets what could be redone.
    public void Record(Action undo)
    {
        ArgumentNullException.ThrowIfNull(undo);
        switch (_mode)
        {
            case Mode.Undoing:
            case Mode.Redoing:
                _captured?.Add(undo);
                return;
            case Mode.Reverting:
                return;
        }

        _undo.Push(undo);
        _redo.Clear();
        Changed?.Invoke(this, EventArgs.Empty);
    }

    public bool Undo() => Step(_undo, _redo, Mode.Undoing);

    public bool Redo() => Step(_redo, _undo, Mode.Redoing);

    public void Revert()
    {
        if (_undo.Count == 0)
            return;

        try
        {
            _mode = Mode.Reverting;
            while (_undo.TryPeek(out Action? undo))
            {
                undo();
                _undo.Pop();
            }
        }
        finally
        {
            _mode = Mode.Editing;
            _redo.Clear();
            Changed?.Invoke(this, EventArgs.Empty);
        }
    }

    public void MarkSaved()
    {
        if (_undo.Count == 0 && _redo.Count == 0)
            return;

        _undo.Clear();
        _redo.Clear();
        Changed?.Invoke(this, EventArgs.Empty);
    }

    private bool Step(Stack<Action> from, Stack<Action> to, Mode mode)
    {
        if (from.Count == 0)
            return false;

        Action step = from.Pop();
        var captured = new List<Action>();
        try
        {
            _mode = mode;
            _captured = captured;
            step();
        }
        catch
        {
            from.Push(step);
            throw;
        }
        finally
        {
            _mode = Mode.Editing;
            _captured = null;
        }

        if (captured.Count > 0)
        {
            // Applied in reverse, so several values set by one step come back in the right order.
            to.Push(() =>
            {
                for (int i = captured.Count - 1; i >= 0; i--)
                    captured[i]();
            });
        }

        Changed?.Invoke(this, EventArgs.Empty);
        return true;
    }
}
