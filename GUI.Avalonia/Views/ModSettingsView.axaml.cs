using System.ComponentModel;
using Avalonia.Controls;
using RSMods.ViewModels;

namespace RSMods.Views;

internal sealed partial class ModSettingsView : UserControl
{
    private ModSettingsViewModel? _viewModel;

    public ModSettingsView()
    {
        InitializeComponent();
    }

    protected override void OnDataContextChanged(System.EventArgs e)
    {
        base.OnDataContextChanged(e);

        if (_viewModel is not null)
            _viewModel.PropertyChanged -= OnViewModelPropertyChanged;

        _viewModel = DataContext as ModSettingsViewModel;

        if (_viewModel is not null)
        {
            _viewModel.PropertyChanged += OnViewModelPropertyChanged;
            UpdateModListLayout();
        }
    }

    // A newly picked mod starts at the top of its pane, not wherever the last one was scrolled to.
    private void OnViewModelPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(ModSettingsViewModel.SelectedMod))
            DetailScroller.ScrollToHome();
        else if (e.PropertyName == nameof(ModSettingsViewModel.ShowModList))
            UpdateModListLayout();
    }

    private void UpdateModListLayout()
    {
        if (_viewModel is null)
            return;

        ModListPane.IsVisible = _viewModel.ShowModList;
        SettingsLayout.ColumnDefinitions[0].Width = _viewModel.ShowModList ? new GridLength(300) : new GridLength(0);
        SettingsLayout.ColumnSpacing = _viewModel.ShowModList ? 18 : 0;
    }
}
