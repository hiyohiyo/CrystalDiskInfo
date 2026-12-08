# CrystalDiskInfo WinUI 3 front-end

An alternative CrystalDiskInfo UI built with WinUI 3 (Windows App SDK 2.7, C++/WinRT). The MFC application in the repository root is unchanged.

* Unpackaged and framework-dependent (`WindowsPackageType=None`, `WindowsAppSDKSelfContained=false`): the exe uses the shared Windows App Runtime 2.7 instead of carrying a copy of it (about 10 MB instead of about 120 MB on disk). If the runtime is missing, the app offers to open the download page at startup. Install it with the [Windows App Runtime installer](https://learn.microsoft.com/windows/apps/windows-app-sdk/downloads), or set `WindowsAppSDKSelfContained=true` to bundle it.
* Requires Windows 10 version 1809 (build 17763) or later.
* Relaunches itself elevated at startup, like the MFC build.
* `DiskInfoCore` is a static library that compiles the existing engine (`AtaSmart.cpp`, `NVMeInterpreter.cpp`, `SlotSpeedGetter.cpp`, `Priscilla`) without MFC. Its `stdafx.h` maps the MFC types the engine uses (`CString`, `CArray`, `CStringArray`, `AfxMessageBox`) to ATL and the standard library. Detection, S.M.A.R.T./NVMe parsing, USB/RAID support and the signed vendor DLLs work as in the MFC build.
* `CdiCore.h`/`CdiCore.cpp` port the display logic of `CDiskInfoDlg` (health status and reason, temperature, attribute list, raw-value formats, drive letters, features, text report) to a UI-independent API.
* Settings use the same `[Setting]` keys as the MFC build, stored in `DiskInfoWinUI.ini` next to the exe. Strings come from the existing `CdiResource\language\*.lang` files.

Implemented: disk list and Disk menu, health/temperature, device details, attribute list, Refresh (F5), Rescan (F6), Auto Refresh, Hide Serial Number, Celsius/Fahrenheit, Advanced Disk Search, Hide No S.M.A.R.T. Disk, S.M.A.R.T. in English, raw-value formats, copy and save as text, themes, languages.

Not yet ported: graph, alarm/mail/sound alerts, AAM/APM, resident/tray mode, startup task, event log, health-status thresholds and the Shizuku skins.

## Build

Requires Visual Studio 2022 or later with the "Desktop development with C++" and "WinUI application development" (C++ WinUI app development tools) workloads. In the Visual Studio Installer, also select C++ ATL for the MSVC toolset and target architecture you intend to build. DiskInfoCore requires the ATL headers and libraries.

```
cd WinUI
nuget restore DiskInfoWinUI\packages.config -PackagesDirectory packages
msbuild DiskInfoWinUI.sln -p:Configuration=Release -p:Platform=x64
```

Output goes to `Build\WinUI\<Platform>\<Configuration>\`.

The build copies the repository's `Language\*.lang` files to `CdiResource\language` next to the exe. The vendor DLLs are distributed with CrystalDiskInfo in the `CdiResource` folder, not in this repository. Put `CdiResource` in the repository root, or pass `-p:CdiResourceDir=<path>\CdiResource\`. The build then also copies `CdiResource\language` and `CdiResource\dll` next to the exe.
