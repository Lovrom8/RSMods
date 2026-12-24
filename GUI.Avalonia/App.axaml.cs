using Avalonia;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using Microsoft.Extensions.DependencyInjection;
using RSMods.Core;
using RSMods.Core.Settings;
using RSMods.Core.Update;
using RSMods.Core.Util;
using RSMods.Services;
using RSMods.Util;
using RSMods.Data;
using RSMods.SetAndForget;
using RSMods.Twitch;
using RSMods.Twitch.EffectServer;
using RSMods.ViewModels;
using RSMods.Views;

namespace RSMods;

public sealed class App : Application
{
    private ServiceProvider? _services;

    public override void Initialize() => AvaloniaXamlLoader.Load(this);

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop)
        {
            var services = new ServiceCollection();
            services.AddSingleton<IAppEnvironment, AvaloniaAppEnvironment>();
            services.AddSingleton<IDialogService, AvaloniaDialogService>();
            services.AddSingleton<NavigationService>();
            services.AddSingleton<INavigationService>(sp => sp.GetRequiredService<NavigationService>());
            services.AddSingleton<StartupService>();
            // A first run doesn't know the game folder yet, and has no plugins switched on either.
            services.AddSingleton<IManifestService>(_ => new ManifestService(gameFolder: GenUtil.GetRSDirectory()));
            services.AddSingleton<IChoicesProvider, AvaloniaChoicesProvider>();
            services.AddSingleton<SettingsCoordinator>();
            services.AddSingleton<ChangeTracker>();
            services.AddSingleton<SettingsService>();
            services.AddSingleton<GameSettingsReceiver>();
            services.AddSingleton<AutoSaveService>();
            services.AddSingleton<ChangeSessionViewModel>();
            services.AddSingleton<SetupAppRunner>();
            services.AddSingleton<RocksmithSettingsService>();
            services.AddSingleton<AsioSettingsService>();
            services.AddSingleton<IssueReportService>();
            services.AddSingleton<BugReportLogCollector>();
            services.AddSingleton<SoundPackService>();
            services.AddSingleton<SongCatalogService>();
            services.AddSingleton<CachePsarcService>();
            services.AddSingleton<FrameRateCacheService>();
            services.AddSingleton<TuningService>();
            services.AddSingleton<ProfileToneService>();
            services.AddSingleton<IDriveInfoProvider, WmiDriveInfoProvider>();
            services.AddSingleton<FastLoadService>();
            services.AddSingleton<ProfileService>();
            services.AddSingleton<ProfileToneImportService>();
            services.AddSingleton<SettingsWarningPresenter>();
            services.AddSingleton<ThemeService>();
            services.AddSingleton(new HttpClient());
            services.AddSingleton<IGitHubReleaseService, GitHubReleaseService>();
            services.AddSingleton<TwitchOptions>();
            services.AddSingleton<ITwitchClock>(SystemTwitchClock.Instance);
            services.AddSingleton(provider =>
            {
                var store = new TwitchTokenStore(Constants.TwitchTokenPath);
                store.LoadOrImportLegacy(
                    Constants.SettingsPath,
                    provider.GetRequiredService<TwitchOptions>().ClientId);
                return store;
            });
            services.AddSingleton(_ => new TwitchRewardRepository(Constants.TwitchRewardsPath));
            services.AddSingleton<TwitchAuthService>();
            services.AddSingleton<TwitchApiClient>();
            services.AddSingleton<ITwitchEventSubClient>(provider => new TwitchEventSubClient(
                provider.GetRequiredService<TwitchApiClient>(),
                provider.GetRequiredService<TwitchOptions>(),
                clock: provider.GetRequiredService<ITwitchClock>()));
            services.AddSingleton(new RocksmithEffectServerOptions
            {
                RequestGameConnection = () => WinMsgUtil.SendMsgToRS("Reconnect to CC")
            });
            services.AddSingleton<RocksmithEffectServer>();
            services.AddSingleton<TwitchService>();
            services.AddSingleton<ModUpdateChecker>();
            services.AddSingleton<PluginDownloader>();
            services.AddSingleton<ModUpdatesViewModel>();
            services.AddSingleton<StatusViewModel>();
            // One Mod Settings list owns the key bind rows and saves; the v2 pages share it through ModCardSource.
            services.AddSingleton<ModSettingsViewModel>();
            services.AddSingleton<ModCardSource>();
            services.AddSingleton<ModsPageViewModel>();
            services.AddSingleton<LibraryPageViewModel>();
            services.AddSingleton<HotkeysPageViewModel>();
            services.AddSingleton<HomePageViewModel>();
            services.AddTransient<ColorsViewModel>();
            services.AddTransient<VSyncCacheViewModel>();
            services.AddTransient<RocksmithSettingsViewModel>();
            services.AddTransient<AsioSettingsViewModel>();
            services.AddTransient<ThemesViewModel>();
            services.AddTransient<ProfilesViewModel>();
            services.AddTransient<SoundPacksViewModel>();
            services.AddTransient<SetAndForgetViewModel>();
            services.AddSingleton<TwitchViewModel>();
            services.AddSingleton<PluginsPageViewModel>();
            services.AddTransient<MainWindowViewModel>();
            services.AddTransient<MainWindow>();

            _services = services.BuildServiceProvider();

            TryApplySavedAppearanceEarly();

            var window = _services.GetRequiredService<MainWindow>();
            desktop.MainWindow = window;
            _services.GetRequiredService<GameSettingsReceiver>().Attach(window);

            PluginFileReceiver.Attach(window, window.OpenPluginFile);
            if (PluginFileReceiver.PackageFrom(desktop.Args ?? []) is { } package)
                window.OpenPluginFile(package);

            desktop.Exit += (_, _) => _services.Dispose();
        }

        base.OnFrameworkInitializationCompleted();
    }

    /// <summary>
    /// When the Rocksmith folder is already known (returning users), loads settings
    /// and applies the saved appearance before the main window is shown, so there's no flash of the default theme.
    /// </summary>
    private void TryApplySavedAppearanceEarly()
    {
        if (string.IsNullOrEmpty(GenUtil.GetRSDirectory()))
            return;

        RsModsSettings.LoadSettingsFromINI(_services!.GetRequiredService<IManifestService>());
        _services!.GetRequiredService<ThemeService>().ApplyFromSettings();
    }
}
