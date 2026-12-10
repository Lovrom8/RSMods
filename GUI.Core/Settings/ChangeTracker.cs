#nullable enable
using System;
using System.Collections.Generic;

namespace RSMods.Core.Settings;

public sealed class ChangeTracker
{
    private readonly Stack<Action> _undo = [];
    private bool _isUndoing;

    public int ChangeCount => _undo.Count;

    public event EventHandler? Changed;

    public void Record(Action undo)
    {
        ArgumentNullException.ThrowIfNull(undo);
        if (_isUndoing)
            return;

        _undo.Push(undo);
        Changed?.Invoke(this, EventArgs.Empty);
    }

    public bool Undo()
    {
        if (_undo.Count == 0)
            return false;

        Action undo = _undo.Pop();
        try
        {
            _isUndoing = true;
            undo();
        }
        catch
        {
            _undo.Push(undo);
            throw;
        }
        finally
        {
            _isUndoing = false;
        }

        Changed?.Invoke(this, EventArgs.Empty);
        return true;
    }

    public void Revert()
    {
        if (_undo.Count == 0)
            return;

        try
        {
            _isUndoing = true;
            while (_undo.TryPeek(out Action? undo))
            {
                undo();
                _undo.Pop();
            }
        }
        finally
        {
            _isUndoing = false;
            Changed?.Invoke(this, EventArgs.Empty);
        }
    }

    public void MarkSaved()
    {
        if (_undo.Count == 0)
            return;

        _undo.Clear();
        Changed?.Invoke(this, EventArgs.Empty);
    }
}
