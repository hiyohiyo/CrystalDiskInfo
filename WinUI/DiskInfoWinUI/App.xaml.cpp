#include "pch.h"
#include "App.xaml.h"
#include "MainWindow.xaml.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;

namespace
{
    // Same behavior as RunAsRestart() in DiskInfo.cpp: relaunch elevated once,
    // and continue unelevated if the user declines the UAC prompt.
    bool RestartElevated()
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        bool alreadyTried = argv && argc >= 2 && wcscmp(argv[1], L"runas") == 0;
        LocalFree(argv);
        if (alreadyTried)
        {
            return false;
        }

        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"runas", path, L"runas", nullptr, SW_SHOWNORMAL)) > 32;
    }
}

namespace winrt::DiskInfoWinUI::implementation
{
    App::App()
    {
#if defined _DEBUG && !defined DISABLE_XAML_GENERATED_BREAK_ON_UNHANDLED_EXCEPTION
        UnhandledException([](IInspectable const&, UnhandledExceptionEventArgs const& e)
        {
            if (IsDebuggerPresent())
            {
                auto errorMessage = e.Message();
                __debugbreak();
            }
        });
#endif
    }

    void App::OnLaunched([[maybe_unused]] LaunchActivatedEventArgs const& e)
    {
        if (!IsUserAnAdmin() && RestartElevated())
        {
            Exit();
            return;
        }

        window = make<MainWindow>();
        window.Activate();
    }
}
