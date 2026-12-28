#nullable enable
using RSMods.Data;
using RSMods.Util;

namespace RSMods.Core.Tests;

/// <summary>Startup's choice between the saved game folder, a new search and asking the player.</summary>
[Collection(ConstantsCollection.Name)]
public sealed class ResolveRocksmithFolderTests : IDisposable
{
    private readonly TemporaryDirectory _game = new();
    private readonly FakeApp _app = new();
    private readonly string? _previousFolder = Constants.RSFolder;
    private readonly string? _previousSavePath = Constants.SavePath;

    public ResolveRocksmithFolderTests()
    {
        _game.AddGame();
        File.WriteAllText(_game.File("cache.psarc"), string.Empty);
    }

    public void Dispose()
    {
        File.Delete(Constants.SettingsPath);
        Constants.RSFolder = _previousFolder;
        Constants.SavePath = _previousSavePath;
        _game.Dispose();
    }

    [Fact]
    public async Task AValidSavedFolderIsUsedWithoutSearching()
    {
        SaveFolder(_game.Path);

        string folder = await RSLocationResolver.ResolveRSFolderAsync(_app, _app, () => throw new InvalidOperationException("searched"));

        Assert.Equal(GenUtil.NormalizePath(_game.Path), folder);
    }

    [Fact]
    public async Task AMovedGameIsFoundWithoutAsking()
    {
        SaveFolder(_game.File("moved away"));

        string folder = await RSLocationResolver.ResolveRSFolderAsync(_app, _app, () => _game.Path);

        Assert.Equal(GenUtil.NormalizePath(_game.Path), folder);
        Assert.Equal(folder, Constants.RSFolder);
        Assert.Equal(0, _app.FoldersAsked);
    }

    [Fact]
    public async Task ThePlayerIsAskedWhenTheSearchFindsNothing()
    {
        SaveFolder(_game.File("moved away"));

        string folder = await RSLocationResolver.ResolveRSFolderAsync(_app, _app, () => string.Empty);

        Assert.Equal(string.Empty, folder);
        Assert.Equal(1, _app.FoldersAsked);
        Assert.True(_app.ShutdownRequested);
    }

    [WindowsFact]
    public async Task AMissingDriveAsksInsteadOfSwitchingInstalls()
    {
        SaveFolder(Path.Combine(MissingDrive(), "Rocksmith2014"));

        await RSLocationResolver.ResolveRSFolderAsync(_app, _app, () => throw new InvalidOperationException("searched"));

        Assert.Equal(1, _app.FoldersAsked);
    }

    // Outside startup, a saved folder stays in use even when the game can't be seen in it for a moment.
    [Fact]
    public void ARunningAppKeepsItsSavedFolder()
    {
        string saved = _game.File("moved away");
        SaveFolder(saved);

        Assert.Equal(saved, GenUtil.GetRSDirectory());
    }

    private static string MissingDrive() =>
        "ZYXWVUTSRQPONMLKJIHGFED".Select(letter => $@"{letter}:\").First(drive => !Directory.Exists(drive));

    // As a new launch sees it: only the settings file knows the folder.
    private static void SaveFolder(string folder)
    {
        Constants.RSFolder = folder;
        Constants.SavePath = string.Empty;
        Constants.SaveBaseSettings();
        Constants.RSFolder = null;
    }

    // A player who cancels every folder picker.
    private sealed class FakeApp : IDialogService, IAppEnvironment
    {
        public int FoldersAsked { get; private set; }
        public bool ShutdownRequested { get; private set; }

        public void RequestShutdown() => ShutdownRequested = true;
        public void RequestRestart() => throw new NotSupportedException();

        public Task<string?> PickFolderAsync(string title, string? startPath = null)
        {
            FoldersAsked++;
            return Task.FromResult<string?>(null);
        }

        public Task ShowErrorAsync(string message, string title = "Error") => Task.CompletedTask;
        public Task ShowInfoAsync(string message, string title = "") => Task.CompletedTask;
        public Task<bool> ShowInfoWithActionAsync(string message, string title, string actionText) => throw new NotSupportedException();
        public Task<bool> ShowConfirmAsync(string message, string title = "") => throw new NotSupportedException();
        public Task<bool> ShowChoiceAsync(string message, string title, string positiveText, string negativeText) => throw new NotSupportedException();
        public Task<IReadOnlyList<string>> PickFilesAsync(string title, string typeName, IReadOnlyList<string> patterns, bool allowMultiple) => throw new NotSupportedException();
        public Task<string?> PickSaveFileAsync(string title, string suggestedFileName, string typeName, string pattern, string? startPath = null) => throw new NotSupportedException();
    }
}
