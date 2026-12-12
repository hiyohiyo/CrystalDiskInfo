// MFC-free facade over CAtaSmart for the WinUI 3 front-end.
// All strings are formatted exactly like the MFC dialog (DiskInfoDlgUpdate.cpp / DiskInfoDlgInit.cpp).
#pragma once

#include <map>
#include <memory>
#include <tuple>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cdi
{
    enum class Status
    {
        Unknown = 0,
        Good,
        Caution,
        Bad,
    };

    enum class Change
    {
        None = 0,
        Minor,
        Major,
    };

    struct AttributeRow
    {
        std::wstring id;
        std::wstring name;
        std::wstring current;
        std::wstring worst;
        std::wstring threshold;
        std::wstring raw;
        Status status = Status::Unknown;

        bool operator==(AttributeRow const&) const = default;
    };

    struct LabeledValue
    {
        std::wstring label;
        std::wstring value;
        std::wstring tooltip;

        bool operator==(LabeledValue const&) const = default;
    };

    struct DiskSummary
    {
        std::wstring model;
        std::wstring statusText;
        std::wstring temperature;
        std::wstring driveLetters;
        Status status = Status::Unknown;
        Status temperatureStatus = Status::Unknown;

        bool operator==(DiskSummary const&) const = default;
    };

    struct DiskDetails
    {
        std::wstring modelCapacity;
        std::wstring modelTooltip;
        std::wstring firmware;
        std::wstring serialNumber;
        std::wstring interfaceName;
        std::wstring transferMode;
        std::wstring driveMap;
        unsigned long driveLetterMap = 0;
        std::wstring standard;
        std::wstring features;
        std::wstring featuresTooltip;
        std::wstring healthText;
        std::wstring healthReason;
        Status health = Status::Unknown;
        std::wstring temperature;
        std::wstring temperatureTooltip;
        Status temperatureStatus = Status::Unknown;
        std::wstring powerOnCount;
        std::wstring powerOnHours;
        std::wstring powerOnHoursTooltip;
        LabeledValue field1; // Total Host Reads / Buffer Size
        LabeledValue field2; // Total Host Writes / NV Cache Size
        LabeledValue field3; // Total NAND Writes / GBytes Erased / Rotation Rate
        bool showCurrent = true;
        bool showWorst = true;
        bool showThreshold = true;
        std::vector<AttributeRow> attributes;

        bool operator==(DiskDetails const&) const = default;
    };

    // Queries mounted volumes. Call off the UI thread without holding the engine lock.
    std::wstring LogicalDriveInfo(unsigned long driveLetterMap);

    struct ViewOptions
    {
        bool fahrenheit = false;
        int rawValues = 0; // 0: 16 [HEX], 1: 10 [DEC], 2: 10 [DEC] - 2byte, 3: 10 [DEC] - 1byte
        bool hideSerialNumber = false;
        bool smartEnglish = false;
    };

    // An INI-backed switch from the MFC Function > Advanced Feature > USB/IEEE 1394 menu.
    struct DetectionFlag
    {
        wchar_t const* label;
        wchar_t const* section;
        wchar_t const* key;
        int fallback;
    };

    std::vector<DetectionFlag> const& UsbDetectionFlags();

    struct EngineOptions
    {
        bool useWmi = true;
        bool advancedDiskSearch = false;
        bool hideNoSmartDisk = true;
        bool sortDriveLetter = true;
        bool hideRaidVolume = true;
        bool ataPassThroughSmart = true;
    };

    class Language
    {
    public:
        // dir must end with a path separator; name is the file name without ".lang".
        void Load(std::wstring const& dir, std::wstring const& name);
        std::wstring Get(wchar_t const* section, wchar_t const* key, bool english = false) const;
        std::wstring AttributeName(wchar_t const* section, std::wstring const& id, bool english) const;
        std::wstring const& Name() const { return m_name; }
        std::wstring const& Path() const { return m_path; }
        std::wstring const& DefaultPath() const { return m_defaultPath; }

        // (file name without extension, display name)
        static std::vector<std::pair<std::wstring, std::wstring>> List(std::wstring const& dir);

    private:
        // Each worker receives its own language snapshot. Reloading invalidates both caches.
        using Key = std::tuple<std::wstring, std::wstring, bool>;
        mutable std::map<Key, std::wstring> m_strings, m_attributes;
        std::wstring m_name;
        std::wstring m_path;
        std::wstring m_defaultPath;
    };

    class Engine
    {
    public:
        Engine();
        ~Engine();

        // Detects disks. Slow (WMI, device I/O); call off the UI thread.
        void Init(EngineOptions const& options, std::wstring const& ini);
        // Re-reads S.M.A.R.T. for every disk. Slow; call off the UI thread.
        std::vector<Change> Refresh();
        // True when a disk's power-on counter unit is unknown; call MeasurePowerOnUnit about 130 s after Init.
        bool PowerOnUnitPending() const;
        // CDiskInfoDlg::OnTimer(TIMER_SET_POWER_ON_UNIT). Slow; call off the UI thread.
        bool MeasurePowerOnUnit();
        // CDiskInfoDlg::OnAtaPassThroughSmart; applies to the next Refresh or Init.
        void SetAtaPassThroughSmart(bool on);

        int Count() const;
        std::vector<DiskSummary> Summaries(ViewOptions const& options, Language const& lang) const;
        std::optional<DiskDetails> Details(int index, ViewOptions const& options, Language const& lang) const;
        std::wstring Report(ViewOptions const& options, Language const& lang) const;

    private:
        struct Impl;
        std::unique_ptr<Impl> m;
    };

    std::wstring StatusText(Status status, Language const& lang);
}
