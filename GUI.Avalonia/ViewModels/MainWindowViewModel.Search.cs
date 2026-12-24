#nullable enable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Styling;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core.Settings;
using RSMods.Core.Util;
using RSMods.Services;

namespace RSMods.ViewModels;

/// <summary>What the window does for the search: read and set the page's scroll, and land on a result.</summary>
internal interface ISearchViewport
{
    double PageScroll { get; }

    /// <summary>Scrolls the page shown next to <paramref name="offset"/>, once it has been laid out.</summary>
    void RestorePageScroll(double offset);

    /// <summary>Scrolls to the first of <paramref name="targets"/> the page shows and focuses it; with none, focuses the page's navigation item.</summary>
    Task LandAsync(IReadOnlyList<object> targets);

    void ClearLanding();
}

/// <summary>
/// The top bar: the global search over pages, mods, settings and hotkeys, and the theme switch. Choosing a result
/// goes to its page and focuses it; Escape (or clearing the box) goes back to the page and scroll position the
/// search started from.
/// </summary>
internal sealed partial class MainWindowViewModel
{
    private const int MaxSearchResults = 12;

    // Where the user was when the search began.
    private sealed record SearchOrigin(ObservableObject Page, string Section, double Scroll, ModListRow? ModSettingsRow);

    private SearchOrigin? _searchOrigin;
    private string? _clearedHotkeysFilter;
    private bool _searchNavigating;
    private bool _clearingSearch;
    private int _pickedResult = -1;

    public ISearchViewport? Viewport { get; set; }

    public ObservableCollection<SearchResultViewModel> SearchResults { get; } = [];

    [ObservableProperty]
    private string _searchText = string.Empty;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(ShowNoSearchResults))]
    private bool _isSearchOpen;

    public bool ShowNoSearchResults => IsSearchOpen && SearchResults.Count == 0;

    /// <summary>Escape has something to undo: text in the box, or a landing to return from.</summary>
    public bool CanEscapeSearch => _searchOrigin is not null || SearchText.Length > 0;

    public bool IsLightTheme => Application.Current?.ActualThemeVariant == ThemeVariant.Light;

    partial void OnCurrentPageChanged(ObservableObject value)
    {
        // Going somewhere on your own ends the search; there is nothing left to return to.
        if (!_searchNavigating)
            _searchOrigin = null;

        // A hidden mod a search result led to is listed only while the player looks at it.
        if (value != _mods)
            _mods.EndReveal();
    }

    partial void OnSearchTextChanged(string value)
    {
        if (_clearingSearch)
            return;

        if (value.Trim().Length == 0)
        {
            CloseResults();
            RestoreSearchOrigin();
            return;
        }

        _searchOrigin ??= new SearchOrigin(CurrentPage, ActiveSection, Viewport?.PageScroll ?? 0, _modSettings.SelectedRow);
        Fill(FindResults(value.Trim()));
        IsSearchOpen = true;
    }

    private void CloseResults()
    {
        IsSearchOpen = false;
        SearchResults.Clear();
        _pickedResult = -1;
        OnPropertyChanged(nameof(ShowNoSearchResults));
    }

    private void Fill(IReadOnlyList<SearchResultViewModel> results)
    {
        SearchResults.Clear();
        foreach (SearchResultViewModel result in results)
        {
            result.Choose = new AsyncRelayCommand(() => OpenSearchResultAsync(result));
            SearchResults.Add(result);
        }
        Pick(results.Count > 0 ? 0 : -1);
        OnPropertyChanged(nameof(ShowNoSearchResults));
    }

    private IReadOnlyList<SearchResultViewModel> FindResults(string query)
    {
        var found = new List<(int Rank, int Order, string Title, SearchResultViewModel Result)>();

        foreach (SearchPage page in SearchPage.All)
        {
            if (page.Target == NavigationTarget.Profiles && !CanShowProfiles)
                continue;
            int rank = SearchMatch.Rank(query, page.Title, page.Hint, page.Keywords);
            if (rank >= 0)
                found.Add((rank, 0, page.Title, new SearchResultViewModel("Page", page.Title, page.Hint, () => _navigation.NavigateToAsync(page.Target, page.Parameter), [])));
        }

        foreach (ModSearchHit hit in ModSearch.Find(_cards.Cards, query))
            found.Add((hit.Rank, hit.Kind == ModSearchKind.Mod ? 1 : hit.Kind == ModSearchKind.Setting ? 2 : 3, hit.Title, ResultFor(hit)));

        return found
            .OrderBy(f => f.Rank).ThenBy(f => f.Order).ThenBy(f => f.Title, StringComparer.CurrentCultureIgnoreCase)
            .Take(MaxSearchResults)
            .Select(f => f.Result)
            .ToList();
    }

    private SearchResultViewModel ResultFor(ModSearchHit hit)
    {
        if (hit.Kind == ModSearchKind.Hotkey)
        {
            var rows = _cards.ModSettings.KeybindsFor(hit.Entry!.Key);
            IReadOnlyList<object> keyTargets = hit.KeybindIndex < rows.Count ? [rows[hit.KeybindIndex]] : [];
            return new SearchResultViewModel("Hotkey", hit.Title, hit.Hint, OpenHotkeysAsync, keyTargets);
        }

        // The setting's own control when the page has one, else its card.
        IReadOnlyList<object> targets = hit.Field is not null ? [hit.Field, hit.Card]
            : hit.Entry is not null ? [hit.Entry, hit.Card]
            : [hit.Card];
        return new SearchResultViewModel(hit.Kind == ModSearchKind.Mod ? "Mod" : "Setting", hit.Title, hit.Hint, () => OpenModPageAsync(hit.Card), targets);
    }

    // A page's own filter would hide the result, so it is emptied (and put back when the search is escaped).
    private Task OpenHotkeysAsync()
    {
        if (_hotkeys.Query.Length > 0)
        {
            _clearedHotkeysFilter ??= _hotkeys.Query;
            _hotkeys.Query = string.Empty;
        }
        return _navigation.NavigateToAsync(NavigationTarget.Hotkeys);
    }

    private Task OpenModPageAsync(ModCard card)
    {
        switch (card.Placement.Page)
        {
            case ModPage.Mods:
                return _navigation.NavigateToAsync(NavigationTarget.Mods);
            case ModPage.Library:
                return _navigation.NavigateToAsync(NavigationTarget.Library);
            default:
                return ModCardViewModel.OpenPageAsync(card, _navigation);
        }
    }

    /// <summary>The Hotkeys page's "Mod is off" link: the mod's page, with its card outlined like a search result.</summary>
    private async void OpenModFromHotkeys(ModCard card)
    {
        try
        {
            await OpenModPageAsync(card);
            if (Viewport is not null)
                await Viewport.LandAsync([card]);
        }
        catch (Exception ex)
        {
            // async void: nothing awaits this, so a failure to open the page is reported here.
            CrashReporter.Report(ex, fatal: false);
        }
    }

    /// <summary>Coming back to the box shows the list again.</summary>
    public void ReopenSearchResults()
    {
        if (SearchResults.Count > 0)
            IsSearchOpen = true;
    }

    /// <summary>Down and up move the line Enter opens.</summary>
    public void MovePickedResult(int step)
    {
        if (SearchResults.Count > 0)
            Pick((_pickedResult + step + SearchResults.Count) % SearchResults.Count);
    }

    private void Pick(int index)
    {
        _pickedResult = index;
        for (int i = 0; i < SearchResults.Count; i++)
            SearchResults[i].IsPicked = i == index;
    }

    [RelayCommand]
    private Task OpenPickedResultAsync() =>
        _pickedResult >= 0 && _pickedResult < SearchResults.Count ? OpenSearchResultAsync(SearchResults[_pickedResult]) : Task.CompletedTask;

    private async Task OpenSearchResultAsync(SearchResultViewModel result)
    {
        IsSearchOpen = false;
        _searchNavigating = true;
        try
        {
            await result.Open();
        }
        finally
        {
            _searchNavigating = false;
        }

        if (Viewport is not null)
            await Viewport.LandAsync(result.Targets);
    }

    /// <summary>Closes the list, empties the box and returns to the page and scroll position the search began at.</summary>
    public void EscapeSearch()
    {
        _clearingSearch = true;
        try
        {
            SearchText = string.Empty;
        }
        finally
        {
            _clearingSearch = false;
        }

        CloseResults();
        RestoreSearchOrigin();
    }

    private void RestoreSearchOrigin()
    {
        SearchOrigin? origin = _searchOrigin;
        _searchOrigin = null;
        if (origin is null)
            return;

        _searchNavigating = true;
        try
        {
            if (CurrentPage != origin.Page || ActiveSection != origin.Section)
                ShowPage(origin.Page, origin.Section);
            if (origin.ModSettingsRow is not null && origin.Page == _modSettings)
                _modSettings.SelectedRow = origin.ModSettingsRow;
            if (_clearedHotkeysFilter is not null)
                _hotkeys.Query = _clearedHotkeysFilter;
        }
        finally
        {
            _searchNavigating = false;
            _clearedHotkeysFilter = null;
        }

        _mods.EndReveal();
        Viewport?.ClearLanding();
        Viewport?.RestorePageScroll(origin.Scroll);
    }

    [RelayCommand]
    private static void OpenLink(string url) => Process.Start(new ProcessStartInfo(url) { UseShellExecute = true });

    // A new GitHub issue with a template to fill in and this machine's setup below it; nothing is posted until the user
    // submits it on GitHub.
    [RelayCommand]
    private async Task ReportIssueAsync()
    {
        IReadOnlyList<InstalledPlugin> plugins = IssueReportService.EnabledPlugins();
        if (plugins.Count > 0 && !await HappensWithoutPluginsAsync(plugins))
        {
            await ShowPluginsAsync();
            return;
        }

        OpenLink(_issueReport.Url());
    }

    // A plugin's problems belong to its author, so the player rules the plugins out before reporting to RSMods.
    private Task<bool> HappensWithoutPluginsAsync(IReadOnlyList<InstalledPlugin> plugins)
    {
        string names = string.Join(", ", plugins.Select(plugin => plugin.Id));
        return _dialogs.ShowChoiceAsync(
            $"Switched on: {names}. Plugins are made by the community, and the RSMods team can't fix them.\n\n"
            + "Switch them off on the Plugins page, restart Rocksmith and see whether the problem is still there. If it's gone, "
            + "report it to the plugin's author. \"Get help\" beside the plugin opens their page.\n\n"
            + "Does the problem happen without plugins too?",
            "Report an issue",
            positiveText: "Yes, report it",
            negativeText: "Show my plugins");
    }

    [RelayCommand]
    private async Task CollectLogsAsync()
    {
        if (string.IsNullOrWhiteSpace(_status.RocksmithFolder))
        {
            await _dialogs.ShowErrorAsync("Choose the Rocksmith game folder before collecting logs.", "Collect logs");
            return;
        }

        string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
        string? startPath = Directory.Exists(desktop) ? desktop : null;
        string fileName = $"RSMods-logs-{DateTime.Now.ToString("yyyyMMdd-HHmmss", CultureInfo.InvariantCulture)}.zip";
        string? zipPath = await _dialogs.PickSaveFileAsync("Save bug report logs", fileName, "ZIP archive", "*.zip", startPath);
        if (string.IsNullOrWhiteSpace(zipPath))
            return;
        if (!zipPath.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
            zipPath += ".zip";

        BugReportLogCollectionResult result;
        try
        {
            string[] profileNames;
            bool profileNamesUnavailable;
            try
            {
                profileNames = _profileService.GetAvailableProfiles().Keys.ToArray();
                profileNamesUnavailable = false;
            }
            catch
            {
                profileNames = [];
                profileNamesUnavailable = true;
            }

            var request = new BugReportLogCollectionRequest(
                _status.RocksmithFolder,
                zipPath,
                AppVersion.Display,
                Environment.MachineName,
                profileNames,
                CrashReporter.ExistingLogPath,
                ProfileNamesUnavailable: profileNamesUnavailable);
            result = await Task.Run(() => _logCollector.Collect(request));
        }
        catch (Exception ex)
        {
            await _dialogs.ShowErrorAsync($"Could not collect logs: {ex.Message}", "Collect logs");
            return;
        }

        string successMessage = $"Saved to:\n{result.ZipPath}\n\n{result.RedactionSummary}";
        if (result.NotesIncluded)
            successMessage += "\n\nSee collector-notes.txt in the archive for files that could not be read or were missing.";
        if (!await _dialogs.ShowInfoWithActionAsync(successMessage, "Logs collected", "Open folder"))
            return;

        try
        {
            OpenFolder(Path.GetDirectoryName(result.ZipPath) ?? result.ZipPath);
        }
        catch (Exception ex)
        {
            await _dialogs.ShowErrorAsync($"Could not open the folder: {ex.Message}", "Open folder");
        }
    }

    private static void OpenFolder(string path) =>
        Process.Start(new ProcessStartInfo(path) { UseShellExecute = true });

    // The Appearance page keeps the saved variant and writes it, so the switch goes through it.
    [RelayCommand]
    private async Task ToggleThemeAsync()
    {
        await _themes.InitializeAsync();
        _themes.SelectedThemeVariant = IsLightTheme ? "Dark" : "Light";
    }
}
