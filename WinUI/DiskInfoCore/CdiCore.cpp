#include "stdafx.h"
#include "AtaSmart.h"
#include "OsInfoFx.h"
#include "CdiCore.h"

#include <cstdarg>
#include <mutex>

namespace cdi
{
    namespace
    {
        constexpr wchar_t kSep = 0x5C;
        using A = CAtaSmart;
        using Info = CAtaSmart::ATA_SMART_INFO;

        // WMI calls run on whichever worker thread handles this operation.
        class ScopedCom
        {
        public:
            ScopedCom() = default;
            ScopedCom(ScopedCom const&) = delete;
            ScopedCom& operator=(ScopedCom const&) = delete;
            ~ScopedCom()
            {
                if (SUCCEEDED(m_result))
                {
                    CoUninitialize();
                }
            }

        private:
            HRESULT m_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        };

        std::wstring Str(CString const& s)
        {
            return std::wstring(s.GetString(), s.GetLength());
        }

        std::wstring Fmt(wchar_t const* format, ...)
        {
            CString s;
            va_list args;
            va_start(args, format);
            s.FormatV(format, args);
            va_end(args);
            return Str(s);
        }

        void TrimRight(std::wstring& s)
        {
            while (!s.empty() && iswspace(s.back()))
            {
                s.pop_back();
            }
        }

        Status FromDiskStatus(DWORD code)
        {
            switch (code)
            {
            case A::DISK_STATUS_GOOD: return Status::Good;
            case A::DISK_STATUS_CAUTION: return Status::Caution;
            case A::DISK_STATUS_BAD: return Status::Bad;
            default: return Status::Unknown;
            }
        }

        // CDiskInfoDlg::GetTemperatureClass
        Status TemperatureStatus(Info const& v)
        {
            if (v.Temperature <= -300)
            {
                return Status::Unknown;
            }
            return v.Temperature >= v.AlarmTemperature ? Status::Bad : Status::Good;
        }

        std::wstring TemperatureText(int temperature, bool fahrenheit)
        {
            if (temperature > -300)
            {
                return fahrenheit ? Fmt(L"%d °F", temperature * 9 / 5 + 32) : Fmt(L"%d °C", temperature);
            }
            return fahrenheit ? L"-- °F" : L"-- °C";
        }

        std::wstring Smart(Language const& lang, CString const& section, std::wstring const& id)
        {
            return lang.Get(section.GetString(), id.c_str());
        }

        bool InStandardRange(BYTE id, bool include16)
        {
            return (0x01 <= id && id <= 0x0D) || (include16 && id == 0x16)
                || (0xBB <= id && id <= 0xC1) || (0xC3 <= id && id <= 0xD1)
                || (0xD3 <= id && id <= 0xD4) || (0xDC <= id && id <= 0xE4)
                || (0xE6 <= id && id <= 0xE7) || id == 0xF0 || id == 0xFA || id == 0xFE;
        }

        bool IsE7LifeVendor(DWORD vid)
        {
            return vid == A::SSD_VENDOR_SANDFORCE || vid == A::SSD_VENDOR_CORSAIR || vid == A::SSD_VENDOR_KINGSTON || vid == A::SSD_VENDOR_SKHYNIX
                || vid == A::SSD_VENDOR_REALTEK || vid == A::SSD_VENDOR_SANDISK || vid == A::SSD_VENDOR_SSSTC || vid == A::SSD_VENDOR_APACER
                || vid == A::SSD_VENDOR_JMICRON || vid == A::SSD_VENDOR_SEAGATE || vid == A::SSD_VENDOR_MAXIOTEK || vid == A::SSD_VENDOR_YMTC
                || vid == A::SSD_VENDOR_SCY || vid == A::SSD_VENDOR_RECADATA || vid == A::SSD_VENDOR_ADATA_INDUSTRIAL;
        }

        // Life attributes as checked by CDiskInfoDlg::UpdateListCtrl (forReason=false)
        // and CDiskInfoDlg::GetDiskStatusReason (forReason=true).
        bool IsLifeAttribute(Info const& v, BYTE id, bool forReason)
        {
            DWORD vid = v.DiskVendorId;
            return (id == 0xA9 && (vid == A::SSD_VENDOR_REALTEK || (vid == A::SSD_VENDOR_KINGSTON && v.HostReadsWritesUnit == A::HOST_READS_WRITES_32MB) || vid == A::SSD_VENDOR_SILICONMOTION))
                || (id == 0xAD && ((!forReason && vid == A::SSD_VENDOR_TOSHIBA) || vid == A::SSD_VENDOR_KIOXIA))
                || (id == 0xB1 && vid == A::SSD_VENDOR_SAMSUNG)
                || (id == 0xBB && vid == A::SSD_VENDOR_MTRON)
                || (id == 0xCA && (vid == A::SSD_VENDOR_MICRON || vid == A::SSD_VENDOR_MICRON_MU03 || vid == A::SSD_VENDOR_INTEL_DC || vid == A::SSD_VENDOR_SILICONMOTION_CVC))
                || (id == 0xD1 && vid == A::SSD_VENDOR_INDILINX)
                || (id == 0xE6 && ((forReason && (vid == A::SSD_VENDOR_WDC || vid == A::SSD_VENDOR_SANDISK)) || vid == A::SSD_VENDOR_SANDISK_LENOVO || vid == A::SSD_VENDOR_SANDISK_DELL))
                || (id == 0xE7 && IsE7LifeVendor(vid))
                || (id == 0xE8 && vid == A::SSD_VENDOR_PLEXTOR)
                || (id == 0xE9 && (vid == A::SSD_VENDOR_INTEL || vid == A::SSD_VENDOR_OCZ || vid == A::SSD_VENDOR_OCZ_VECTOR || vid == A::SSD_VENDOR_SKHYNIX))
                || (id == 0xE9 && vid == A::SSD_VENDOR_SANDISK_LENOVO_HELEN_VENUS)
                || (id == 0xC9 && (vid == A::SSD_VENDOR_SANDISK_HP || vid == A::SSD_VENDOR_SANDISK_HP_VENUS));
        }

        // Icon selection from CDiskInfoDlg::UpdateListCtrl.
        Status AttributeStatus(Info const& v, DWORD j)
        {
            auto const& a = v.Attribute[j];
            auto const& t = v.Threshold[j];
            DWORD vid = v.DiskVendorId;

            if (v.IsNVMe)
            {
                if (v.Model.Find(L"Parallels") == 0 || v.Model.Find(L"VMware") == 0 || v.Model.Find(L"QEMU") == 0)
                {
                    return Status::Unknown;
                }
                if (a.Id == 0x01 && a.RawValue[0])
                {
                    return Status::Bad;
                }
                if (a.Id == 0x02)
                {
                    int temperature = MAKEWORD(v.Attribute[1].RawValue[0], v.Attribute[1].RawValue[1]) - 273;
                    return temperature >= v.AlarmTemperature ? Status::Bad : Status::Good;
                }
                if (a.Id == 0x03)
                {
                    BYTE spare = v.Attribute[2].RawValue[0];
                    BYTE threshold = v.Attribute[3].RawValue[0];
                    if (threshold > 100 || (spare == 0 && threshold == 0))
                    {
                        return Status::Good;
                    }
                    if (spare < threshold)
                    {
                        return Status::Bad;
                    }
                    if (spare == threshold && threshold != 100)
                    {
                        return Status::Caution;
                    }
                    return Status::Good;
                }
                if (a.Id == 0x05 && (100 - a.RawValue[0]) <= v.ThresholdFF)
                {
                    return Status::Caution;
                }
                return Status::Good;
            }

            if (!(v.IsSmartCorrect && v.IsThresholdCorrect && !v.IsThresholdBug))
            {
                return Status::Unknown;
            }

            bool belowThreshold = t.ThresholdValue != 0 && a.CurrentValue < t.ThresholdValue;
            if (!v.IsSsd && (a.Id == 0x05 || a.Id == 0xC5 || a.Id == 0xC6))
            {
                WORD raw = MAKEWORD(a.RawValue[0], a.RawValue[1]);
                WORD threshold = a.Id == 0x05 ? v.Threshold05 : a.Id == 0xC5 ? v.ThresholdC5 : v.ThresholdC6;
                if (belowThreshold)
                {
                    return Status::Bad;
                }
                return threshold > 0 && raw >= threshold ? Status::Caution : Status::Good;
            }
            if ((a.Id == 0xE8 && v.FlagLifeSanDiskUsbMemory) || a.Id == 0xC2 || a.Id == 0xB8)
            {
                return Status::Good;
            }
            if (a.Id == 0xE6 && (vid == A::SSD_VENDOR_WDC || vid == A::SSD_VENDOR_SANDISK))
            {
                if (v.FlagLifeSanDiskUsbMemory)
                {
                    return Status::Good;
                }
                int life = 0;
                if (v.FlagLifeSanDisk0_1)
                {
                    life = 100 - (a.RawValue[1] * 256 + a.RawValue[0]) / 100;
                }
                else if (v.FlagLifeSanDiskLenovo)
                {
                    life = a.CurrentValue;
                }
                else
                {
                    life = 100 - a.RawValue[1];
                }
                if (life <= 0)
                {
                    return Status::Bad;
                }
                return life <= v.ThresholdFF ? Status::Caution : Status::Good;
            }
            if (IsLifeAttribute(v, a.Id, false))
            {
                if (v.FlagLifeRawValue || v.FlagLifeRawValueIncrement)
                {
                    return Status::Good;
                }
                if (a.CurrentValue == 0 || a.CurrentValue < t.ThresholdValue)
                {
                    return Status::Bad;
                }
                return a.CurrentValue <= v.ThresholdFF ? Status::Caution : Status::Good;
            }
            if (a.Id == 0x01 && vid == A::SSD_VENDOR_SANDFORCE)
            {
                if (a.CurrentValue == 0 && a.RawValue[0] == 0 && a.RawValue[1] == 0)
                {
                    return Status::Good;
                }
                return belowThreshold ? Status::Bad : Status::Good;
            }
            if ((v.IsSsd && !v.IsRawValues8) || InStandardRange(a.Id, true))
            {
                return belowThreshold ? Status::Bad : Status::Good;
            }
            return Status::Good;
        }

        // Raw value bytes (most significant first) as laid out by CDiskInfoDlg::UpdateListCtrl.
        std::vector<BYTE> RawBytes(Info const& v, SMART_ATTRIBUTE const& a)
        {
            auto const& r = a.RawValue;
            if (v.DiskVendorId == A::SSD_VENDOR_JMICRON && v.IsRawValues8)
            {
                return { a.Reserved, r[5], r[4], r[3], r[2], r[1], r[0], a.WorstValue };
            }
            if (v.DiskVendorId == A::SSD_VENDOR_INDILINX)
            {
                return { r[5], r[4], r[3], r[2], r[1], r[0], a.WorstValue, a.CurrentValue };
            }
            if (v.DiskVendorId == A::SSD_VENDOR_SANDFORCE || v.DiskVendorId == A::SSD_VENDOR_NVME)
            {
                return { a.Reserved, r[5], r[4], r[3], r[2], r[1], r[0] };
            }
            return { r[5], r[4], r[3], r[2], r[1], r[0] };
        }

        // m_RawValues: 0 = 16 [HEX], 1 = 10 [DEC], 2 = 10 [DEC] - 2byte, 3 = 10 [DEC] - 1byte
        std::wstring RawText(std::vector<BYTE> const& bytes, int mode)
        {
            std::wstring out;
            switch (mode)
            {
            case 3:
                for (BYTE b : bytes)
                {
                    out += (out.empty() ? L"" : L" ") + std::to_wstring(b);
                }
                break;
            case 2:
            {
                size_t i = 0;
                if (bytes.size() % 2)
                {
                    out = std::to_wstring(bytes[0]);
                    i = 1;
                }
                for (; i + 1 < bytes.size(); i += 2)
                {
                    out += (out.empty() ? L"" : L" ") + std::to_wstring(bytes[i] * 256 + bytes[i + 1]);
                }
                break;
            }
            case 1:
            {
                UINT64 value = 0;
                for (BYTE b : bytes)
                {
                    value = (value << 8) + b;
                }
                out = std::to_wstring(value);
                break;
            }
            default:
                for (BYTE b : bytes)
                {
                    out += Fmt(L"%02X", b);
                }
                break;
            }
            return out;
        }

        // CDiskInfoDlg::GetDiskStatusReason
        std::wstring DiskStatusReason(Info const& v, Language const& lang)
        {
            std::wstring result;
            if (v.IsNVMe)
            {
                BYTE cw = v.SmartReadData[0];
                if (cw & 0x01) { result += L"NG: Available spare capacity has fallen below the threshold.\r\n"; }
                if (cw & 0x02) { result += L"NG: Temperature error (Overheat or Overcool)\r\n"; }
                if (cw & 0x04) { result += L"NG: NVM subsystem reliability has been degraded.\r\n"; }
                if (cw & 0x08) { result += L"NG: Media has been placed in Read Only Mode.\r\n"; }
                if (cw & 0x10) { result += L"NG: Volatile memory backup device has Failed.\r\n"; }
                if (cw & 0x20) { result += L"NG: Persistent memory region has become Read-Only.\r\n"; }
                TrimRight(result);
                return result;
            }

            std::wstring bad = lang.Get(L"DiskStatus", L"BAD");
            std::wstring caution = lang.Get(L"DiskStatus", L"CAUTION");
            if (v.DiskStatus == A::DISK_STATUS_BAD && !(v.IsSsd && v.IsRawValues8))
            {
                for (DWORD j = 0; j < v.AttributeCount; j++)
                {
                    auto const& a = v.Attribute[j];
                    if ((v.IsSsd || InStandardRange(a.Id, false))
                        && v.Threshold[j].ThresholdValue != 0 && a.CurrentValue < v.Threshold[j].ThresholdValue)
                    {
                        std::wstring id = Fmt(L"%02X", a.Id);
                        result += bad + L" (" + id + L") " + Smart(lang, v.SmartKeyName, id) + L"\n";
                    }
                }
            }
            if (v.DiskStatus == A::DISK_STATUS_CAUTION || v.DiskStatus == A::DISK_STATUS_BAD)
            {
                for (DWORD j = 0; j < v.AttributeCount; j++)
                {
                    auto const& a = v.Attribute[j];
                    std::wstring id = Fmt(L"%02X", a.Id);
                    if (a.Id == 0x05 || a.Id == 0xC5 || a.Id == 0xC6)
                    {
                        DWORD value = MAKELONG(MAKEWORD(a.RawValue[0], a.RawValue[1]), MAKEWORD(a.RawValue[2], a.RawValue[3]));
                        if (value != 0xFFFFFFFF && value != 0x0 && !v.IsSsd)
                        {
                            result += caution + L" [" + id + L"] " + lang.Get(L"Smart", id.c_str()) + Fmt(L" : %d\n", value);
                        }
                    }
                    else if (IsLifeAttribute(v, a.Id, true))
                    {
                        result += (v.DiskStatus == A::DISK_STATUS_CAUTION ? caution : bad) + L" [" + id + L"] " + Smart(lang, v.SmartKeyName, id) + Fmt(L" : %d\n", v.Life);
                    }
                }
            }
            TrimRight(result);
            return result;
        }

        std::wstring SizeTooltip(int gb)
        {
            if (gb > 1024 * 1024)
            {
                return Fmt(L"%.3f PB", gb / 1024.0 / 1024.0);
            }
            if (gb > 1024)
            {
                return Fmt(L"%.3f TB", gb / 1024.0);
            }
            return gb ? Fmt(L"%d GB", gb) : L"";
        }

        std::wstring Capacity(Info const& v, Language const& lang)
        {
            if (v.TotalDiskSize >= 1000)
            {
                return Fmt(L"%.1f GB", v.TotalDiskSize / 1000.0);
            }
            if (v.TotalDiskSize > 0)
            {
                return Fmt(L"%d MB", v.TotalDiskSize);
            }
            return lang.Get(L"Dialog", L"UNKNOWN");
        }

        std::wstring Mask(CString const& serial)
        {
            return std::wstring(static_cast<size_t>(serial.GetLength()), L'*');
        }
    }

    // CDiskInfoDlg::GetLogicalDriveInfo (long form)
    std::wstring LogicalDriveInfo(unsigned long driveLetterMap)
    {
        std::wstring result;
        for (int j = 0; j < 26; j++)
        {
            if (!(driveLetterMap & (1 << j)))
            {
                continue;
            }
            wchar_t letter = static_cast<wchar_t>(L'A' + j);
            std::wstring root = Fmt(L"%c:%c", letter, kSep);
            ULARGE_INTEGER freeToCaller{}, total{}, totalFree{};
            wchar_t volumeName[256]{};
            GetDiskFreeSpaceExW(root.c_str(), &freeToCaller, &total, &totalFree);
            GetVolumeInformationW(root.c_str(), volumeName, 256, nullptr, nullptr, nullptr, nullptr, 0);
            if (total.QuadPart == 0)
            {
                result += Fmt(L"%c: %s\r\n", letter, volumeName);
            }
            else if (totalFree.QuadPart < total.QuadPart)
            {
                result += Fmt(L"%c: %s [%.1f/%.1f GB (%.1f %%)]\r\n", letter, volumeName,
                    totalFree.QuadPart / 1024 / 1024 / 1024.0, total.QuadPart / 1024 / 1024 / 1024.0,
                    static_cast<double>(totalFree.QuadPart) / static_cast<double>(total.QuadPart) * 100);
            }
            else
            {
                result += Fmt(L"%c: %s [%.1f/%.1f GB]\r\n", letter, volumeName,
                    totalFree.QuadPart / 1024 / 1024 / 1024.0, total.QuadPart / 1024 / 1024 / 1024.0);
            }
        }
        TrimRight(result);
        return result;
    }

    std::wstring StatusText(Status status, Language const& lang)
    {
        switch (status)
        {
        case Status::Good: return lang.Get(L"DiskStatus", L"GOOD");
        case Status::Caution: return lang.Get(L"DiskStatus", L"CAUTION");
        case Status::Bad: return lang.Get(L"DiskStatus", L"BAD");
        default: return lang.Get(L"DiskStatus", L"UNKNOWN");
        }
    }

    namespace
    {
        // Same layout as CDiskInfoDlg::SaveText with DumpIdentifyDevice/DumpSmartReadData/DumpSmartReadThreshold on (the defaults).
        std::wstring Dump(Info const& v, bool hideSerialNumber)
        {
            bool nvme = v.DiskVendorId == A::SSD_VENDOR_NVME;
            WORD data[256]{};
            std::wstring text;

            memcpy(data, &v.IdentifyDevice, 512);
            if (hideSerialNumber)
            {
                for (int j = nvme ? 2 : 10; j <= (nvme ? 11 : 19); j++)
                {
                    data[j] = 0xFFFF;
                }
            }
            text += L"-- IDENTIFY_DEVICE ---------------------------------------------------------\r\n";
            text += L"        0    1    2    3    4    5    6    7    8    9\r\n";
            for (int k = 0; k < 25; k++)
            {
                text += Fmt(L"%03d:", k * 10);
                for (int j = 0; j < 10; j++)
                {
                    text += Fmt(L" %04X", data[10 * k + j]);
                }
                text += L"\r\n";
            }
            text += Fmt(L"%03d: %04X %04X %04X %04X %04X %04X\r\n\r\n", 250, data[250], data[251], data[252], data[253], data[254], data[255]);

            auto bytes = [&text](wchar_t const* title, BYTE const* block)
            {
                text += title;
                text += L"     +0 +1 +2 +3 +4 +5 +6 +7 +8 +9 +A +B +C +D +E +F\r\n";
                for (int k = 0; k < 32; k++)
                {
                    text += Fmt(L"%03X:", k * 16);
                    for (int j = 0; j < 16; j++)
                    {
                        text += Fmt(L" %02X", block[16 * k + j]);
                    }
                    text += L"\r\n";
                }
                text += L"\r\n";
            };
            bytes(nvme ? L"-- SMART_NVME --------------------------------------------------------------\r\n"
                       : L"-- SMART_READ_DATA ---------------------------------------------------------\r\n", v.SmartReadData);
            if (!nvme)
            {
                bytes(L"-- SMART_READ_THRESHOLD ----------------------------------------------------\r\n", v.SmartReadThreshold);
            }
            return text;
        }
    }

    void Language::Load(std::wstring const& dir, std::wstring const& name)
    {
        m_strings.clear();
        m_attributes.clear();
        m_defaultPath = dir + L"English.lang";
        m_name = name;
        m_path = dir + name + L".lang";
        if (GetFileAttributesW(m_path.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            m_name = L"English";
            m_path = m_defaultPath;
        }
    }

    std::wstring Language::Get(wchar_t const* section, wchar_t const* key, bool english) const
    {
        auto [it, inserted] = m_strings.try_emplace(Key{ section, key, english });
        if (inserted)
        {
            wchar_t buffer[512]{};
            if (!english && m_path != m_defaultPath)
            {
                GetPrivateProfileStringW(section, key, L"", buffer, 512, m_path.c_str());
            }
            if (!buffer[0])
            {
                GetPrivateProfileStringW(section, key, L"", buffer, 512, m_defaultPath.c_str());
            }
            it->second = buffer;
        }
        return it->second;
    }

    std::wstring Language::AttributeName(wchar_t const* section, std::wstring const& id, bool english) const
    {
        auto [it, inserted] = m_attributes.try_emplace(Key{ section, id, english });
        if (inserted)
        {
            // Preserve the MFC fallback order, including explicitly empty translations.
            auto vendor = Get(L"Smart", L"VENDOR_SPECIFIC", english);
            wchar_t buffer[256]{};
            GetPrivateProfileStringW(section, id.c_str(), english ? vendor.c_str() : L"", buffer, 256, m_defaultPath.c_str());
            if (!english)
            {
                std::wstring fallback = buffer[0] ? buffer : vendor;
                GetPrivateProfileStringW(section, id.c_str(), fallback.c_str(), buffer, 256, m_path.c_str());
            }
            it->second = buffer;
        }
        return it->second;
    }

    std::vector<std::pair<std::wstring, std::wstring>> Language::List(std::wstring const& dir)
    {
        std::vector<std::pair<std::wstring, std::wstring>> result;
        WIN32_FIND_DATAW data{};
        HANDLE find = FindFirstFileW((dir + L"*.lang").c_str(), &data);
        if (find == INVALID_HANDLE_VALUE)
        {
            return result;
        }
        do
        {
            std::wstring file = data.cFileName;
            std::wstring name = file.substr(0, file.size() - 5);
            wchar_t display[256]{};
            GetPrivateProfileStringW(L"Language", L"LANGUAGE", name.c_str(), display, 256, (dir + file).c_str());
            result.emplace_back(name, display);
        } while (FindNextFileW(find, &data));
        FindClose(find);
        return result;
    }

    // Same order, INI keys and defaults as the MFC menu and Engine::Init.
    std::vector<DetectionFlag> const& UsbDetectionFlags()
    {
        static std::vector<DetectionFlag> const flags{
            { L"SCSI_ATA_TRANSLATION (SAT)", L"USB", L"SAT", 1 },
            { L"I-O DATA", L"USB", L"IODATA", 1 },
            { L"Sunplus", L"USB", L"Sunplus", 1 },
            { L"Logitec", L"USB", L"Logitec", 1 },
            { L"Prolific", L"USB", L"Prolific", 1 },
            { L"JMicron", L"USB", L"JMicron", 1 },
            { L"Cypress", L"USB", L"Cypress", 1 },
            { L"ASMedia ASM1352R", L"USB", L"ASM1352R", 0 },
            { L"Realtek RTL9220DP", L"USB", L"RTL9220DP", 0 },
#ifdef JMICRON_USB_RAID_SUPPORT
            { L"JMicron JMS56X", L"Setting", L"JMS56X", 0 },
            { L"JMicron JMB39X", L"Setting", L"JMB39X", 0 },
            { L"JMicron JMS586 (Model 20bytes/Beta)", L"Setting", L"JMS586_20", 0 },
            { L"JMicron JMS586 (Model 40bytes/NewFW/Beta)", L"Setting", L"JMS586_40", 0 },
            { L"JMicron JMS59X", L"Setting", L"JMS59X", 0 },
#endif
            { L"USB Memory (SAT)", L"USB", L"UsbMemory", 0 },
            { L"SCSI_NVME_TRANSLATION (JMicron)", L"USB", L"NVMeJMicron", 1 },
            { L"SCSI_NVME_TRANSLATION (ASMedia/Phison)", L"USB", L"NVMeASMedia", 1 },
            { L"SCSI_NVME_TRANSLATION (Realtek)", L"USB", L"NVMeRealtek", 1 },
        };
        return flags;
    }

    struct Engine::Impl
    {
        CAtaSmart ata;
        mutable std::mutex mutex;
        std::wstring ini;
        bool powerOnUnitPending = false;
    };

    Engine::Engine() : m(std::make_unique<Impl>())
    {
    }

    Engine::~Engine() = default;

    // CDiskInfoDlg::OnInitDialog / CDiskInfoDlg::InitAta
    void Engine::Init(EngineOptions const& o, std::wstring const& ini)
    {
        std::lock_guard lock(m->mutex);
        ScopedCom com;

        auto& ata = m->ata;
        m->ini = ini;
        m->powerOnUnitPending = false;
        // The MFC dialog reads the inverted value and then toggles it in OnUsbSat() etc.
        auto on = [&ini](wchar_t const* section, wchar_t const* key, int defaultValue)
        {
            return GetPrivateProfileIntW(section, key, defaultValue, ini.c_str()) != 0;
        };
        ata.FlagUsbSat = on(L"USB", L"SAT", 1);
        ata.FlagUsbIodata = on(L"USB", L"IODATA", 1);
        ata.FlagUsbSunplus = on(L"USB", L"Sunplus", 1);
        ata.FlagUsbLogitec = on(L"USB", L"Logitec", 1);
        ata.FlagUsbProlific = on(L"USB", L"Prolific", 1);
        ata.FlagUsbJmicron = on(L"USB", L"JMicron", 1);
        ata.FlagUsbCypress = on(L"USB", L"Cypress", 1);
        ata.FlagUsbASM1352R = on(L"USB", L"ASM1352R", 0);
        ata.FlagUsbRealtek9220DP = on(L"USB", L"RTL9220DP", 0);
        ata.FlagUsbMemory = on(L"USB", L"UsbMemory", 0);
        ata.FlagUsbNVMeJMicron = on(L"USB", L"NVMeJMicron", 1);
        ata.FlagUsbNVMeASMedia = on(L"USB", L"NVMeASMedia", 1);
        ata.FlagUsbNVMeRealtek = on(L"USB", L"NVMeRealtek", 1);
        ata.FlagAMD_RC2 = on(L"Setting", L"AMD_RC2", 1);
        ata.FlagMegaRAID = on(L"Setting", L"MegaRAID", 1);
        ata.FlagIntelVROC = on(L"Setting", L"IntelVROC", 1);
#ifdef JMICRON_USB_RAID_SUPPORT
        ata.FlagUsbJMS56X = on(L"Setting", L"JMS56X", 0);
        ata.FlagUsbJMB39X = on(L"Setting", L"JMB39X", 0);
        ata.FlagUsbJMS586_20 = on(L"Setting", L"JMS586_20", 0);
        ata.FlagUsbJMS586_40 = on(L"Setting", L"JMS586_40", 0);
        ata.FlagUsbJMS59X = on(L"Setting", L"JMS59X", 0);
#endif
        ata.CsmiType = GetPrivateProfileIntW(L"Setting", L"CsmiType", A::CSMI_TYPE_ENABLE_AUTO, ini.c_str());
        ata.SetAtaPassThroughSmart(o.ataPassThroughSmart);

        BOOL workaroundHD204UI = GetPrivateProfileIntW(L"Workaround", L"HD204UI", 0, ini.c_str());
        BOOL workaroundAdataSsd = GetPrivateProfileIntW(L"Workaround", L"AdataSsd", 1, ini.c_str());
        BOOL changed = FALSE;
        ata.Init(o.useWmi, o.advancedDiskSearch, &changed, workaroundHD204UI, workaroundAdataSsd, o.hideNoSmartDisk, o.sortDriveLetter, o.hideRaidVolume);

        for (int i = 0; i < ata.vars.GetCount(); i++)
        {
            auto& v = ata.vars[i];
            LPCWSTR key = v.ModelSerial;
            int unitType = GetPrivateProfileIntFx(L"PowerOnUnit", key, -1, ini.c_str());
            if (unitType >= 0)
            {
                if (v.DetectedTimeUnitType == A::POWER_ON_MILLI_SECONDS)
                {
                    unitType = A::POWER_ON_MILLI_SECONDS;
                }
                else if (v.DetectedTimeUnitType == A::POWER_ON_10_MINUTES)
                {
                    unitType = A::POWER_ON_10_MINUTES;
                }
                v.MeasuredTimeUnitType = unitType;
                v.MeasuredPowerOnHours = ata.GetPowerOnHoursEx(i, unitType);
            }
            else if (v.PowerOnRawValue > 0)
            {
                m->powerOnUnitPending = true;
            }
            v.AlarmTemperature = GetPrivateProfileIntFx(L"AlarmTemperature", key, v.IsSsd ? 60 : 50, ini.c_str());
            v.AlarmHealthStatus = GetPrivateProfileIntFx(L"AlarmHealthStatus", key, 1, ini.c_str());
            v.Threshold05 = static_cast<WORD>(GetPrivateProfileIntFx(L"ThreasholdOfCaution05", key, 1, ini.c_str()));
            v.ThresholdC5 = static_cast<WORD>(GetPrivateProfileIntFx(L"ThreasholdOfCautionC5", key, 1, ini.c_str()));
            v.ThresholdC6 = static_cast<WORD>(GetPrivateProfileIntFx(L"ThreasholdOfCautionC6", key, 1, ini.c_str()));
            v.ThresholdFF = static_cast<WORD>(GetPrivateProfileIntFx(L"ThreasholdOfCautionFF", key, 10, ini.c_str()));
            v.DiskStatus = ata.CheckDiskStatus(i);
        }
    }

    bool Engine::PowerOnUnitPending() const
    {
        std::lock_guard lock(m->mutex);
        return m->powerOnUnitPending;
    }

    bool Engine::MeasurePowerOnUnit()
    {
        std::lock_guard lock(m->mutex);
        if (!m->powerOnUnitPending)
        {
            return false;
        }
        m->powerOnUnitPending = false;
        ScopedCom com;
        auto& ata = m->ata;
        if (!ata.MeasuredTimeUnit())
        {
            return false;
        }
        for (int i = 0; i < ata.vars.GetCount(); i++)
        {
            auto& v = ata.vars[i];
            v.MeasuredPowerOnHours = ata.GetPowerOnHoursEx(i, v.MeasuredTimeUnitType);
            WritePrivateProfileStringFx(L"PowerOnUnit", v.ModelSerial, std::to_wstring(v.MeasuredTimeUnitType).c_str(), m->ini.c_str());
        }
        return true;
    }

    // CDiskInfoDlg::Refresh
    std::vector<Change> Engine::Refresh()
    {
        std::lock_guard lock(m->mutex);
        ScopedCom com;
        std::vector<Change> changes;
        changes.reserve(m->ata.vars.GetCount());
        for (int i = 0; i < m->ata.vars.GetCount(); i++)
        {
            switch (m->ata.UpdateSmartInfo(i))
            {
            case A::SMART_STATUS_MAJOR_CHANGE: changes.push_back(Change::Major); break;
            case A::SMART_STATUS_MINOR_CHANGE: changes.push_back(Change::Minor); break;
            default: changes.push_back(Change::None); break;
            }
        }
        return changes;
    }

    void Engine::SetAtaPassThroughSmart(bool on)
    {
        std::lock_guard lock(m->mutex);
        m->ata.SetAtaPassThroughSmart(on);
    }

    int Engine::Count() const
    {
        std::lock_guard lock(m->mutex);
        return static_cast<int>(m->ata.vars.GetCount());
    }

    std::vector<DiskSummary> Engine::Summaries(ViewOptions const& o, Language const& lang) const
    {
        std::lock_guard lock(m->mutex);
        auto const count = m->ata.vars.GetCount();
        std::vector<DiskSummary> summaries;
        summaries.reserve(count);
        for (INT_PTR i = 0; i < count; i++)
        {
            auto const& v = m->ata.vars[i];
            DiskSummary s;
            s.model = Str(v.Model);
            s.status = FromDiskStatus(v.DiskStatus);
            s.statusText = StatusText(s.status, lang);
            if (v.Life >= 0)
            {
                s.statusText += Fmt(L" (%d %%)", v.Life);
            }
            s.temperature = TemperatureText(v.Temperature, o.fahrenheit);
            s.temperatureStatus = TemperatureStatus(v);
            s.driveLetters = Str(v.DriveMap);
            summaries.push_back(std::move(s));
        }
        return summaries;
    }

    // CDiskInfoDlg::ChangeDisk + CDiskInfoDlg::UpdateListCtrl
    static DiskDetails BuildDetails(Info const& v, ViewOptions const& o, Language const& lang)
    {
        DiskDetails d;
        std::wstring unknown = lang.Get(L"Dialog", L"UNKNOWN");

        d.health = FromDiskStatus(v.DiskStatus);
        d.healthText = StatusText(d.health, lang);
        if (v.Life >= 0)
        {
            d.healthText += Fmt(L"\n%d %%", v.Life);
        }
        d.healthReason = DiskStatusReason(v, lang);

        d.temperature = TemperatureText(v.Temperature, o.fahrenheit);
        d.temperatureStatus = TemperatureStatus(v);
        for (int j = 0; j < 8; j++)
        {
            if (v.TemperatureNVMe[j] > -270)
            {
                d.temperatureTooltip += lang.Get(L"SmartNVMe", std::to_wstring(j + 12).c_str()) + L": " + TemperatureText(v.TemperatureNVMe[j], o.fahrenheit) + L"\r\n";
            }
        }
        TrimRight(d.temperatureTooltip);

        d.driveMap = Str(v.DriveMap);
        d.driveLetterMap = v.DriveLetterMap;
        d.serialNumber = o.hideSerialNumber ? Mask(v.SerialNumber) : Str(v.SerialNumber);
        d.firmware = Str(v.FirmwareRev);

        d.powerOnCount = v.PowerOnCount > 0 ? Fmt(L"%d %s", v.PowerOnCount, lang.Get(L"Dialog", L"POWER_ON_COUNT_UNIT").c_str()) : unknown;

        int const powerOnHours = v.MeasuredPowerOnHours > 0 ? v.MeasuredPowerOnHours : v.DetectedPowerOnHours;
        DWORD const timeUnitType = v.MeasuredPowerOnHours > 0 ? v.MeasuredTimeUnitType : v.DetectedTimeUnitType;
        if (powerOnHours >= 0)
        {
            bool maybeMinutes = timeUnitType == A::POWER_ON_MINUTES && v.IsMaxtorMinute;
            std::wstring hoursUnit = lang.Get(L"Dialog", L"POWER_ON_HOURS_UNIT");
            int years = powerOnHours / (365 * 24);
            int days = (powerOnHours - 365 * 24 * years) / 24;
            int hours = powerOnHours % 24;
            if (years > 0)
            {
                d.powerOnHoursTooltip = Fmt(L"%d %s %d %s %d %s%s", years, lang.Get(L"Dialog", L"POWER_ON_YEARS_UNIT").c_str(),
                    days, lang.Get(L"Dialog", L"POWER_ON_DAYS_UNIT").c_str(), hours, hoursUnit.c_str(), maybeMinutes ? L" (?)" : L"");
            }
            else
            {
                d.powerOnHoursTooltip = Fmt(L"%d %s %d %s%s", days, lang.Get(L"Dialog", L"POWER_ON_DAYS_UNIT").c_str(),
                    hours, hoursUnit.c_str(), maybeMinutes ? L" (?)" : L"");
            }
            d.powerOnHours = Fmt(L"%d%s%s", powerOnHours, maybeMinutes ? L"?" : L" ", hoursUnit.c_str());
        }
        else
        {
            d.powerOnHours = unknown;
        }

        if (v.HostReads >= 0)
        {
            d.field1 = { lang.Get(L"Dialog", L"TOTAL_HOST_READS"), Fmt(L"%d GB", v.HostReads), SizeTooltip(v.HostReads) };
        }
        else if (v.BufferSize == 0xFFFF * 512)
        {
            d.field1 = { lang.Get(L"Dialog", L"BUFFER_SIZE"), L">= 32 MB", L"" };
        }
        else if (v.BufferSize > 0)
        {
            d.field1 = { lang.Get(L"Dialog", L"BUFFER_SIZE"), Fmt(L"%d KB", v.BufferSize / 1024), L"" };
        }
        else
        {
            d.field1 = { L"----", L"----", L"" };
        }

        if (v.HostWrites >= 0)
        {
            d.field2 = { lang.Get(L"Dialog", L"TOTAL_HOST_WRITES"), Fmt(L"%d GB", v.HostWrites), SizeTooltip(v.HostWrites) };
        }
        else if (v.NvCacheSize > 0)
        {
            d.field2 = { lang.Get(L"Dialog", L"NV_CACHE_SIZE"), Fmt(L"%d MB", static_cast<DWORD>(v.NvCacheSize / 1024 / 1024)), L"" };
        }
        else
        {
            d.field2 = { L"----", L"----", L"" };
        }

        if (v.NandWrites >= 0)
        {
            d.field3 = { lang.Get(L"Dialog", L"TOTAL_NAND_WRITES"), Fmt(L"%d GB", v.NandWrites), SizeTooltip(v.NandWrites) };
        }
        else if (v.GBytesErased >= 0)
        {
            d.field3 = { lang.Get(L"SmartSandForce", L"64"), Fmt(L"%d GB", v.GBytesErased), L"" };
        }
        else if (v.NominalMediaRotationRate == 1)
        {
            d.field3 = { lang.Get(L"Dialog", L"ROTATION_RATE"), L"---- (SSD)", L"" };
        }
        else if (v.NominalMediaRotationRate > 0)
        {
            d.field3 = { lang.Get(L"Dialog", L"ROTATION_RATE"), Fmt(L"%d RPM", v.NominalMediaRotationRate), L"" };
        }
        else
        {
            d.field3 = { L"----", L"----", L"" };
        }

        if (!(v.CurrentTransferMode.IsEmpty() && v.MaxTransferMode.IsEmpty()))
        {
            d.transferMode = Str(v.CurrentTransferMode) + L" | " + Str(v.MaxTransferMode);
        }
        d.interfaceName = Str(v.Interface);
        d.standard = v.MinorVersion.IsEmpty() ? Str(v.MajorVersion) : Str(v.MajorVersion) + L" | " + Str(v.MinorVersion);

        if (v.IsNVMe)
        {
            d.featuresTooltip = L"S.M.A.R.T.: Self-Monitoring, Analysis and Reporting Technology\nTRIM: Trim function of DATA SET MANAGEMENT command\nVolatileWriteCache: Volatile Write Cache Present";
        }
        else
        {
            d.featuresTooltip = L"S.M.A.R.T.: Self-Monitoring, Analysis and Reporting Technology\nAPM: Advanced Power Management\nAAM: Automatic Acoustic Management\nNCQ: Native Command Queuing\nTRIM: Trim function of DATA SET MANAGEMENT command\nDevSleep: Device Sleep\nStreaming: Streaming Feature Set\nGPL: General Purpose Log";
        }
        std::pair<BOOL, wchar_t const*> const features[] = {
            { v.IsSmartSupported, L"S.M.A.R.T." }, { v.IsApmSupported, L"APM" }, { v.IsAamSupported, L"AAM" },
            { v.IsNcqSupported, L"NCQ" }, { v.IsTrimSupported, L"TRIM" }, { v.IsDeviceSleepSupported, L"DevSleep" },
            { v.IsStreamingSupported, L"Streaming" }, { v.IsGplSupported, L"GPL" }, { v.IsVolatileWriteCachePresent, L"VolatileWriteCache" },
        };
        for (auto const& [supported, name] : features)
        {
            if (supported)
            {
                d.features += (d.features.empty() ? L"" : L", ") + std::wstring(name);
            }
        }

        d.modelCapacity = Str(v.Model) + L" : " + Capacity(v, lang);
        d.modelTooltip = d.modelCapacity + L"\r\n" + Str(v.Enclosure);

        // Column widths from CDiskInfoDlg::RebuildListHeader
        if (v.DiskVendorId == A::SSD_VENDOR_NVME || v.DiskVendorId == A::SSD_VENDOR_INDILINX)
        {
            d.showCurrent = d.showWorst = d.showThreshold = false;
        }
        else if (v.DiskVendorId == A::SSD_VENDOR_JMICRON && v.IsRawValues8)
        {
            d.showWorst = d.showThreshold = false;
        }

        for (DWORD j = 0; j < v.AttributeCount; j++)
        {
            auto const& a = v.Attribute[j];
            if (a.Id == 0x00 || a.Id == 0xFF)
            {
                continue;
            }
            AttributeRow row;
            row.status = AttributeStatus(v, j);
            row.id = Fmt(L"%02X", a.Id);
            row.name = lang.AttributeName(v.SmartKeyName.GetString(), row.id, o.smartEnglish);
            if (v.DiskVendorId == A::SSD_VENDOR_NVME || v.DiskVendorId == A::SSD_VENDOR_INDILINX)
            {
                row.current = row.worst = row.threshold = L"---";
            }
            else if (v.DiskVendorId == A::SSD_VENDOR_JMICRON && v.IsRawValues8)
            {
                row.current = std::to_wstring(a.CurrentValue);
                row.worst = row.threshold = L"---";
            }
            else
            {
                row.current = std::to_wstring(a.CurrentValue);
                row.worst = std::to_wstring(a.WorstValue);
                row.threshold = v.IsThresholdCorrect ? std::to_wstring(v.Threshold[j].ThresholdValue) : L"---";
            }
            row.raw = RawText(RawBytes(v, a), o.rawValues);
            d.attributes.push_back(std::move(row));
        }
        return d;
    }

    std::optional<DiskDetails> Engine::Details(int index, ViewOptions const& o, Language const& lang) const
    {
        std::lock_guard lock(m->mutex);
        if (index < 0 || index >= m->ata.vars.GetCount())
        {
            return std::nullopt;
        }
        return BuildDetails(m->ata.vars[index], o, lang);
    }

    // Based on CDiskInfoDlg::SaveText
    std::wstring Engine::Report(ViewOptions const& o, Language const& lang) const
    {
        std::wstring text;
        text += L"----------------------------------------------------------------------------\r\n";
        text += std::wstring(L"CrystalDiskInfo ") + PRODUCT_VERSION + L" (C) " + PRODUCT_COPY_YEAR + L" hiyohiyo\r\n";
        text += L"                                Crystal Dew World: https://crystalmark.info/\r\n";
        text += L"----------------------------------------------------------------------------\r\n\r\n";

        ScopedCom com;
        CString osFullName, osName, osVersion, osArchitecture;
        GetOsName(osFullName, osName, osVersion, osArchitecture);
        SYSTEMTIME st{};
        GetLocalTime(&st);
        text += L"    OS : " + Str(osFullName) + L"\r\n";
        text += Fmt(L"  Date : %04d/%02d/%02d %d:%02d:%02d\r\n\r\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

        std::lock_guard lock(m->mutex);
        int const count = static_cast<int>(m->ata.vars.GetCount());
        text += L"-- Controller Map ----------------------------------------------------------\r\n";
        text += Str(m->ata.m_ControllerMap);
        text += L"\r\n-- Disk List ---------------------------------------------------------------\r\n";
        for (int i = 0; i < count; i++)
        {
            auto const& v = m->ata.vars[i];
            text += v.TotalDiskSize >= 1000 ? Fmt(L" (%02d) %s : %.1f GB", i + 1, v.Model.GetString(), v.TotalDiskSize / 1000.0)
                                            : Fmt(L" (%02d) %s : %d MB", i + 1, v.Model.GetString(), v.TotalDiskSize);
            if (v.PhysicalDriveId < 0)
            {
                text += Fmt(L" [X/%d/%d, %s]", v.ScsiPort, v.ScsiTargetId, v.CommandTypeString.GetString());
            }
            else if (v.ScsiPort < 0)
            {
                text += Fmt(L" [%d/X/X, %s]", v.PhysicalDriveId, v.CommandTypeString.GetString());
                if (v.UsbVendorId > 0 && v.UsbProductId > 0)
                {
                    text += Fmt(L" (V=%04X, P=%04X)", v.UsbVendorId, v.UsbProductId);
                }
            }
            else
            {
                text += Fmt(L" [%d/%d/%d, %s]", v.PhysicalDriveId, v.ScsiPort, v.ScsiTargetId, v.CommandTypeString.GetString());
            }
            if (!v.SsdVendorString.IsEmpty())
            {
                text += L" - " + Str(v.SsdVendorString);
            }
            text += L"\r\n";
        }
        text += L"\r\n";

        ViewOptions reportOptions = o;
        reportOptions.rawValues = 0;
        for (int i = 0; i < count; i++)
        {
            auto const& v = m->ata.vars[i];
            DiskDetails d = BuildDetails(v, reportOptions, lang);
            std::wstring health = d.healthText;
            for (auto& c : health)
            {
                if (c == L'\n')
                {
                    c = L' ';
                }
            }
            auto field = [&text](wchar_t const* label, std::wstring const& value)
            {
                text += Fmt(L"%16s : %s\r\n", label, value.c_str());
            };
            text += L"----------------------------------------------------------------------------\r\n";
            text += Fmt(L" (%02d) %s\r\n", i + 1, d.modelCapacity.c_str());
            text += L"----------------------------------------------------------------------------\r\n";
            field(L"Firmware", d.firmware);
            field(L"Serial Number", d.serialNumber);
            field(L"Interface", d.interfaceName);
            field(L"Standard", d.standard);
            field(L"Transfer Mode", d.transferMode);
            field(L"Power On Hours", d.powerOnHours);
            field(L"Power On Count", d.powerOnCount);
            for (LabeledValue const* f : { &d.field1, &d.field2, &d.field3 })
            {
                if (f->label != L"----")
                {
                    field(f->label.c_str(), f->value);
                }
            }
            field(L"Temperature", d.temperature);
            field(L"Health Status", health);
            field(L"Features", d.features);
            field(L"Drive Letter", d.driveMap);
            text += L"\r\n-- S.M.A.R.T. --------------------------------------------------------------\r\n";
            if (!d.showCurrent)
            {
                text += L"ID RawValues(7) Attribute Name\r\n";
                for (auto const& row : d.attributes)
                {
                    text += row.id + L" " + row.raw + L" " + row.name + L"\r\n";
                }
            }
            else
            {
                text += L"ID Cur Wor Thr RawValues(6) Attribute Name\r\n";
                for (auto const& row : d.attributes)
                {
                    text += Fmt(L"%s %3s %3s %3s %s %s\r\n", row.id.c_str(), row.current.c_str(), row.worst.c_str(), row.threshold.c_str(), row.raw.c_str(), row.name.c_str());
                }
            }
            text += L"\r\n";
            text += Dump(v, o.hideSerialNumber);
        }
        return text;
    }
}
