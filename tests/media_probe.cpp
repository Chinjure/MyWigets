// media_probe.cpp —— 诊断工具：列出系统 SMTC 媒体会话与 Core Audio 应用会话
// 用途：调「应用音量面板里的每个应用 播放/暂停/上一个/下一个」时，确认
//       AUMID、播放状态、可用控件，以及它和音频会话的 exe 能否对上。
// 构建：见 tests/media_probe.ps1（或 build_new.ps1 同款 VsDevCmd 环境）
#include <windows.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <wrl/client.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Media.Control.h>

#include <cstdio>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace wmc = winrt::Windows::Media::Control;

static std::wstring ProcessPath(DWORD pid) {
    if (!pid) return L"";
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return L"";
    wchar_t buf[1024] = {};
    DWORD n = 1024;
    std::wstring out;
    if (QueryFullProcessImageNameW(h, 0, buf, &n) && n) out.assign(buf, n);
    CloseHandle(h);
    return out;
}

static const wchar_t* StatusName(wmc::GlobalSystemMediaTransportControlsSessionPlaybackStatus s) {
    using S = wmc::GlobalSystemMediaTransportControlsSessionPlaybackStatus;
    switch (s) {
    case S::Closed: return L"Closed";
    case S::Opened: return L"Opened";
    case S::Changing: return L"Changing";
    case S::Stopped: return L"Stopped";
    case S::Playing: return L"Playing";
    case S::Paused: return L"Paused";
    default: return L"?";
    }
}

int wmain(int argc, wchar_t** argv) {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool doToggle = argc > 1 && wcscmp(argv[1], L"toggle") == 0;
    const bool doNext = argc > 1 && wcscmp(argv[1], L"next") == 0;

    std::wprintf(L"==== SMTC sessions ====\n");
    try {
        auto mgr = wmc::GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
        auto sessions = mgr.GetSessions();
        std::wprintf(L"count=%u\n", sessions.Size());
        if ((doToggle || doNext) && sessions.Size() > 0) {
            auto s0 = sessions.GetAt(0);
            bool ok = false;
            if (doToggle) ok = s0.TryTogglePlayPauseAsync().get();
            if (doNext) ok = s0.TrySkipNextAsync().get();
            std::wprintf(L"command ok=%d after=%s\n", ok ? 1 : 0,
                         StatusName(s0.GetPlaybackInfo().PlaybackStatus()));
        }
        for (uint32_t i = 0; i < sessions.Size(); ++i) {
            auto s = sessions.GetAt(i);
            std::wstring aumid = s.SourceAppUserModelId().c_str();
            std::wstring appName;
            try {
                auto ai = winrt::Windows::ApplicationModel::AppInfo::GetFromAppUserModelId(
                    s.SourceAppUserModelId());
                appName = ai.DisplayInfo().DisplayName().c_str();
            } catch (winrt::hresult_error const& e) {
                appName = L"<AppInfo failed 0x";
                wchar_t hex[16] = {};
                swprintf_s(hex, L"%08X>", static_cast<unsigned>(e.code()));
                appName += hex;
            } catch (...) {
                appName = L"<AppInfo failed>";
            }
            std::wstring title, artist;
            try {
                auto props = s.TryGetMediaPropertiesAsync().get();
                if (props) {
                    title = props.Title().c_str();
                    artist = props.Artist().c_str();
                }
            } catch (...) {
            }
            auto info = s.GetPlaybackInfo();
            auto ctl = info.Controls();
            std::wprintf(
                L"[%u] aumid=%s appName=%s\n    status=%s title=%s artist=%s\n"
                L"    controls: play=%d pause=%d toggle=%d prev=%d next=%d\n",
                i, aumid.c_str(), appName.c_str(), StatusName(info.PlaybackStatus()),
                title.c_str(), artist.c_str(), ctl.IsPlayEnabled(),
                ctl.IsPauseEnabled(), ctl.IsPlayPauseToggleEnabled(),
                ctl.IsPreviousEnabled(), ctl.IsNextEnabled());
        }
    } catch (winrt::hresult_error const& e) {
        std::wprintf(L"SMTC failed: 0x%08X %s\n", static_cast<unsigned>(e.code()),
                     e.message().c_str());
    } catch (...) {
        std::wprintf(L"SMTC failed: unknown\n");
    }

    std::wprintf(L"\n==== Core Audio sessions ====\n");
    ComPtr<IMMDeviceEnumerator> devEnum;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                                   CLSCTX_ALL, IID_PPV_ARGS(&devEnum)))) {
        ComPtr<IMMDevice> dev;
        if (SUCCEEDED(devEnum->GetDefaultAudioEndpoint(eRender, eConsole, &dev))) {
            void* raw = nullptr;
            if (SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL,
                                        nullptr, &raw))) {
                ComPtr<IAudioSessionManager2> mgr;
                mgr.Attach(static_cast<IAudioSessionManager2*>(raw));
                ComPtr<IAudioSessionEnumerator> e;
                if (SUCCEEDED(mgr->GetSessionEnumerator(&e))) {
                    int n = 0;
                    e->GetCount(&n);
                    std::wprintf(L"count=%d\n", n);
                    for (int i = 0; i < n; ++i) {
                        ComPtr<IAudioSessionControl> c;
                        if (FAILED(e->GetSession(i, &c))) continue;
                        ComPtr<IAudioSessionControl2> c2;
                        if (FAILED(c->QueryInterface(IID_PPV_ARGS(&c2)))) continue;
                        DWORD pid = 0;
                        c2->GetProcessId(&pid);
                        AudioSessionState st = AudioSessionStateExpired;
                        c->GetState(&st);
                        std::wstring path = ProcessPath(pid);
                        std::wprintf(L"[%d] pid=%lu state=%d exe=%s\n", i, pid,
                                     static_cast<int>(st), path.c_str());
                    }
                }
            }
        }
    }
    return 0;
}
