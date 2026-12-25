#include "pch.h"
#include <algorithm>
#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include <microsoft.ui.xaml.window.h>

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using namespace Microsoft::UI::Xaml::Media;

namespace
{
    constexpr wchar_t kSep = 0x5C;
    constexpr wchar_t kVersion[] = L"CrystalDiskInfo 9.9.5";
    constexpr int kAutoRefreshMinutes[] = { 0, 1, 3, 5, 10, 30, 60, 120, 180, 360, 720, 1440 };

    std::wstring StripAccel(std::wstring const& text)
    {
        std::wstring out;
        for (size_t i = 0; i < text.size(); i++)
        {
            if (text[i] == L'&')
            {
                if (i + 1 < text.size() && text[i + 1] == L'&')
                {
                    out += L'&';
                    i++;
                }
                continue;
            }
            out += text[i];
        }
        return out;
    }

    std::wstring ModuleDir()
    {
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        if (auto sep = wcsrchr(path, kSep))
        {
            *sep = 0;
        }
        return path;
    }

    std::wstring ProductEdition()
    {
#if defined(_M_ARM64)
        return L"ARM64";
#elif defined(_M_X64)
        return L"x64";
#else
        return L"x86";
#endif
    }

    Windows::UI::Color StatusColor(cdi::Status status)
    {
        switch (status)
        {
        case cdi::Status::Good: return { 255, 0, 120, 215 };
        case cdi::Status::Caution: return { 255, 240, 190, 20 };
        case cdi::Status::Bad: return { 255, 215, 40, 40 };
        default: return { 255, 128, 128, 128 };
        }
    }

    Brush StatusBrush(cdi::Status status)
    {
        return SolidColorBrush(StatusColor(status));
    }

    Brush StatusForeground(cdi::Status status)
    {
        return SolidColorBrush(status == cdi::Status::Caution ? Windows::UI::Color{ 255, 0, 0, 0 } : Windows::UI::Color{ 255, 255, 255, 255 });
    }

    void SetToolTip(DependencyObject const& element, std::wstring const& text)
    {
        ToolTipService::SetToolTip(element, text.empty() ? nullptr : box_value(hstring(text)));
    }

    bool ReadBool(wchar_t const* key, bool fallback, std::wstring const& ini)
    {
        return GetPrivateProfileIntW(L"Setting", key, fallback ? 1 : 0, ini.c_str()) != 0;
    }

    void WriteInt(wchar_t const* key, int value, std::wstring const& ini)
    {
        WritePrivateProfileStringW(L"Setting", key, std::to_wstring(value).c_str(), ini.c_str());
    }
}

namespace winrt::DiskInfoWinUI::implementation
{
    void MainWindow::InitializeComponent()
    {
        MainWindowT::InitializeComponent();

        m_dispatcher = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        m_engine = std::make_shared<cdi::Engine>();
        m_admin = IsUserAnAdmin() != FALSE;
        m_ini = ModuleDir() + kSep + L"DiskInfoWinUI.ini";
        m_langDir = ModuleDir() + kSep + L"CdiResource" + kSep + L"language" + kSep;
        LoadSettings();
        m_lang.Load(m_langDir, m_settings.language.empty() ? L"English" : m_settings.language);

        std::wstring title = std::wstring(kVersion) + L" " + ProductEdition();
        if (m_admin)
        {
            title += L" [Admin]";
        }
        Title(hstring(title));

        UINT dpi = GetDpiForWindow(WindowHandle());
        AppWindow().Resize({ MulDiv(800, dpi, 96), MulDiv(820, dpi, 96) });

        BuildInfoFields();
        InitLanguageMenu();
        BuildAutoRefreshMenu();
        BuildUsbMenu();
        ApplyLanguage();
        ApplyTheme();
        SyncMenus();

        m_timer = m_dispatcher.CreateTimer();
        m_timer.Tick([weak = get_weak()](auto&&, auto&&)
        {
            if (auto self = weak.get())
            {
                self->Refresh();
            }
        });
        RestartTimer();

        m_unitTimer = m_dispatcher.CreateTimer();
        m_unitTimer.IsRepeating(false);
        m_unitTimer.Interval(std::chrono::milliseconds(130000));
        m_unitTimer.Tick([weak = get_weak()](auto&&, auto&&)
        {
            if (auto self = weak.get())
            {
                self->MeasurePowerOnUnit();
            }
        });

        Closed([this](auto&&, auto&&)
        {
            m_closed = true;
            if (m_timer)
            {
                m_timer.Stop();
            }
            m_unitTimer.Stop();
            SaveSettings();
        });

        Rescan();
    }

    HWND MainWindow::WindowHandle() const
    {
        HWND hwnd{};
        this->try_as<::IWindowNative>()->get_WindowHandle(&hwnd);
        return hwnd;
    }

    void MainWindow::LoadSettings()
    {
        wchar_t buffer[256]{};
        GetPrivateProfileStringW(L"Setting", L"Language", L"", buffer, 256, m_ini.c_str());
        m_settings.language = buffer;
        m_settings.theme = GetPrivateProfileIntW(L"Setting", L"Theme", 0, m_ini.c_str());
        m_settings.fahrenheit = ReadBool(L"Temperature", false, m_ini);
        m_settings.rawValues = GetPrivateProfileIntW(L"Setting", L"RawValues", 0, m_ini.c_str());
        m_settings.hideSerialNumber = ReadBool(L"HideSerialNumber", false, m_ini);
        m_settings.smartEnglish = ReadBool(L"SmartEnglish", false, m_ini);
        m_settings.autoRefresh = GetPrivateProfileIntW(L"Setting", L"AutoRefresh", 10, m_ini.c_str());
        m_settings.advancedDiskSearch = ReadBool(L"AdvancedDiskSearch", false, m_ini);
        m_settings.hideNoSmartDisk = ReadBool(L"HideNoSmartDisk", true, m_ini);
        m_settings.hideRaidVolume = ReadBool(L"HideRAIDVolume", true, m_ini);
        m_settings.ataPassThroughSmart = ReadBool(L"AtaPassThroughSmart", true, m_ini);
        if (GetPrivateProfileIntW(L"Workaround", L"ExecFailed", 0, m_ini.c_str()))
        {
            m_settings.ataPassThroughSmart = false;
        }
        m_settings.csmiType = GetPrivateProfileIntW(L"Setting", L"CsmiType", 1, m_ini.c_str());
        if (m_settings.theme < 0 || m_settings.theme > 2)
        {
            m_settings.theme = 0;
        }
        if (m_settings.rawValues < 0 || m_settings.rawValues > 3)
        {
            m_settings.rawValues = 0;
        }
        if (m_settings.autoRefresh < 0)
        {
            m_settings.autoRefresh = 0;
        }
    }

    void MainWindow::SaveSettings() const
    {
        // A UTF-16 file makes the profile APIs keep non-ANSI values.
        HANDLE file = CreateFileW(m_ini.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE)
        {
            WORD bom = 0xFEFF;
            DWORD written = 0;
            WriteFile(file, &bom, sizeof(bom), &written, nullptr);
            CloseHandle(file);
        }
        WritePrivateProfileStringW(L"Setting", L"Language", m_lang.Name().c_str(), m_ini.c_str());
        WriteInt(L"Theme", m_settings.theme, m_ini);
        WriteInt(L"Temperature", m_settings.fahrenheit, m_ini);
        WriteInt(L"RawValues", m_settings.rawValues, m_ini);
        WriteInt(L"HideSerialNumber", m_settings.hideSerialNumber, m_ini);
        WriteInt(L"SmartEnglish", m_settings.smartEnglish, m_ini);
        WriteInt(L"AutoRefresh", m_settings.autoRefresh, m_ini);
        WriteInt(L"AdvancedDiskSearch", m_settings.advancedDiskSearch, m_ini);
        WriteInt(L"HideNoSmartDisk", m_settings.hideNoSmartDisk, m_ini);
        WriteInt(L"HideRAIDVolume", m_settings.hideRaidVolume, m_ini);
        WriteInt(L"AtaPassThroughSmart", m_settings.ataPassThroughSmart, m_ini);
        WriteInt(L"CsmiType", m_settings.csmiType, m_ini);
    }

    void MainWindow::BuildInfoFields()
    {
        auto add = [](Grid const& grid, InfoField& field)
        {
            if (grid.ColumnDefinitions().Size() == 0)
            {
                ColumnDefinition labels;
                labels.Width(GridLengthHelper::Auto());
                ColumnDefinition values;
                values.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
                grid.ColumnDefinitions().Append(labels);
                grid.ColumnDefinitions().Append(values);
            }
            int row = grid.RowDefinitions().Size();
            grid.RowDefinitions().Append(RowDefinition());
            field.label = TextBlock();
            field.label.HorizontalAlignment(HorizontalAlignment::Right);
            field.label.Opacity(0.75);
            field.value = TextBlock();
            field.value.IsTextSelectionEnabled(true);
            field.value.TextWrapping(TextWrapping::Wrap);
            field.value.FontWeight(Microsoft::UI::Text::FontWeights::SemiBold());
            Grid::SetRow(field.label, row);
            Grid::SetRow(field.value, row);
            Grid::SetColumn(field.value, 1);
            grid.Children().Append(field.label);
            grid.Children().Append(field.value);
        };
        for (auto* field : { &m_firmware, &m_serial, &m_interface, &m_transfer, &m_driveLetter })
        {
            add(LeftInfo(), *field);
        }
        for (auto* field : { &m_field1, &m_field2, &m_field3, &m_powerOnCount, &m_powerOnHours })
        {
            add(RightInfo(), *field);
        }
        for (auto* field : { &m_standard, &m_features })
        {
            add(BottomInfo(), *field);
        }
    }

    std::wstring MainWindow::Menu(wchar_t const* key, wchar_t const* fallback) const
    {
        std::wstring text = StripAccel(m_lang.Get(L"Menu", key));
        return text.empty() ? fallback : text;
    }

    void MainWindow::InitLanguageMenu()
    {
        LanguageMenu().Items().Clear();
        for (auto const& [name, display] : cdi::Language::List(m_langDir))
        {
            RadioMenuFlyoutItem item;
            item.Text(hstring(display));
            item.GroupName(L"Language");
            item.Tag(box_value(hstring(name)));
            item.IsChecked(name == m_lang.Name());
            item.Click([this, name](auto&&, auto&&)
            {
                m_lang.Load(m_langDir, name);
                ApplyLanguage();
                UpdateDiskList();
                UpdateDetails();
                SaveSettings();
            });
            LanguageMenu().Items().Append(item);
        }
    }

    void MainWindow::BuildAutoRefreshMenu()
    {
        AutoRefreshMenu().Items().Clear();
        for (int minutes : kAutoRefreshMinutes)
        {
            RadioMenuFlyoutItem item;
            item.GroupName(L"AutoRefresh");
            item.Text(hstring(minutes == 0 ? Menu(L"DISABLE", L"Disable") : std::to_wstring(minutes) + L" " + Menu(L"MINUTE", L"min.")));
            item.IsChecked(minutes == m_settings.autoRefresh);
            item.Click([this, minutes](auto&&, auto&&)
            {
                m_settings.autoRefresh = minutes;
                RestartTimer();
                SaveSettings();
            });
            AutoRefreshMenu().Items().Append(item);
        }
    }

    void MainWindow::BuildUsbMenu()
    {
        UsbMenu().Items().Clear();
        m_usbItems.clear();
        auto const& flags = cdi::UsbDetectionFlags();
        for (size_t i = 0; i < flags.size(); i++)
        {
            ToggleMenuFlyoutItem item;
            item.Text(hstring(flags[i].label));
            item.IsChecked(GetPrivateProfileIntW(flags[i].section, flags[i].key, flags[i].fallback, m_ini.c_str()) != 0);
            item.Click([this, i](auto&&, auto&&) { WriteUsbFlag(i); });
            UsbMenu().Items().Append(item);
            m_usbItems.push_back(item);
        }
        UsbMenu().Items().Append(MenuFlyoutSeparator());
        m_usbEnableAll = MenuFlyoutItem();
        m_usbEnableAll.Click([this](auto&&, auto&&) { SetUsbFlags(true); });
        UsbMenu().Items().Append(m_usbEnableAll);
        m_usbDisableAll = MenuFlyoutItem();
        m_usbDisableAll.Click([this](auto&&, auto&&) { SetUsbFlags(false); });
        UsbMenu().Items().Append(m_usbDisableAll);
    }

    // CDiskInfoDlg::OnUsbSat() etc.: the flags take effect on the next Rescan.
    void MainWindow::WriteUsbFlag(size_t index)
    {
        SaveSettings();
        auto const& flag = cdi::UsbDetectionFlags()[index];
        WritePrivateProfileStringW(flag.section, flag.key, m_usbItems[index].IsChecked() ? L"1" : L"0", m_ini.c_str());
    }

    void MainWindow::SetUsbFlags(bool on)
    {
        for (size_t i = 0; i < m_usbItems.size(); i++)
        {
            m_usbItems[i].IsChecked(on);
            WriteUsbFlag(i);
        }
    }

    void MainWindow::ApplyLanguage()
    {
        auto tray = [this](wchar_t const* key, wchar_t const* fallback)
        {
            std::wstring text = StripAccel(m_lang.Get(L"TrayMenu", key));
            return hstring(text.empty() ? fallback : text);
        };
        FileMenu().Title(hstring(Menu(L"FILE", L"File")));
        SaveTextItem().Text(hstring(Menu(L"SAVE_TEXT", L"Save (text)")));
        ExitItem().Text(hstring(Menu(L"EXIT", L"Exit")));
        EditMenu().Title(hstring(Menu(L"EDIT", L"Edit")));
        CopyItem().Text(hstring(Menu(L"COPY", L"Copy")));
        FunctionMenu().Title(hstring(Menu(L"FUNCTION", L"Function")));
        RefreshItem().Text(hstring(Menu(L"REFRESH", L"Refresh")));
        RescanItem().Text(hstring(Menu(L"RESCAN", L"Rescan")));
        AutoRefreshMenu().Text(hstring(Menu(L"AUTO_REFRESH", L"Auto Refresh")));
        HideSerialItem().Text(hstring(Menu(L"HIDE_SERIAL_NUMBER", L"Hide Serial Number")));
        TemperatureMenu().Text(hstring(Menu(L"TEMPERATURE_TYPE", L"Temperature Type")));
        CelsiusItem().Text(hstring(Menu(L"CELSIUS", L"Celsius")));
        FahrenheitItem().Text(hstring(Menu(L"FAHRENHEIT", L"Fahrenheit")));
        AdvancedMenu().Text(hstring(Menu(L"ADVANCED_FEATURE", L"Advanced Feature")));
        AdvancedSearchItem().Text(hstring(Menu(L"ADVANCED_DISK_SEARCH", L"Advanced Disk Search")));
        HideNoSmartItem().Text(hstring(Menu(L"HIDE_NO_SMART_DISK", L"Hide No S.M.A.R.T. Disk")));
        HideRaidVolumeItem().Text(hstring(Menu(L"HIDE_RAID_VOLUME", L"Hide RAID Volume")));
        CsmiAutoItem().Text(hstring(Menu(L"ENABLE_AUTO", L"Enable (Auto Detection, default)")));
        CsmiRaidItem().Text(hstring(Menu(L"ENABLE_RAID", L"Enable (Access RAID Disks only)")));
        CsmiAllItem().Text(hstring(Menu(L"ENABLE_ALL", L"Enable (Access All Disks)")));
        CsmiDisableItem().Text(hstring(Menu(L"DISABLE", L"Disable")));
        m_usbEnableAll.Text(tray(L"ENABLE_ALL", L"Enable All"));
        m_usbDisableAll.Text(tray(L"DISABLE_ALL", L"Disable All"));
        SmartEnglishItem().Text(hstring(Menu(L"SMART_IN_ENGLISH", L"S.M.A.R.T. in English")));
        RawValuesMenu().Text(hstring(StripAccel(m_lang.Get(L"Dialog", L"LIST_RAW_VALUES"))));
        DiskManagementItem().Text(hstring(Menu(L"OPEN_DISK_MANAGEMENT", L"Open Disk Management")));
        DeviceManagerItem().Text(hstring(Menu(L"OPEN_DEVICE_MANAGER", L"Open Device Manager")));
        ThemeMenu().Title(hstring(Menu(L"THEME", L"Theme")));
        DiskMenu().Title(hstring(Menu(L"DISK", L"Disk")));
        HelpMenu().Title(hstring(Menu(L"HELP", L"Help")));
        HelpWebItem().Text(hstring(Menu(L"HELP_WEB", L"Help [Web]")));
        AboutSmartItem().Text(hstring(Menu(L"HELP_ABOUT_SMART", L"About S.M.A.R.T.")));
        AboutItem().Text(hstring(Menu(L"HELP_ABOUT", L"About CrystalDiskInfo")));
        LanguageMenu().Title(hstring(Menu(L"LANGUAGE", L"Language")));
        HealthLabel().Text(hstring(m_lang.Get(L"Dialog", L"HEALTH_STATUS")));
        TemperatureLabel().Text(hstring(m_lang.Get(L"Dialog", L"TEMPERATURE")));
        m_firmware.label.Text(hstring(m_lang.Get(L"Dialog", L"FIRMWARE")));
        m_serial.label.Text(hstring(m_lang.Get(L"Dialog", L"SERIAL_NUMBER")));
        m_interface.label.Text(hstring(m_lang.Get(L"Dialog", L"INTERFACE")));
        m_transfer.label.Text(hstring(m_lang.Get(L"Dialog", L"TRANSFER_MODE")));
        m_driveLetter.label.Text(hstring(m_lang.Get(L"Dialog", L"DRIVE_LETTER")));
        m_powerOnCount.label.Text(hstring(m_lang.Get(L"Dialog", L"POWER_ON_COUNT")));
        m_powerOnHours.label.Text(hstring(m_lang.Get(L"Dialog", L"POWER_ON_HOURS")));
        m_standard.label.Text(hstring(m_lang.Get(L"Dialog", L"STANDARD")));
        m_features.label.Text(hstring(m_lang.Get(L"Dialog", L"FEATURE")));
        if (!m_busy && m_engine->Count() == 0)
        {
            m_field1.label.Text(hstring(m_lang.Get(L"Dialog", L"BUFFER_SIZE")));
            m_field2.label.Text(hstring(m_lang.Get(L"Dialog", L"NV_CACHE_SIZE")));
            m_field3.label.Text(hstring(m_lang.Get(L"Dialog", L"ROTATION_RATE")));
        }
        BuildAutoRefreshMenu();
        for (auto const& item : LanguageMenu().Items())
        {
            if (auto radio = item.try_as<RadioMenuFlyoutItem>())
            {
                radio.IsChecked(unbox_value<hstring>(radio.Tag()) == m_lang.Name());
            }
        }
    }

    void MainWindow::ApplyTheme()
    {
        ElementTheme theme = m_settings.theme == 1 ? ElementTheme::Light : m_settings.theme == 2 ? ElementTheme::Dark : ElementTheme::Default;
        RootGrid().RequestedTheme(theme);
        auto titleBar = AppWindow().TitleBar();
        bool dark = RootGrid().ActualTheme() == ElementTheme::Dark;
        titleBar.ButtonForegroundColor(dark ? Windows::UI::Color{ 255, 255, 255, 255 } : Windows::UI::Color{ 255, 0, 0, 0 });
    }

    void MainWindow::SyncMenus()
    {
        HideSerialItem().IsChecked(m_settings.hideSerialNumber);
        CelsiusItem().IsChecked(!m_settings.fahrenheit);
        FahrenheitItem().IsChecked(m_settings.fahrenheit);
        AdvancedSearchItem().IsChecked(m_settings.advancedDiskSearch);
        HideNoSmartItem().IsChecked(m_settings.hideNoSmartDisk);
        HideRaidVolumeItem().IsChecked(m_settings.hideRaidVolume);
        AtaPassThroughItem().IsChecked(m_settings.ataPassThroughSmart);
        CsmiDisableItem().IsChecked(m_settings.csmiType == 0);
        CsmiAutoItem().IsChecked(m_settings.csmiType < 0 || m_settings.csmiType == 1 || m_settings.csmiType > 3);
        CsmiRaidItem().IsChecked(m_settings.csmiType == 2);
        CsmiAllItem().IsChecked(m_settings.csmiType == 3);
        AmdRc2Item().IsChecked(ReadBool(L"AMD_RC2", true, m_ini));
        MegaRaidItem().IsChecked(ReadBool(L"MegaRAID", true, m_ini));
        IntelVrocItem().IsChecked(ReadBool(L"IntelVROC", true, m_ini));
        SmartEnglishItem().IsChecked(m_settings.smartEnglish);
        Raw16Item().IsChecked(m_settings.rawValues == 0);
        Raw10Item().IsChecked(m_settings.rawValues == 1);
        Raw2Item().IsChecked(m_settings.rawValues == 2);
        Raw1Item().IsChecked(m_settings.rawValues == 3);
        ThemeSystemItem().IsChecked(m_settings.theme == 0);
        ThemeLightItem().IsChecked(m_settings.theme == 1);
        ThemeDarkItem().IsChecked(m_settings.theme == 2);
    }

    void MainWindow::RestartTimer()
    {
        m_timer.Stop();
        if (m_settings.autoRefresh > 0)
        {
            m_timer.Interval(std::chrono::minutes(m_settings.autoRefresh));
            m_timer.Start();
        }
    }

    cdi::ViewOptions MainWindow::ViewOptions() const
    {
        cdi::ViewOptions options;
        options.fahrenheit = m_settings.fahrenheit;
        options.rawValues = m_settings.rawValues;
        options.hideSerialNumber = m_settings.hideSerialNumber;
        options.smartEnglish = m_settings.smartEnglish;
        return options;
    }

    void MainWindow::SetBusy(bool busy, std::wstring const& status)
    {
        m_busy = busy;
        StatusText().Text(hstring(status));
        RefreshItem().IsEnabled(!busy);
        RescanItem().IsEnabled(!busy);
        CopyItem().IsEnabled(!busy);
        SaveTextItem().IsEnabled(!busy);
        AdvancedSearchItem().IsEnabled(!busy);
        HideNoSmartItem().IsEnabled(!busy);
        HideRaidVolumeItem().IsEnabled(!busy);
        CsmiMenu().IsEnabled(!busy);
        AtaPassThroughItem().IsEnabled(!busy);
        UsbMenu().IsEnabled(!busy);
        AmdRc2Item().IsEnabled(!busy);
        MegaRaidItem().IsEnabled(!busy);
        IntelVrocItem().IsEnabled(!busy);
        if (!busy && m_measurePending)
        {
            m_measurePending = false;
            m_dispatcher.TryEnqueue([weak = get_weak()]
            {
                if (auto self = weak.get(); self && !self->m_closed)
                {
                    self->MeasurePowerOnUnit();
                }
            });
        }
    }

    winrt::fire_and_forget MainWindow::Rescan()
    {
        if (m_busy)
        {
            co_return;
        }
        auto strong = get_strong();
        SetBusy(true, m_lang.Get(L"Message", L"DETECT_DISK"));
        m_unitTimer.Stop();
        m_measurePending = false;
        ++m_volumeRequest;
        cdi::EngineOptions options;
        options.advancedDiskSearch = m_settings.advancedDiskSearch;
        options.hideNoSmartDisk = m_settings.hideNoSmartDisk;
        options.hideRaidVolume = m_settings.hideRaidVolume;
        options.ataPassThroughSmart = m_settings.ataPassThroughSmart;
        auto engine = m_engine;
        auto ini = m_ini;
        co_await winrt::resume_background();
        engine->Init(options, ini);
        co_await wil::resume_foreground(m_dispatcher);
        if (m_closed)
        {
            co_return;
        }
        SetBusy(false, L"");
        if (engine->PowerOnUnitPending())
        {
            m_unitTimer.Start();
        }
        UpdateDiskList();
        UpdateDetails();
    }

    winrt::fire_and_forget MainWindow::Refresh()
    {
        if (m_busy)
        {
            co_return;
        }
        auto strong = get_strong();
        SetBusy(true, L"");
        auto engine = m_engine;
        co_await winrt::resume_background();
        auto changes = engine->Refresh();
        co_await wil::resume_foreground(m_dispatcher);
        if (m_closed)
        {
            co_return;
        }
        SetBusy(false, L"");
        // A selection or settings change during I/O overrides the SMART change hints.
        bool const dirty = m_viewDirty || changes.size() != m_summaries.size();
        if (dirty || std::any_of(changes.begin(), changes.end(), [](auto c) { return c != cdi::Change::None; }))
        {
            UpdateDiskList();
        }
        if (dirty || (m_selected < static_cast<int>(changes.size()) && changes[m_selected] != cdi::Change::None))
        {
            UpdateDetails();
        }
        else
        {
            // File system usage can change independently of SMART.
            UpdateVolumeTooltip();
        }
    }

    winrt::fire_and_forget MainWindow::MeasurePowerOnUnit()
    {
        if (m_busy)
        {
            m_measurePending = true;
            co_return;
        }
        SetBusy(true, L"");
        auto strong = get_strong();
        auto engine = m_engine;
        co_await winrt::resume_background();
        bool measured = engine->MeasurePowerOnUnit();
        co_await wil::resume_foreground(m_dispatcher);
        if (m_closed)
        {
            co_return;
        }
        SetBusy(false, L"");
        if (measured || m_viewDirty)
        {
            UpdateDiskList();
            UpdateDetails();
        }
    }

    void MainWindow::UpdateDiskList()
    {
        if (m_busy)
        {
            return;
        }
        auto summaries = m_engine->Summaries(ViewOptions(), m_lang);
        int const count = static_cast<int>(summaries.size());
        if (m_selected >= count)
        {
            m_selected = 0;
        }
        // The model and letters determine the menu labels and button identities.
        if (count && std::equal(summaries.begin(), summaries.end(), m_summaries.begin(), m_summaries.end(),
            [](auto const& a, auto const& b) { return a.model == b.model && a.driveLetters == b.driveLetters; }))
        {
            for (int i = 0; i < count; ++i)
            {
                auto const& summary = summaries[i];
                if (summary == m_summaries[i])
                {
                    continue;
                }
                auto const& tile = m_tiles[i];
                tile.dot.Fill(StatusBrush(summary.status));
                tile.status.Text(hstring(summary.statusText));
                tile.temperature.Text(hstring(summary.temperature));
                tile.temperature.Foreground(StatusBrush(summary.temperatureStatus));
            }
            m_summaries = std::move(summaries);
            return;
        }

        m_tiles.clear();
        DiskStrip().Children().Clear();
        DiskMenu().Items().Clear();
        for (int i = 0; i < count; i++)
        {
            auto const& summary = summaries[i];

            Shapes::Ellipse dot;
            dot.Width(12);
            dot.Height(12);
            dot.Fill(StatusBrush(summary.status));
            dot.VerticalAlignment(VerticalAlignment::Center);
            TextBlock status;
            status.Text(hstring(summary.statusText));
            status.FontWeight(Microsoft::UI::Text::FontWeights::SemiBold());
            TextBlock temperature;
            temperature.Text(hstring(summary.temperature));
            temperature.Foreground(StatusBrush(summary.temperatureStatus));
            m_tiles.push_back({ dot, status, temperature });
            TextBlock letters;
            letters.Text(hstring(summary.driveLetters));
            letters.Opacity(0.75);
            StackPanel text;
            text.Children().Append(status);
            text.Children().Append(temperature);
            text.Children().Append(letters);
            StackPanel content;
            content.Orientation(Orientation::Horizontal);
            content.Spacing(8);
            content.Children().Append(dot);
            content.Children().Append(text);

            Primitives::ToggleButton button;
            button.Content(content);
            button.MinWidth(96);
            button.IsChecked(i == m_selected);
            button.HorizontalContentAlignment(HorizontalAlignment::Left);
            SetToolTip(button, summary.model);
            button.Click([this, i](auto&&, auto&&) { SelectDisk(i); });
            DiskStrip().Children().Append(button);

            RadioMenuFlyoutItem item;
            item.GroupName(L"Disk");
            item.Text(hstring(L"(" + std::to_wstring(i + 1) + L") " + summary.model + (summary.driveLetters.empty() ? L"" : L" : " + summary.driveLetters)));
            item.IsChecked(i == m_selected);
            item.Click([this, i](auto&&, auto&&) { SelectDisk(i); });
            DiskMenu().Items().Append(item);
        }
        m_summaries = std::move(summaries);
        if (count == 0)
        {
            MenuFlyoutItem none;
            none.Text(hstring(m_lang.Get(L"Message", L"DISK_NOT_FOUND")));
            none.IsEnabled(false);
            DiskMenu().Items().Append(none);
        }
    }

    void MainWindow::SelectDisk(int index)
    {
        m_selected = index;
        uint32_t i = 0;
        for (auto const& child : DiskStrip().Children())
        {
            child.as<Primitives::ToggleButton>().IsChecked(static_cast<int>(i) == index);
            i++;
        }
        i = 0;
        for (auto const& item : DiskMenu().Items())
        {
            if (auto radio = item.try_as<RadioMenuFlyoutItem>())
            {
                radio.IsChecked(static_cast<int>(i) == index);
            }
            i++;
        }
        UpdateDetails();
    }

    Grid MainWindow::MakeAttributeRow(cdi::AttributeRow const& row, bool header)
    {
        Grid grid;
        grid.ColumnSpacing(8);
        double widths[] = { 14, 36, 0, m_details.showCurrent ? 60.0 : 0, m_details.showWorst ? 60.0 : 0, m_details.showThreshold ? 72.0 : 0, 130 };
        for (double width : widths)
        {
            ColumnDefinition column;
            column.Width(GridLengthHelper::FromPixels(width));
            grid.ColumnDefinitions().Append(column);
        }
        grid.ColumnDefinitions().GetAt(2).Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));

        if (!header)
        {
            Shapes::Ellipse dot;
            dot.Width(10);
            dot.Height(10);
            dot.Fill(StatusBrush(row.status));
            dot.VerticalAlignment(VerticalAlignment::Center);
            grid.Children().Append(dot);
        }
        std::wstring const* cells[] = { &row.id, &row.name, &row.current, &row.worst, &row.threshold, &row.raw };
        for (int i = 0; i < 6; i++)
        {
            if (widths[i + 1] == 0 && i != 1)
            {
                continue;
            }
            TextBlock text;
            text.Text(hstring(*cells[i]));
            text.VerticalAlignment(VerticalAlignment::Center);
            text.TextTrimming(TextTrimming::CharacterEllipsis);
            if (i >= 2)
            {
                text.HorizontalAlignment(HorizontalAlignment::Right);
                text.FontFamily(FontFamily(L"Consolas"));
            }
            if (header)
            {
                text.FontWeight(Microsoft::UI::Text::FontWeights::SemiBold());
                text.FontFamily(FontFamily(L"Segoe UI Variable"));
            }
            Grid::SetColumn(text, i + 1);
            grid.Children().Append(text);
        }
        return grid;
    }

    void MainWindow::UpdateDetails()
    {
        if (m_busy)
        {
            m_viewDirty = true;
            return;
        }
        m_viewDirty = false;
        auto details = m_engine->Details(m_selected, ViewOptions(), m_lang);
        if (!details)
        {
            ++m_volumeRequest;
            AttributeList().Items().Clear();
            AttributeHeader().Children().Clear();
            m_headerLanguage.clear();
            m_details = {};
            ModelText().Text(hstring(m_lang.Get(L"Message", L"DISK_NOT_FOUND")));
            HealthText().Text(L"");
            TemperatureText().Text(L"");
            HealthBox().Background(StatusBrush(cdi::Status::Unknown));
            TemperatureBox().Background(StatusBrush(cdi::Status::Unknown));
            SetToolTip(ModelText(), {});
            SetToolTip(HealthBox(), {});
            SetToolTip(TemperatureBox(), {});
            for (auto* field : { &m_firmware, &m_serial, &m_interface, &m_transfer, &m_driveLetter, &m_field1, &m_field2, &m_field3, &m_powerOnCount, &m_powerOnHours, &m_standard, &m_features })
            {
                field->value.Text(L"");
                SetToolTip(field->value, {});
            }
            ApplyLanguage();
            return;
        }

        bool const layoutChanged = m_headerLanguage != m_lang.Name() ||
            m_details.showCurrent != details->showCurrent || m_details.showWorst != details->showWorst ||
            m_details.showThreshold != details->showThreshold || !AttributeHeader().Children().Size();
        if (!layoutChanged && *details == m_details)
        {
            UpdateVolumeTooltip();
            return;
        }
        auto previous = std::move(m_details);
        m_details = std::move(*details);
        auto const& d = m_details;
        ModelText().Text(hstring(d.modelCapacity));
        SetToolTip(ModelText(), d.modelTooltip);
        HealthText().Text(hstring(d.healthText));
        HealthText().Foreground(StatusForeground(d.health));
        HealthBox().Background(StatusBrush(d.health));
        SetToolTip(HealthBox(), d.healthReason);
        TemperatureText().Text(hstring(d.temperature));
        TemperatureText().Foreground(StatusForeground(d.temperatureStatus));
        TemperatureBox().Background(StatusBrush(d.temperatureStatus));
        SetToolTip(TemperatureBox(), d.temperatureTooltip);

        auto set = [](InfoField& field, std::wstring const& value, std::wstring const& tooltip = {})
        {
            field.value.Text(hstring(value));
            SetToolTip(field.value, tooltip);
        };
        set(m_firmware, d.firmware);
        set(m_serial, d.serialNumber);
        set(m_interface, d.interfaceName);
        set(m_transfer, d.transferMode);
        m_driveLetter.value.Text(hstring(d.driveMap));
        if (previous.driveLetterMap != d.driveLetterMap)
        {
            SetToolTip(m_driveLetter.value, {});
        }
        UpdateVolumeTooltip();
        set(m_powerOnCount, d.powerOnCount);
        set(m_powerOnHours, d.powerOnHours, d.powerOnHoursTooltip);
        set(m_standard, d.standard);
        set(m_features, d.features, d.featuresTooltip);
        for (auto [field, value] : { std::pair{ &m_field1, &d.field1 }, std::pair{ &m_field2, &d.field2 }, std::pair{ &m_field3, &d.field3 } })
        {
            field->label.Text(hstring(value->label));
            set(*field, value->value, value->tooltip);
        }

        auto items = AttributeList().Items();
        if (layoutChanged)
        {
            items.Clear();
            AttributeHeader().Children().Clear();
            m_headerLanguage = m_lang.Name();
            cdi::AttributeRow header;
            header.id = m_lang.Get(L"Dialog", L"LIST_ID");
            header.name = m_lang.Get(L"Dialog", L"LIST_ATTRIBUTE_NAME");
            header.current = m_lang.Get(L"Dialog", L"LIST_CURRENT");
            header.worst = m_lang.Get(L"Dialog", L"LIST_WORST");
            header.threshold = m_lang.Get(L"Dialog", L"LIST_THRESHOLD");
            header.raw = m_lang.Get(L"Dialog", L"LIST_RAW_VALUES");
            AttributeHeader().Children().Append(MakeAttributeRow(header, true));
        }
        for (uint32_t i = 0; i < d.attributes.size(); ++i)
        {
            auto const& row = d.attributes[i];
            if (i >= items.Size())
            {
                items.Append(MakeAttributeRow(row, false));
            }
            else if (row != previous.attributes[i])
            {
                items.SetAt(i, MakeAttributeRow(row, false));
            }
        }
        while (items.Size() > d.attributes.size())
        {
            items.RemoveAtEnd();
        }
    }

    winrt::fire_and_forget MainWindow::UpdateVolumeTooltip()
    {
        auto const request = ++m_volumeRequest;
        auto const letters = m_details.driveLetterMap;
        if (!letters)
        {
            co_return;
        }
        auto strong = get_strong();
        auto dispatcher = m_dispatcher;
        co_await winrt::resume_background();
        auto text = cdi::LogicalDriveInfo(letters);
        co_await wil::resume_foreground(dispatcher);
        if (!m_closed && request == m_volumeRequest)
        {
            SetToolTip(m_driveLetter.value, text);
        }
    }

    winrt::fire_and_forget MainWindow::ShowMessage(std::wstring text)
    {
        auto strong = get_strong();
        ContentDialog dialog;
        dialog.XamlRoot(Content().XamlRoot());
        dialog.RequestedTheme(RootGrid().ActualTheme());
        dialog.Title(box_value(L"CrystalDiskInfo"));
        TextBlock body;
        body.Text(hstring(text));
        body.TextWrapping(TextWrapping::Wrap);
        body.IsTextSelectionEnabled(true);
        dialog.Content(body);
        dialog.CloseButtonText(L"OK");
        dialog.DefaultButton(ContentDialogButton::Close);
        try
        {
            co_await dialog.ShowAsync();
        }
        catch (hresult_error const&)
        {
            // Another dialog is already open.
        }
    }

    // Win32 shell dialogs are used because the WinRT pickers do not work in elevated processes.
    void MainWindow::SaveTextFile()
    {
        com_ptr<IFileSaveDialog> dialog;
        if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.put()))))
        {
            return;
        }
        COMDLG_FILTERSPEC filter[] = { { L"Text (*.txt)", L"*.txt" } };
        dialog->SetFileTypes(1, filter);
        dialog->SetDefaultExtension(L"txt");
        SYSTEMTIME st{};
        GetLocalTime(&st);
        wchar_t name[64]{};
        swprintf_s(name, L"CrystalDiskInfo_%04d%02d%02d%02d%02d%02d.txt", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        dialog->SetFileName(name);

        com_ptr<IShellItem> item;
        // The modal dialog pumps dispatcher timers. Keep a refresh from taking
        // ownership of the engine between choosing the file and exporting it.
        SetBusy(true, L"");
        auto const result = dialog->Show(WindowHandle());
        SetBusy(false, L"");
        if (FAILED(result) || FAILED(dialog->GetResult(item.put())))
        {
            return;
        }
        PWSTR path = nullptr;
        if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        {
            return;
        }

        std::wstring destination(path);
        CoTaskMemFree(path);
        ExportReport(std::move(destination));
    }

    void MainWindow::OnSaveText(IInspectable const&, RoutedEventArgs const&)
    {
        SaveTextFile();
    }

    void MainWindow::OnCopy(IInspectable const&, RoutedEventArgs const&)
    {
        ExportReport({});
    }

    winrt::fire_and_forget MainWindow::ExportReport(std::wstring path)
    {
        if (m_closed || m_busy)
        {
            co_return;
        }
        auto strong = get_strong();
        auto dispatcher = m_dispatcher;
        auto engine = m_engine;
        auto options = ViewOptions();
        auto language = m_lang;
        SetBusy(true, L"");
        co_await winrt::resume_background();
        auto text = engine->Report(options, language);
        if (!path.empty())
        {
            // UTF-16 LE with BOM, as written by the MFC version.
            HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file != INVALID_HANDLE_VALUE)
            {
                WORD bom = 0xFEFF;
                DWORD written = 0;
                WriteFile(file, &bom, sizeof(bom), &written, nullptr);
                WriteFile(file, text.data(), static_cast<DWORD>(text.size() * sizeof(wchar_t)), &written, nullptr);
                CloseHandle(file);
            }
        }

        co_await wil::resume_foreground(dispatcher);
        if (m_closed)
        {
            co_return;
        }
        SetBusy(false, L"");
        if (m_viewDirty)
        {
            UpdateDiskList();
            UpdateDetails();
        }
        if (!path.empty())
        {
            co_return;
        }
        Windows::ApplicationModel::DataTransfer::DataPackage package;
        package.SetText(hstring(text));
        try
        {
            Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(package);
            Windows::ApplicationModel::DataTransfer::Clipboard::Flush();
        }
        catch (hresult_error const&)
        {
        }
    }

    void MainWindow::OnExit(IInspectable const&, RoutedEventArgs const&)
    {
        Close();
    }

    void MainWindow::OnRefresh(IInspectable const&, RoutedEventArgs const&)
    {
        Refresh();
    }

    void MainWindow::OnRescan(IInspectable const&, RoutedEventArgs const&)
    {
        Rescan();
    }

    void MainWindow::OnOptionChanged(IInspectable const&, RoutedEventArgs const&)
    {
        m_settings.hideSerialNumber = HideSerialItem().IsChecked();
        m_settings.fahrenheit = FahrenheitItem().IsChecked();
        m_settings.smartEnglish = SmartEnglishItem().IsChecked();
        m_settings.rawValues = Raw10Item().IsChecked() ? 1 : Raw2Item().IsChecked() ? 2 : Raw1Item().IsChecked() ? 3 : 0;
        SaveSettings();
        UpdateDiskList();
        UpdateDetails();
    }

    void MainWindow::OnSearchOptionChanged(IInspectable const&, RoutedEventArgs const&)
    {
        m_settings.advancedDiskSearch = AdvancedSearchItem().IsChecked();
        m_settings.hideNoSmartDisk = HideNoSmartItem().IsChecked();
        m_settings.hideRaidVolume = HideRaidVolumeItem().IsChecked();
        SaveSettings();
        Rescan();
    }

    void MainWindow::OnAtaPassThroughChanged(IInspectable const&, RoutedEventArgs const&)
    {
        m_settings.ataPassThroughSmart = AtaPassThroughItem().IsChecked();
        m_engine->SetAtaPassThroughSmart(m_settings.ataPassThroughSmart);
        SaveSettings();
    }

    // CDiskInfoDlg::CheckRadioCsmiType
    void MainWindow::OnCsmiChanged(IInspectable const&, RoutedEventArgs const&)
    {
        m_settings.csmiType = CsmiDisableItem().IsChecked() ? 0 : CsmiRaidItem().IsChecked() ? 2 : CsmiAllItem().IsChecked() ? 3 : 1;
        SaveSettings();
        Rescan();
    }

    // CDiskInfoDlg::OnAMD_RC2 / OnMegaRAID / OnIntelVROC: applied on the next Rescan.
    void MainWindow::OnRaidOptionChanged(IInspectable const&, RoutedEventArgs const&)
    {
        SaveSettings();
        WriteInt(L"AMD_RC2", AmdRc2Item().IsChecked(), m_ini);
        WriteInt(L"MegaRAID", MegaRaidItem().IsChecked(), m_ini);
        WriteInt(L"IntelVROC", IntelVrocItem().IsChecked(), m_ini);
    }

    void MainWindow::OnThemeChanged(IInspectable const&, RoutedEventArgs const&)
    {
        m_settings.theme = ThemeLightItem().IsChecked() ? 1 : ThemeDarkItem().IsChecked() ? 2 : 0;
        ApplyTheme();
        SaveSettings();
    }

    void MainWindow::OnDiskManagement(IInspectable const&, RoutedEventArgs const&)
    {
        ShellExecuteW(WindowHandle(), L"open", L"diskmgmt.msc", nullptr, nullptr, SW_SHOWNORMAL);
    }

    void MainWindow::OnDeviceManager(IInspectable const&, RoutedEventArgs const&)
    {
        ShellExecuteW(WindowHandle(), L"open", L"devmgmt.msc", nullptr, nullptr, SW_SHOWNORMAL);
    }

    void MainWindow::OnHelpWeb(IInspectable const&, RoutedEventArgs const&)
    {
        ShellExecuteW(nullptr, L"open", L"https://crystalmark.info/en/software/crystaldiskinfo/", nullptr, nullptr, SW_SHOWNORMAL);
    }

    void MainWindow::OnAboutSmart(IInspectable const&, RoutedEventArgs const&)
    {
        std::wstring url = m_lang.Get(L"Url", L"WIKIPEDIA_SMART");
        if (url.empty())
        {
            url = L"https://en.wikipedia.org/wiki/S.M.A.R.T.";
        }
        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

    void MainWindow::OnAbout(IInspectable const&, RoutedEventArgs const&)
    {
        ShowMessage(std::wstring(kVersion) + L" " + ProductEdition() +
            L"\n\u00a9 2008-2026 hiyohiyo\nhttps://crystalmark.info/\n\nWinUI 3 front-end (Windows App SDK 2.7)");
    }
}
