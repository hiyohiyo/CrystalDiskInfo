#pragma once

#include "MainWindow.g.h"

#include "CdiCore.h"

namespace winrt::DiskInfoWinUI::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow() = default;

        void InitializeComponent();

        void OnSaveText(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCopy(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnExit(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnRefresh(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnRescan(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnOptionChanged(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSearchOptionChanged(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAtaPassThroughChanged(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCsmiChanged(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnRaidOptionChanged(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnThemeChanged(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnDiskManagement(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnDeviceManager(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnHelpWeb(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAboutSmart(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAbout(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        struct InfoField
        {
            Microsoft::UI::Xaml::Controls::TextBlock label{ nullptr };
            Microsoft::UI::Xaml::Controls::TextBlock value{ nullptr };
        };

        struct DiskTile
        {
            Microsoft::UI::Xaml::Shapes::Ellipse dot;
            Microsoft::UI::Xaml::Controls::TextBlock status, temperature;
        };

        struct Settings
        {
            std::wstring language;
            int theme = 0;
            bool fahrenheit = false;
            int rawValues = 0;
            bool hideSerialNumber = false;
            bool smartEnglish = false;
            int autoRefresh = 10;
            bool advancedDiskSearch = false;
            bool hideNoSmartDisk = true;
            bool hideRaidVolume = true;
            bool ataPassThroughSmart = true;
            int csmiType = 1;
        };

        HWND WindowHandle() const;
        void LoadSettings();
        void SaveSettings() const;
        void BuildInfoFields();
        void InitLanguageMenu();
        void BuildAutoRefreshMenu();
        void BuildUsbMenu();
        void WriteUsbFlag(size_t index);
        void SetUsbFlags(bool on);
        void ApplyLanguage();
        void ApplyTheme();
        void SyncMenus();
        void RestartTimer();
        winrt::fire_and_forget Rescan();
        winrt::fire_and_forget Refresh();
        winrt::fire_and_forget MeasurePowerOnUnit();
        void UpdateDiskList();
        void UpdateDetails();
        void SelectDisk(int index);
        void SetBusy(bool busy, std::wstring const& status);
        void SaveTextFile();
        winrt::fire_and_forget ExportReport(std::wstring path);
        winrt::fire_and_forget UpdateVolumeTooltip();
        winrt::fire_and_forget ShowMessage(std::wstring text);
        std::wstring Menu(wchar_t const* key, wchar_t const* fallback) const;
        cdi::ViewOptions ViewOptions() const;
        Microsoft::UI::Xaml::Controls::Grid MakeAttributeRow(cdi::AttributeRow const& row, bool header);

        Settings m_settings;
        std::shared_ptr<cdi::Engine> m_engine;
        cdi::Language m_lang;
        std::wstring m_ini;
        std::wstring m_langDir;
        Microsoft::UI::Dispatching::DispatcherQueue m_dispatcher{ nullptr };
        Microsoft::UI::Dispatching::DispatcherQueueTimer m_timer{ nullptr };
        Microsoft::UI::Dispatching::DispatcherQueueTimer m_unitTimer{ nullptr };
        InfoField m_firmware, m_serial, m_interface, m_transfer, m_driveLetter;
        InfoField m_field1, m_field2, m_field3, m_powerOnCount, m_powerOnHours;
        InfoField m_standard, m_features;
        std::vector<Microsoft::UI::Xaml::Controls::ToggleMenuFlyoutItem> m_usbItems;
        Microsoft::UI::Xaml::Controls::MenuFlyoutItem m_usbEnableAll{ nullptr };
        Microsoft::UI::Xaml::Controls::MenuFlyoutItem m_usbDisableAll{ nullptr };
        std::vector<DiskTile> m_tiles;
        std::vector<cdi::DiskSummary> m_summaries;
        cdi::DiskDetails m_details;
        std::wstring m_headerLanguage;
        uint64_t m_volumeRequest = 0;
        bool m_viewDirty = false;
        bool m_measurePending = false;
        int m_selected = 0;
        bool m_closed = false;
        bool m_busy = false;
        bool m_admin = false;
    };
}

namespace winrt::DiskInfoWinUI::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
