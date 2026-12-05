# CrystalDiskInfo WinUI 3 front-end

An alternative CrystalDiskInfo UI built with WinUI 3 (Windows App SDK 2.7, C++/WinRT). The MFC application in the repository root is unchanged.

* Unpackaged and self-contained (`WindowsPackageType=None`, `WindowsAppSDKSelfContained=true`): the Windows App SDK runtime is copied next to the exe, so no installer or runtime package is required.
* Requires Windows 10 version 1809 (build 17763) or later.
* Relaunches itself elevated at startup, like the MFC build.
* `DiskInfoCore` is a static library that compiles the existing engine (`AtaSmart.cpp`, `NVMeInterpreter.cpp`, `SlotSpeedGetter.cpp`, `Priscilla`) without MFC. Its `stdafx.h` maps the MFC types the engine uses (`CString`, `CArray`, `CStringArray`, `AfxMessageBox`) to ATL and the standard library. Detection, S.M.A.R.T./NVMe parsing, USB/RAID support and the signed vendor DLLs work as in the MFC build.
* `CdiCore.h`/`CdiCore.cpp` port the display logic of `CDiskInfoDlg` (health status and reason, temperature, attribute list, raw-value formats, drive letters, features, text report) to a UI-independent API.
* Settings use the same `[Setting]` keys as the MFC build, stored in `DiskInfoWinUI.ini` next to the exe. Strings come from the existing `CdiResource\language\*.lang` files.

Implemented: disk list and Disk menu, health/temperature, device details, attribute list, Refresh (F5), Rescan (F6), Auto Refresh, Hide Serial Number, Celsius/Fahrenheit, Advanced Disk Search, Hide No S.M.A.R.T. Disk, S.M.A.R.T. in English, raw-value formats, copy and save as text, themes, languages.

Not yet ported: graph, alarm/mail/sound alerts, AAM/APM, resident/tray mode, startup task, event log, health-status thresholds and the Shizuku skins.

## Build

Requires Visual Studio 2022 or later with the "Desktop development with C++" and "WinUI application development" (C++ WinUI app development tools) workloads.

```
cd WinUI
nuget restore DiskInfoWinUI\packages.config -PackagesDirectory packages
msbuild DiskInfoWinUI.sln -p:Configuration=Release -p:Platform=x64
```

Output goes to `Build\WinUI\<Platform>\<Configuration>\`.

The language files and vendor DLLs are distributed with CrystalDiskInfo in the `CdiResource` folder, not in this repository. Put `CdiResource` in the repository root, or pass `-p:CdiResourceDir=<path>\CdiResource\`. The build then copies `CdiResource\language` and `CdiResource\dll` next to the exe.
