using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Linq;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Threading;
using Avalonia.VisualTree;
using RSMods.Core.Settings;
using RSMods.Services;
using RSMods.ViewModels;

namespace RSMods.Views;

internal sealed partial class MainWindow : Window, ISearchViewport
{
    private readonly MainWindowViewModel _viewModel;
    private readonly List<Control> _landed = [];
    private readonly DispatcherTimer _landingTimer = new() { Interval = TimeSpan.FromSeconds(4) };
    private bool _closeConfirmed;
    private bool _confirmingClose;

    // Koko's pick: this many clicks on the logo, each within the gap of the one before, swap it in or out.
    private const int LogoClicksToSwap = 5;
    private static readonly TimeSpan LogoClickGap = TimeSpan.FromSeconds(1);
    private int _logoClicks;
    private DateTime _lastLogoClick;

    public MainWindow(MainWindowViewModel viewModel)
    {
        InitializeComponent();
        MinWidth = WindowLimits.MinWidth;
        MinHeight = WindowLimits.MinHeight;
        _viewModel = viewModel;
        DataContext = viewModel;
        ShowCurrentPage();
        viewModel.PropertyChanged += OnPageChanged;
        Closed += (_, _) =>
        {
            viewModel.PropertyChanged -= OnPageChanged;
        };
        viewModel.Viewport = this;

        _landingTimer.Tick += (_, _) => ClearLanding();
        AddHandler(PointerPressedEvent, OnPointerPressedAnywhere, RoutingStrategies.Tunnel);
        AddHandler(ScrollViewer.ScrollChangedEvent, OnActivePageScrollChanged, RoutingStrategies.Bubble, true);
        AddHandler(PointerWheelChangedEvent, OnPointerWheelChanged, RoutingStrategies.Bubble, true);
        SearchBox.AddHandler(KeyDownEvent, OnSearchKeyDown, RoutingStrategies.Tunnel);
        SearchBox.GotFocus += (_, _) => _viewModel.ReopenSearchResults();
        Activated += OnActivated;
    }

    private ContentControl PageHost => ModsHost.IsVisible ? ModsHost : OtherPages;

    private void OnPageChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(MainWindowViewModel.CurrentPage))
            ShowCurrentPage();
    }

    private void ShowCurrentPage()
    {
        BackToTopButton.IsVisible = false;

        // Keep the editors attached so a return visit skips template and binding setup.
        if (_viewModel.CurrentPage is ModsPageViewModel mods)
        {
            OtherPages.Content = null;
            OtherPages.IsVisible = false;
            ModsHost.Content ??= new V2.ModsPageView { DataContext = mods };
            ModsHost.IsVisible = true;
            return;
        }

        ModsHost.IsVisible = false;
        OtherPages.Content = _viewModel.CurrentPage;
        OtherPages.IsVisible = true;
    }

    // Counts presses rather than taps: Avalonia reports every second quick click as a double tap instead.
    private void OnLogoPressed(object? sender, PointerPressedEventArgs e)
    {
        if (!e.GetCurrentPoint(this).Properties.IsLeftButtonPressed)
            return;

        DateTime now = DateTime.UtcNow;
        bool continuesRun = now - _lastLogoClick <= LogoClickGap;
        _logoClicks = continuesRun ? _logoClicks + 1 : 1;
        _lastLogoClick = now;
        if (_logoClicks < LogoClicksToSwap)
            return;

        _logoClicks = 0;
        _viewModel.Appearance.KokoIcon = !_viewModel.Appearance.KokoIcon;
    }

    /// <summary>Installs a plugin package the player opened in Explorer.</summary>
    public async void OpenPluginFile(string path)
    {
        try
        {
            await _viewModel.OpenPluginFileAsync(path);
        }
        catch (Exception ex)
        {
            // async void: nothing awaits this, so an error is reported here.
            CrashReporter.Report(ex, fatal: false);
        }
    }

    // Coming back from the game may bring its first save or profile with it.
    private async void OnActivated(object? sender, EventArgs e)
    {
        try
        {
            await _viewModel.RecheckSaveFolderAsync();
        }
        catch (Exception ex)
        {
            // async void: nothing awaits this, so an error is reported here.
            CrashReporter.Report(ex, fatal: false);
        }
    }

    // Ctrl+F finds; Escape leaves the search for where it began. A control that uses Escape itself (a drop-down, a key
    // being captured) has handled it by now.
    protected override void OnKeyDown(KeyEventArgs e)
    {
        base.OnKeyDown(e);
        if (e.Handled)
            return;

        if (e.Key == Key.F && e.KeyModifiers == KeyModifiers.Control && SearchBox.IsEnabled)
        {
            SearchBox.Focus(NavigationMethod.Tab);
            SearchBox.SelectAll();
            e.Handled = true;
        }
        else if (e.Key == Key.Escape && _viewModel.CanEscapeSearch)
        {
            _viewModel.EscapeSearch();
            e.Handled = true;
        }
    }

    private void OnSearchKeyDown(object? sender, KeyEventArgs e)
    {
        switch (e.Key)
        {
            case Key.Down:
                _viewModel.MovePickedResult(1);
                e.Handled = true;
                break;
            case Key.Up:
                _viewModel.MovePickedResult(-1);
                e.Handled = true;
                break;
            case Key.Enter:
                _viewModel.OpenPickedResultCommand.Execute(null);
                e.Handled = true;
                break;
        }
    }

    // A click anywhere but the box and its list closes the list.
    private void OnPointerPressedAnywhere(object? sender, PointerPressedEventArgs e)
    {
        if (!_viewModel.IsSearchOpen)
            return;
        if (e.Source is Visual source && source.GetSelfAndVisualAncestors().Any(v => v == SearchBox || v == SearchResultsPanel))
            return;

        _viewModel.IsSearchOpen = false;
    }

    private ScrollViewer? PageScrollViewer
    {
        get
        {
            List<ScrollViewer> scrolls = PageHost.GetVisualDescendants().OfType<ScrollViewer>().ToList();
            return scrolls.Where(scroll => scroll.Offset.Y > 0)
                .OrderByDescending(scroll => scroll.Offset.Y)
                .FirstOrDefault()
                ?? scrolls.OrderByDescending(scroll => scroll.Extent.Height - scroll.Viewport.Height)
                    .FirstOrDefault();
        }
    }

    private void OnActivePageScrollChanged(object? sender, ScrollChangedEventArgs e)
    {
        if (sender is ScrollViewer scroll && scroll.Offset.Y > 120)
            BackToTopButton.IsVisible = true;
    }

    private void OnPointerWheelChanged(object? sender, PointerWheelEventArgs e)
    {
        if (!PageHost.GetVisualDescendants().OfType<ScrollViewer>().Any())
            return;

        Dispatcher.UIThread.Post(() => BackToTopButton.IsVisible = true, DispatcherPriority.Background);
    }

    private void OnBackToTop(object? sender, RoutedEventArgs e)
    {
        foreach (ScrollViewer scroll in PageHost.GetVisualDescendants().OfType<ScrollViewer>())
            scroll.Offset = new Vector(scroll.Offset.X, 0);
        BackToTopButton.IsVisible = false;
    }

    public double PageScroll => PageScrollViewer?.Offset.Y ?? 0;

    public void RestorePageScroll(double offset) =>
        Dispatcher.UIThread.Post(() =>
        {
            if (PageScrollViewer is not { } scroll)
                return;
            scroll.UpdateLayout();
            scroll.Offset = new Vector(scroll.Offset.X, offset);
        }, DispatcherPriority.Loaded);

    public async Task LandAsync(IReadOnlyList<object> targets)
    {
        ClearLanding();

        // The page is built on the next layout pass.
        await Dispatcher.UIThread.InvokeAsync(() => { }, DispatcherPriority.Loaded);

        if (targets.OfType<ModCard>().FirstOrDefault() is { } card)
            PageHost.GetVisualDescendants().OfType<V2.ModsPageView>().FirstOrDefault()?.Reveal(card);

        var found = targets
            .Select(t => (Target: t, Control: PageHost.GetVisualDescendants().OfType<Control>().FirstOrDefault(c => IsTarget(c, t))))
            .Where(f => f.Control is not null)
            .ToList();

        if (found.Count == 0)
        {
            // A page, or a setting its page doesn't show as a control of its own: its navigation item takes the focus.
            this.GetVisualDescendants().OfType<Button>().FirstOrDefault(b => b.Classes.Contains("nav") && b.Classes.Contains("active"))
                ?.Focus(NavigationMethod.Tab);
            return;
        }

        Mark(found[0].Control!, found[0].Target);

        // A control of a mod that is off can't take focus; its card's first control does.
        foreach (var (_, control) in found)
        {
            InputElement? focusable = control!.GetVisualDescendants().OfType<InputElement>()
                .FirstOrDefault(e => e.Focusable && e.IsTabStop && e.IsEffectivelyEnabled && e.IsEffectivelyVisible);
            if (focusable is not null)
            {
                focusable.Focus(NavigationMethod.Tab);
                break;
            }
        }

        Center(found[0].Control!);
    }

    // A row that shows one of several settings of its view model names that setting in its Tag.
    private static bool IsTarget(Control control, object target) =>
        control.DataContext == target || control.Tag == target || (target, control.DataContext) switch
        {
            (ModCard card, ModCardViewModel vm) => vm.Card == card,
            (ModCardEntry entry, ModEntryRowViewModel row) => row.Entry == entry,
            (KeybindRowViewModel key, HotkeyRowViewModel row) => row.Key == key,
            (SettingFieldViewModel field, FastProfileCardViewModel card) => card.Field == field,
            _ => false,
        };

    // A mod's card is outlined; a setting or a key gets a wash behind its row.
    private void Mark(Control found, object target)
    {
        Control marked = target is ModCard
            ? found.GetVisualDescendants().OfType<Border>().FirstOrDefault(b => b.Classes.Contains("modcard")) ?? found
            : found;
        marked.Classes.Add("landing");
        _landed.Add(marked);
        _landingTimer.Stop();
        _landingTimer.Start();
    }

    private static void Center(Control target)
    {
        if (target.FindAncestorOfType<ScrollViewer>() is not { Content: Visual content } scroll)
            return;

        scroll.UpdateLayout();
        if (target.TranslatePoint(default, content) is not { } top)
            return;

        // A card taller than the window starts at the top edge; anything else sits in the middle.
        double y = target.Bounds.Height > scroll.Viewport.Height ? top.Y - 16 : top.Y - ((scroll.Viewport.Height - target.Bounds.Height) / 2);
        scroll.Offset = new Vector(scroll.Offset.X, Math.Clamp(y, 0, Math.Max(0, scroll.Extent.Height - scroll.Viewport.Height)));
    }

    public void ClearLanding()
    {
        _landingTimer.Stop();
        foreach (Control control in _landed)
            control.Classes.Remove("landing");
        _landed.Clear();
    }

    /// <summary>
    /// Settings save a moment after each change, and some jobs write game files for minutes; hold the close until
    /// the last change is on disk (or the user chooses to lose it) and nothing is left half-written.
    /// </summary>
    protected override async void OnClosing(WindowClosingEventArgs e)
    {
        base.OnClosing(e);
        if (e.Cancel || _closeConfirmed || !_viewModel.HasWorkBeforeClose)
            return;

        e.Cancel = true;
        if (_confirmingClose)
            return; // Already asking; a second close request waits for that answer

        _confirmingClose = true;
        try
        {
            if (!await _viewModel.ConfirmCloseAsync())
                return;
        }
        catch (Exception ex)
        {
            // Shown, then the window closes anyway: a check that keeps failing must not trap the user.
            CrashReporter.Report(ex, fatal: false);
        }
        finally
        {
            _confirmingClose = false;
        }

        _closeConfirmed = true;
        Close();
    }

    protected override async void OnOpened(EventArgs e)
    {
        base.OnOpened(e);
        // A size the system restored below the minimum is raised to it.
        if (WindowState == WindowState.Normal)
        {
            Width = WindowLimits.ClampWidth(Width);
            Height = WindowLimits.ClampHeight(Height);
        }

        // Run startup resolution once the window exists so its dialogs have an owner.
        try
        {
            await _viewModel.InitializeAsync();
        }
        catch (Exception ex)
        {
            // E.g. a settings file that can't be written; the pages stay locked, but the user learns why.
            CrashReporter.Report(ex, fatal: false);
        }
    }
}
