// probe_ptp_hid.cpp —— 一次性探针：枚举 HID 设备，打印 Precision Touchpad
// （Digitizer / Touch Pad，usage page 0x0D usage 0x05）的输入 value caps。
// 目的：确认这个触摸板是否上报 Contact Count（usage 0x54），以及它的
// ReportID / LinkCollection / 位宽，好让 Dock 直接读"接触状态"来判断抬手，
// 而不是靠"多久没有滚轮事件"猜。
//
// 构建（在 Visual Studio 环境里）：
//   cl /nologo /EHsc /std:c++17 probe_ptp_hid.cpp /Fe:bin\ptp_probe.exe ^
//      /link setupapi.lib hid.lib
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>

#include <cstdio>
#include <string>
#include <vector>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

static const char* UsageName(USAGE u) {
    switch (u) {
        case 0x30: return "X";
        case 0x31: return "Y";
        case 0x32: return "Z";
        case 0x42: return "TipSwitch";
        case 0x47: return "Confidence";
        case 0x48: return "Width";
        case 0x49: return "Height";
        case 0x51: return "ContactId";
        case 0x54: return "ContactCount";
        case 0x55: return "ContactCountMax";
        case 0x56: return "ScanTime";
        case 0x5D: return "Azimuth";
        case 0x5E: return "Altitude";
        default: return "";
    }
}

// 自检：用 HidP_SetUsageValue 造一份"接触数=2"的输入报告，再用
// HidP_GetUsageValue 读回。验证 Dock 里那套调用（report 缓冲含 ReportID、
// linkCollection=0、usage 0x0D:0x0054）确实能取到接触数 —— 不需要真的摸
// 触摸板，也能确认解析口径没写错。
static bool SelfTestContactCount(PHIDP_PREPARSED_DATA pp, const HIDP_CAPS& caps) {
    const USHORT len = caps.InputReportByteLength;
    if (len < 2) {
        std::printf("   [selftest] 没有输入报告长度，跳过\n");
        return false;
    }
    std::vector<BYTE> report(len, 0);
    report[0] = 0x54;  // 本机触摸板的 ReportID（见上面的 caps 输出）
    NTSTATUS st = HidP_SetUsageValue(HidP_Input, 0x0D, 0, 0x54, 2, pp,
                                     reinterpret_cast<PCHAR>(report.data()), len);
    if (st != HIDP_STATUS_SUCCESS) {
        std::printf("   [selftest] SetUsageValue 失败 status=0x%X\n", st);
        return false;
    }
    ULONG back = 0;
    st = HidP_GetUsageValue(HidP_Input, 0x0D, 0, 0x54, &back, pp,
                            reinterpret_cast<PCHAR>(report.data()), len);
    if (st != HIDP_STATUS_SUCCESS) {
        std::printf("   [selftest] GetUsageValue 失败 status=0x%X\n", st);
        return false;
    }
    std::printf("   [selftest] 写入 2 → 读回 %lu  %ls\n", back,
                back == 2 ? "OK" : "MISMATCH");
    return back == 2;
}

int main(int argc, char** argv) {
    int rc = 0;
    const bool selfTest = (argc > 1 && std::string(argv[1]) == "--selftest");
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO devs = SetupDiGetClassDevsW(&guid, nullptr, nullptr,
                                         DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devs == INVALID_HANDLE_VALUE) {
        std::printf("SetupDiGetClassDevs failed: %lu\n", GetLastError());
        return 1;
    }

    for (DWORD i = 0;; ++i) {
        SP_DEVICE_INTERFACE_DATA did{};
        did.cbSize = sizeof(did);
        if (!SetupDiEnumDeviceInterfaces(devs, nullptr, &guid, i, &did)) break;

        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(devs, &did, nullptr, 0, &need, nullptr);
        if (!need) continue;
        std::vector<BYTE> buf(need);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(devs, &did, detail, need, nullptr, nullptr)) {
            continue;
        }

        HANDLE h = CreateFileW(detail->DevicePath, 0,   // 0 = 只查询能力，HID 推荐写法
                               FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;

        PHIDP_PREPARSED_DATA pp = nullptr;
        HIDP_CAPS caps{};
        if (HidD_GetPreparsedData(h, &pp) && HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS) {
            // 只看 Digitizer（触摸板/触摸屏），其他设备一律跳过
            if (caps.UsagePage == 0x0D) {
                std::printf("== %ls\n", detail->DevicePath);
                std::printf("   usage=%04X:%04X  inLen=%u  outLen=%u  featLen=%u  "
                            "valueCaps=%u  buttonCaps=%u  linkCollections=%u\n",
                            caps.UsagePage, caps.Usage, caps.InputReportByteLength,
                            caps.OutputReportByteLength, caps.FeatureReportByteLength,
                            caps.NumberInputValueCaps, caps.NumberInputButtonCaps,
                            caps.NumberLinkCollectionNodes);

                USHORT n = caps.NumberInputValueCaps;
                if (n) {
                    std::vector<HIDP_VALUE_CAPS> v(n);
                    if (HidP_GetValueCaps(HidP_Input, v.data(), &n, pp) == HIDP_STATUS_SUCCESS) {
                        for (USHORT k = 0; k < n; ++k) {
                            const auto& c = v[k];
                            // HIDP_VALUE_CAPS 把 Usage 放在 union 里：
                            // 连续区间用 u.Range.UsageMin，单值用 u.NotRange.Usage
                            const USAGE usage =
                                c.IsRange ? c.Range.UsageMin : c.NotRange.Usage;
                            std::printf("   value page=%04X usage=%04X %-16s report=%u "
                                        "link=%u bits=%u count=%u logical=%ld..%ld\n",
                                        c.UsagePage, usage, UsageName(usage),
                                        c.ReportID, c.LinkCollection, c.BitSize,
                                        c.ReportCount, c.LogicalMin, c.LogicalMax);
                        }
                    }
                }

                // 按钮类字段（Tip Switch 0x42 / Confidence 0x47 / In Range 0x32
                // 等都在 button caps 里，不在 value caps 里 —— 这正是上一版漏读
                // 的部分：每根手指的"抬起"由 Tip Switch 表达）。
                USHORT bn = caps.NumberInputButtonCaps;
                if (bn) {
                    std::vector<HIDP_BUTTON_CAPS> b(bn);
                    if (HidP_GetButtonCaps(HidP_Input, b.data(), &bn, pp) ==
                        HIDP_STATUS_SUCCESS) {
                        for (USHORT k = 0; k < bn; ++k) {
                            const auto& c = b[k];
                            const USAGE usage =
                                c.IsRange ? c.Range.UsageMin : c.NotRange.Usage;
                            std::printf("   button page=%04X usage=%04X report=%u link=%u "
                                        "count=%u bitField=0x%04X\n",
                                        c.UsagePage, usage, c.ReportID,
                                        c.LinkCollection, c.ReportCount,
                                        c.BitField);
                        }
                    }
                }

                ULONG ln = caps.NumberLinkCollectionNodes;
                if (ln) {
                    std::vector<HIDP_LINK_COLLECTION_NODE> nodes(ln);
                    if (HidP_GetLinkCollectionNodes(nodes.data(), &ln, pp) ==
                        HIDP_STATUS_SUCCESS) {
                        for (ULONG k = 0; k < ln; ++k) {
                            std::printf("   link[%lu] page=%04X usage=%04X parent=%u children=%u\n",
                                        k, nodes[k].LinkUsagePage, nodes[k].LinkUsage,
                                        nodes[k].Parent, nodes[k].NumberOfChildren);
                        }
                    }
                }
                if (selfTest && caps.UsagePage == 0x0D && caps.Usage == 0x05) {
                    if (!SelfTestContactCount(pp, caps)) rc = 2;
                }
            }
        }
        if (pp) HidD_FreePreparsedData(pp);
        CloseHandle(h);
    }
    SetupDiDestroyDeviceInfoList(devs);
    return rc;
}
