// DesktopDock - 类 macOS 26 Dock 栏（独立程序，与桌面套件其他组件风格一致）
//
// 功能：
//   1. 屏幕底部居中的一条毛玻璃质感底栏（GDI+ 逐像素透明 + 圆角），
//      悬停时图标以 macOS 风格放大（高斯衰减影响邻近图标，弹性动画）
//   2. 左侧为「固定」应用：支持拖入 .exe/.lnk 固定、右键取消固定；
//      固定区图标支持按住拖动重排（行内留出插入空位 + 落位幽灵，
//      松手后按插入位更新顺序），顺序持久化到注册表 HKCU\Software\DesktopSuite\Dock
//   3. 右侧（分隔线之后）为「正在运行」的应用：
//      - 顶层窗口按进程 exe 分组（UWP 窗口穿透 ApplicationFrameHost 取真实宿主）
//   4. 特别要求：托盘图标中的第三方应用视同打开状态 ——
//      Win11 新任务栏的托盘已 XAML 化（Shell_TrayWnd 下已无 ToolbarWindow32，
//      也无 NotifyIconOverflowWindow），托盘归属无法再用 TB_GETBUTTON/TRAYDATA
//      读出。因此改为读取注册表 HKCU\Control Panel\NotifyIconSettings：
//      系统把每个登记过的托盘图标的 ExecutablePath 持久化在此。与当前存活进程
//      列表求交集：已登记托盘 ∩ 进程存活 − Windows 自带组件 − 本套件自身，
//      即「现在正以托盘形式驻留的第三方程序」。这类程序即使没有任何可见窗口，
//      也出现在 Dock 运行区并带运行圆点；纯后台静默项可右键隐藏，隐藏清单
//      持久化在 %APPDATA%\DesktopSuite\Dock\hidden_apps.txt（右键菜单可打开，
//      删掉应用名称或整行即恢复显示，保存后立即生效）。
//      存活判定要排除 Chromium/Electron 应用主进程退出后残留的
//      --type=renderer/utility 辅助进程（它们与主程序共用 exe 路径），
//      否则“已经关掉的应用”会一直被显示成仍在运行（网易云音乐实测）。
//   5. 点击行为：所有应用共用同一套“任务栏切换”语义 —— 已经是当前聚焦应用
//      （系统前台 / 顶栏目标）时 最小化全部窗口；不是聚焦应用时 打开它的
//      全部主窗口（最小化的一次性恢复）并把前台与顶栏都切过去，绝不反过来
//      把后台应用窗口收走。托盘图标驻留应用只在“已聚焦且存在未最小化窗口”
//      时最小化；没有可显示的窗口（全部最小化/隐藏、纯托盘驻留）时点击其
//      系统托盘图标（TrayList 方式），窗口显示/隐藏交给应用自己的托盘处理器；
//      未运行的应用正常启动；
//      启动时有 macOS 风格弹跳动画直到应用出现；中键关闭该应用全部窗口
//   6. 自动收起开关（空白区/图标右键菜单，注册表持久化）：光标离开 Dock
//      即收起到屏幕底边，触碰下缘触发条展开；开启期间与顶栏联动 ——
//      Dock 展开时顶栏与 Dock 一样置顶（不被应用窗口覆盖），Dock 收起时
//      顶栏恢复桌面层（只在桌面显示、被应用窗口覆盖）；关闭自动收起时
//      顶栏行为不变（默认桌面层）
//   7. 全屏应用让位（游戏全屏 / 全屏视频 / 演示模式）：前台出现铺满显示器
//      的应用时，Dock 立即完全滑出并隐藏窗口、屏蔽下缘触发条与屏幕角部
//      隐形按钮（低层鼠标钩子全程放行，不吞任何点击），宿主托盘同时忽略
//      Dock 开关热键（见 mywigets_main.cpp）；全屏退出后自动恢复常驻。
//      判定口径见 fullscreen_guard.h（几何 + SHQueryUserNotificationState）。
//   8. 「保持顶栏」模式（右键菜单 / 宿主托盘菜单勾选，注册表持久化，
//      语义与几何见 keep_top.h）：本进程是工作区的唯一写入者 ——
//        开启：工作区顶部让出顶栏高度（最大化窗口只填顶栏以下）；
//              自动收起关闭（Dock 常驻可见）时再让出 Dock 所在高度带，
//              最大化窗口底边停在 Dock 顶边之上；
//              自动收起开启时不预留（Dock 收在屏幕外，窗口填满到屏幕底）。
//        关闭：工作区恢复整屏。
//      切换时会把「已最大化」的窗口重排到新工作区（实测直接改工作区系统
//      不会动它们，且对最大化窗口 SetWindowPos 会被弹回，唯一有效顺序是
//      SW_RESTORE → SetWindowPos → SW_MAXIMIZE）。
//      Dock 自身的贴底摆放/命中判定一律以整幅画面为准（不是工作区），
//      否则会被自己预留出来的空间顶上去（越让越高的正反馈）。
//   9. 后台应用挂起（默认关闭，右键菜单开启）：窗口全部最小化或纯托盘
//      驻留（没有可见窗口）的应用，一旦不再处于顶栏焦点，就暂停它的全部
//      进程（NtSuspendProcess）；还有可见且未最小化窗口的应用保持正常运行。
//      进程归属优先用“每应用一个 Job Object”的沙箱：启动时把主进程放进
//      Job（LaunchItem 的 ShellExecuteEx 句柄 / AdoptProcess），之后它
//      创建的所有后代 —— 无论 exe 落在安装目录、%TEMP% 还是更新目录，
//      也无论父进程是否已经退出 —— 都自动留在 Job 里，挂起时整组冻结；
//      Job 不可用时退回“同一 exe + 跨目录后代”的快照选择（见
//      app_suspend.h）。重新聚焦/交互时恢复。单个应用可在图标右键菜单
//      勾选「不暂停此应用」永久豁免。离开焦点有 1.2s 宽限，交互/关闭
//      前先恢复，正常退出/组件重启时恢复全部；挂起表持久化，Dock 被强杀后
//      下次启动恢复。
//      最小化窗口仍会出现在 Alt+Tab 里，冻结后切过去会卡死：因此顶栏键盘
//      钩子的提前触发/Alt 松开、系统 SWITCHSTART/SWITCHEND、以及 Win11
//      “任务切换” XAML 窗口的显示/隐藏（触摸板左右轻扫切换应用也走它，
//      不产生键盘事件）都会在激活前恢复目标及其余仍拥有可见窗口的挂起
//      应用，并在切换期间/落定期禁止重新挂起；纯托盘应用没有窗口、不会
//      成为 Alt+Tab 目标，保持挂起。
//  10. 关闭后清理（默认关闭，右键菜单开启）：固定第三方应用一旦
//      没有可见/最小化窗口、也没有存活托盘图标，就在 5s 宽限后一次性
//      结束全部可归因进程（精确/Job/后代/窄安装根/服务后代），并停止
//      应用私有服务源头。只在窗口/托盘状态迁移、用户关闭、启动 30s
//      sweep 或手动动作时触发；没有周期轮询、没有 kill-retry 循环。
//      「不暂停此应用」只影响挂起，不影响清理。详见 app_cleanup.h。
//  11. 应用服务守护（默认关闭，右键菜单安装/开启）：通过一次性安装的
//      最高权限计划任务 broker，在应用关闭后停止并临时禁用其私有服务，
//      应用重新打开时恢复原启动类型并视情况 StartService。broker 不常驻、
//      不轮询；请求由 Dock 写文件 + schtasks /run 触发。
//
// 日志写入 ..\logs\dock.log

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <commoncontrols.h>  // IImageList 完整定义（Jumbo 图标列表）
#include <propsys.h>         // System.Link.TargetParsingPath（广告式 lnk 解析）
#include <dwmapi.h>
#include <UIAutomationClient.h>  // Win11 XAML 托盘图标触发（UIA Invoke）
#include <wrl/client.h>          // TrayList 同款 ComPtr 托盘枚举/点击
#include <tlhelp32.h>
#include <hidsdi.h>   // 触控板接触状态：RawInput HID + HidP 解析（见「滑动切换」）
#include <hidpi.h>    // HIDP_VALUE_CAPS / HidP_GetUsageValue（Contact Count）
#include <objidl.h>  // GDI+ 需要 IStream 等 COM 类型，先于 gdiplus.h 包含
#include <gdiplus.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <deque>
#include <functional>  // 托盘 UIA 树遍历递归（std::function）
#include <memory>      // 清理结果在 worker/UI 线程间传递
#include <mutex>    // std::once_flag：托盘注册表监听线程每进程仅建一次
#include <new>      // 组件重启时 placement-new 重建 g_state
#include <share.h>   // _SH_DENYNO：日志允许外部同时读取
#include <string>
#include <thread>    // 关闭应用的后台等待线程（UI 不阻塞）
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "app_suspend.h"      // 后台应用挂起（进程归属 + 挂起/恢复）
#include "app_cleanup.h"      // 可见关闭后的残留进程清理（事件驱动、一次性）
#include "fullscreen_guard.h"  // 全屏应用让位判定（与宿主托盘共用）
#include "keep_top.h"         // 「保持顶栏」模式（注册表开关 + 预留区计算）
#include "widgets.h"

// 本工程按 Win7 目标编译（_WIN32_WINNT=0x0601），当前 SDK 未导出 Win8+
// 的 XAML cloak 事件常量；切换器窗口隐藏时通常走 cloak 而不是 show/hide，
// 因此按 ABI 值补上（EVENT_OBJECT_CLOAKED/UNCLOAKED = 0x8017/0x8018）。
#ifndef EVENT_OBJECT_CLOAKED
#define EVENT_OBJECT_CLOAKED 0x8017
#endif
#ifndef EVENT_OBJECT_UNCLOAKED
#define EVENT_OBJECT_UNCLOAKED 0x8018
#endif

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "version.lib")   // 文件描述 → 显示名
#pragma comment(lib, "propsys.lib")   // lnk 属性存储解析
#pragma comment(lib, "dwmapi.lib")    // DWMWA_CLOAKED 幽灵窗口判断

using namespace Gdiplus;

namespace {

constexpr wchar_t kWindowClass[] = L"DesktopDockWindow";
constexpr wchar_t kRegPath[] = L"Software\\DesktopSuite\\Dock";
constexpr wchar_t kNotifyIconsKey[] = L"Control Panel\\NotifyIconSettings";

// ---- 尺寸常量均为 96 DPI 基准，使用处统一乘 scale ----
// 紧凑基准：图标几乎贴住玻璃边缘（macOS 式紧凑），总高约 57px
constexpr float kIconSize = 44.0f;      // 图标基准边长
constexpr float kIconGapHalf = 3.5f;    // 相邻图标半间隙（相邻推移随放大自然发生）
constexpr float kMaxScale = 1.66f;      // 悬停峰值缩放倍数
constexpr float kMagnifySigma = 48.0f;  // 高斯放大衰减 σ
constexpr float kBarPadX = 7.0f;        // 毛玻璃内左右留白（贴边）
constexpr float kPadTop = 5.0f;         // 图标上方留白（悬停放大的增量只加在顶部）
constexpr float kPadBottom = 8.0f;      // 图标下方留白（含运行圆点区）
constexpr float kDotDrop = 4.0f;        // 圆点中心距图标底边（须 < kPadBottom-半径）
constexpr float kShadowMargin = 14.0f;  // 窗口边缘阴影预留（顶/左/右）
constexpr float kShadowBottom = 7.0f;   // 底部阴影预留（贴底外观，为顶部的一半）
constexpr float kCornerRadius = 20.0f;
constexpr float kSepGap = 14.0f;        // 分隔线两侧额外间距
constexpr int kBottomGapBase = 0;       // 毛玻璃底边距屏幕底部的间隙（0=贴底；
                                        // 悬停放大向上生高，不影响底边）
// 悬停放大时窗口宽度随内容实时展宽（经 UpdateLayeredWindow 的
// pptDst/psize 每帧应用，静止时精确贴合内容）。缓冲位图额外预留的
// 放大宽度预算，超出时才重建 DIB（正常情况永不触发）：
constexpr float kMagWidthBudget = 170.0f;

// ---- 节奏 ----
constexpr UINT_PTR kFrameTimerId = 1;
constexpr UINT kFrameIntervalMs = 15;          // 动画帧周期（悬停/动画期间）
constexpr UINT_PTR kRefreshTimerId = 2;        // 事件合并一次性定时器
constexpr UINT_PTR kSafetyTimerId = 3;         // 事件失效保底（1 次/分钟）
constexpr ULONGLONG kRefreshMinGapMs = 1000;   // 刷新最小间隔（合并窗口事件风暴）
constexpr ULONGLONG kSafetyPollMs = 60000;     // 事件失效保底轮询（功耗≈0）
constexpr ULONGLONG kRunningPathsCacheMs = 10000;  // 运行路径/托盘注册表缓存（兜底上限）
constexpr ULONGLONG kTooltipDelayMs = 480;     // 悬停出提示延迟
constexpr ULONGLONG kLaunchBounceMs = 3600;    // 启动弹跳超时
constexpr ULONGLONG kTrayTriggerWindowMs = 2200;  // 托盘图标触发：UIA 重试窗口
constexpr float kDragThreshold = 6.0f;         // 固定区图标：按压→拖拽的距离阈值（逻辑像素）
constexpr int kMenuBaseId = 4000;
constexpr int kMenuExit = 1001;
constexpr int kMenuToggleAutoCollapse = 1002;  // 空白区右键：自动收起开关
constexpr int kMenuToggleLog = 1003;           // 右键菜单：运行日志开关
constexpr int kMenuToggleKeepTop = 1004;       // 右键菜单：「保持顶栏」模式开关
constexpr int kMenuToggleSuspend = 1005;  // 右键菜单：后台应用挂起
constexpr int kMenuToggleSuspendExclude = 1006;  // 图标菜单：不暂停此应用
constexpr int kMenuToggleResidualCleanup = 1007;  // 关闭后清理残留进程
constexpr int kMenuToggleServiceGuard = 1008;     // 应用服务守护开关
constexpr int kMenuManageServiceGuard = 1009;     // 安装/卸载服务守护
constexpr int kMenuRepairServiceGuard = 1010;     // 重装/修复服务守护任务
constexpr int kMenuRepairServiceStart = 1011;     // 修复此应用服务的原始启动类型
constexpr int kMenuEditHiddenApps = 1012;         // 右键菜单：打开隐藏应用清单文件
constexpr int kDockStripHeightLogical = 2;     // 展开触发条高度（逻辑像素，与 Dock 同宽）
constexpr UINT_PTR kTooltipTimerId = 4;        // 悬停提示一次性定时器（停帧模式下到期踢帧）
constexpr UINT_PTR kCollapseWatchTimerId = 5;  // 收起状态监视（诊断专用：本应收起未收起）
constexpr UINT_PTR kSuspendTimerId = 6;       // 后台应用：宽限期/延后重试一次性定时器
constexpr UINT_PTR kResidualTimerId = 7;      // 关闭后清理：一次性宽限到期
constexpr UINT_PTR kResidualStartupTimerId = 8;  // 启动 30s 后一次性 sweep
constexpr UINT_PTR kSwipeTimerId = 9;         // 滑动切换：抬手静默判定（一次性）
constexpr UINT_PTR kSwipeDropTimerId = 10;    // 滑动切换：接触数下降确认（一次性）
constexpr ULONGLONG kResidualGraceMs = 5000;    // 可见关闭后等托盘/窗口落定
constexpr ULONGLONG kResidualStartupSettleMs = 30000;  // 启动 sweep 前的稳定期
constexpr ULONGLONG kResidualMinProcessAgeMs = 15000;  // 刚启动的 helper 不杀
// 关闭动作最长抑制时间：超过它还没退出就不再把图标当“关闭中”（防止应用
// 拒绝退出时永久压住运行圆点/挂起）；正常关闭（含强制退出）约 2s 完成。
constexpr ULONGLONG kClosingSuppressMs = 15000;
constexpr UINT kCollapseWatchMs = 2000;        // 监视周期（2s，只记录不干预）
// 2s 保底里的「工作区 / 配置」档：注册表读取 + SPI_GETWORKAREA 是这一拍的主要
// 开销，而外部改配置（脚本、旧版本、另一进程）是低频人工操作，5s 的生效延迟
// 没人能感知。全屏让位与挂起复核仍按 2s（这两项对时效敏感）。
constexpr ULONGLONG kWorkAreaWatchMs = 5000;
// 焦点离开应用后先等一小段再挂起：应用切换、启动器拉起主窗、
// 顶栏目标短暂清空都可能产生一闪而过的“未聚焦”，立即冻结会打断后台任务。
constexpr ULONGLONG kSuspendGraceMs = 1200;
constexpr ULONGLONG kSuspendLogRepeatMs = 30000;  // 同一应用失败日志限频
// Alt+Tab 保护期：
//   - 会话上限：从顶栏键盘钩子/ SWITCHSTART 起最多抑制 10s。正常松手会由
//     SWITCHEND 改写成落定期；事件丢失（切换器异常/explorer 重启）时这个
//     上限保证挂起功能不会被永久停用。
//   - 落定期：松手后再等 1.5s 才允许重新挂起，覆盖窗口还原动画与紧随其后的
//     前台/顶栏目标事件；之后仍按 kSuspendGraceMs 计宽限。
constexpr ULONGLONG kAltTabHoldMaxMs = 10000;
constexpr ULONGLONG kAltTabSettleMs = 1500;
// ---- 触控板双指左右滑动切换应用（实现见「滑动切换」一节）----
// 一格 = 累计 kSwipeStepDelta 的水平滚轮增量。系统一格 = 120（约 48 逻辑像素
// 的手指位移，与 launcher_main.cpp 的 kGesturePixelsPerWheel 同一标定）；
// 取 2 格走一个图标 → 手指移约 1 英寸换一个应用，滑动距离与切换个数成正比
// （跟手，不是固定步进）。改大 = 更迟钝，改小 = 更灵敏。
constexpr int kSwipeStepDelta = 240;
// 单次滚轮事件最多推进几格：驱动突发（一次事件带上千增量）时防止选中项
// 一步跳飞整个 Dock。
constexpr int kSwipeMaxStepsPerEvent = 3;
// 「松开双指」没有系统消息，判定分两条路：
//   1. 主路 —— 触摸板接触状态：Precision Touchpad 的 HID 报告带 Contact
//      Count（usage 0x0D:0x0054），用 RawInput(RIDEV_INPUTSINK) 在后台读。
//      手指离开（接触数 0）→ 立即落定；手指还按着 → 无论等多久都不落定
//      （用户口径：不抬手永远不确认）。见「触控板接触状态」一节。
//   2. 兜底 —— 没有 PTP（外接鼠标/触摸屏/订阅失败）时，滚轮事件静默
//      kSwipeCommitIdleMs 才落定。注册表 Dock\SwipeCommitMs 可覆盖
//      （200~3000，5s 内生效）。
constexpr ULONGLONG kSwipeCommitIdleMs = 800;
// 接触数"下降确认"窗口：本机 ASUS PTP 实测从不报 Contact Count=0（两指抬起
// 只报到 1，且滑动中会 2→1→2 抖一下），所以「手势结束」= 接触数自峰值下降
// 并稳定这么久。抖动（1 后又回 2）会撤销这次下降，不会误落定。
constexpr ULONGLONG kSwipeDropConfirmMs = 220;

// 事件驱动消息（WinEvent 回调/注册表监听线程 → 主窗口）
constexpr UINT kMsgRefresh = WM_APP + 1;   // 窗口集合/托盘状态可能变化，合并刷新
constexpr UINT kMsgHeal = WM_APP + 2;      // 套件组件被最小化，立即恢复
constexpr UINT kMsgTriggerDone = WM_APP + 3;  // 托盘触发完成（worker → 主窗口收尾）
constexpr UINT kMsgHookClick = WM_APP + 4; // 低层鼠标钩子采集的点击 → 主窗口线程执行
constexpr UINT kMsgHookMouse = WM_APP + 5; // 低层鼠标钩子：进入/离开 Dock 状态切换 → 主窗口线程
constexpr UINT kMsgDockDrag = WM_APP + 6;  // 低层鼠标钩子：固定区拖拽重排的移动/松手
// → 顶栏:点击"已打开的应用"并激活后,请求顶栏聚焦该应用窗口。
// 顶栏本来就会无条件跟随系统前台，这条消息只是省掉一拍前台事件的延迟;
// lParam = 目标窗口 HWND(0 = 无直接句柄,由顶栏重读当前前台)
constexpr UINT kMsgTopBarFocus = WM_APP + 12;
// → 顶栏:左上角触发角点击,请求展开/收起顶栏当前应用的音量面板
constexpr UINT kMsgTopBarVolumePanel = WM_APP + 13;
// → 顶栏:自动收起联动。自动收起开启期间,顶栏层级跟随 Dock 展开/收起
// (Dock 展开=顶栏与 Dock 一样置顶并覆盖所有窗口,含当前聚焦窗口,wParam=1;
// Dock 收起=顶栏回到默认策略"只不遮挡当前聚焦窗口",wParam=0)。自动收起
// 关闭时状态恒为 0,顶栏行为不变。
constexpr UINT kMsgTopBarDockState = WM_APP + 14;
// ← 顶栏:启动/重置时查询当前联动状态(通过 SendMessageTimeout 的返回值应答,
// 返回值 = 1 覆盖所有窗口/0 默认策略;同时按需补投递一次 kMsgTopBarDockState)。
constexpr UINT kMsgTopBarDockQuery = WM_APP + 15;
constexpr UINT kMsgResidualDone = WM_APP + 16;  // 清理 worker → UI 线程
// → 顶栏:查询"顶栏当前把哪个应用当作聚焦目标"(wParam = 待判定窗口 HWND,
// 返回值 1 = 该窗口属于顶栏当前目标应用 / 0 = 否)。与 topbar_main.cpp 同值。
//
// 为什么需要它:顶栏的聚焦应用无条件跟随系统前台(GetForegroundWindow),
// 两者通常一致;保留这条查询是为了对齐消息时序差——前台事件还在顶栏的
// 消息队列里时,直接读系统前台可能拿到"新",而顶栏目标仍是旧值。以顶栏
// 目标(用户看到的聚焦指示)为准,套件内语义才自洽。
constexpr UINT kMsgTopBarFocusQuery = WM_APP + 16;
// ← WinEvent(EVENT_SYSTEM_FOREGROUND)：前台切换（lParam = 新前台 HWND）。
// 用于两件事：
//   1. 立刻恢复“前台已经是挂起应用”的目标（触摸板手势直接切换/任务栏
//      唤起等没有切换前事件的路径，这是最快的兜底）；
//   2. 复核全屏应用让位状态（游戏全屏/退出全屏多数伴随前台切换；另有
//      2s 保底与下缘触发前的当场复核，见 UpdateFullscreenState）。
constexpr UINT kMsgFullscreen = WM_APP + 17;
// ← 宿主托盘「保持顶栏」菜单项：请求立即按注册表重读开关并生效。
// 开关的持久化由发起方（宿主托盘 / 顶栏）写注册表，Dock 只负责重读并
// 重算工作区（工作区的唯一写入者，见 UpdateKeepTopWorkArea）。
// wParam = 0 仅重读 / 1 强制打开 / 2 强制关闭。与 mywigets_main.cpp 同值。
constexpr UINT kMsgDockKeepTopSet = WM_APP + 18;
// → 顶栏：查询「顶栏当前焦点窗口」的 HWND（0 = 当前无聚焦应用）。
// 顶栏的目标就是系统当前聚焦的窗口（无条件跟随），后台应用挂起以它为准，
// 与用户看到的聚焦应用保持一致。
// 与 topbar_main.cpp 的 kDockTargetQueryMsg 同值。
constexpr UINT kMsgTopBarTargetQuery = WM_APP + 19;
// ← 顶栏：目标窗口发生变化（lParam = 新目标 HWND，0 = 无目标）。
// Dock 收到后立即复核挂起状态：新目标立刻恢复，旧目标进入宽限期。
// 与 topbar_main.cpp 的 kDockTargetChangedMsg 同值。
constexpr UINT kMsgTopBarTargetChanged = WM_APP + 20;
// ← Alt+Tab：用户开始/结束切换窗口的事件。wParam 区分阶段：
//   0 = 顶栏低级键盘钩子的提前触发（lParam = 0，此时还不知道目标）；
//   1 = EVENT_SYSTEM_SWITCHSTART（lParam = 正在切换到的目标 HWND）；
//   2 = EVENT_SYSTEM_SWITCHEND（lParam = 已经切换到的目标 HWND）；
//   3 = 顶栏键盘钩子检测到 Alt 松开（lParam = 0）；
//   4 = Win11 “任务切换”窗口显示/取消隐藏（lParam = 切换器 HWND，无目标）；
//   5 = “任务切换”窗口隐藏/ cloak（lParam = 切换器 HWND）。
// 4/5 覆盖不产生键盘事件的触摸板左右轻扫切应用；键盘路径仍由 0-3 兜底。
// 系统文档保证 1/2 的 hwnd 就是切换目标窗口；但 Win11 的 XAML 切换器
// 不一定会发这两个事件，Alt 按住期间的“选择项变化”也没有公开事件，
// 因此 0/3/4/5 由键盘钩子和切换器窗口事件兜住会话起止，0/1/4 阶段恢复
// 所有仍拥有可见顶层窗口的挂起应用（= 所有可能被 Alt+Tab 选中的应用），
// 保证多按几次 Tab 后的最终目标也不是冻结窗口。纯托盘应用没有窗口，
// 不在候选集合里。与 topbar_main.cpp 的 kDockAltTabMsg 同值。
constexpr UINT kMsgAltTab = WM_APP + 21;
// ← 隐藏应用清单文件变化（ReadDirectoryChangesW 监听线程 → 主窗口）。
// 保存/删除/重命名 hidden_apps.txt 时投递一次；主窗口重读并刷新 Dock。
// 零轮询：没有文件变化时监听线程阻塞在内核里，不消耗 CPU。
constexpr UINT kMsgHiddenConfigChanged = WM_APP + 22;
// ← 触控板双指左右滑动（低层钩子拦截的水平滚轮 → 主窗口线程做选取）。
// wParam = 带符号的滚轮增量 delta（高 16 位有符号，120 = 系统一格），
// lParam = 光标屏幕坐标。钩子负责判定「光标在 Dock 上并吞掉原消息」，
// 选取/移动光标/打开窗口全部在 UI 线程做（钩子线程只采集，与点击同一原则）。
constexpr UINT kMsgDockSwipe = WM_APP + 23;
// ← 测试钩子：注入一次触摸板接触数上报（wParam = 接触数）。只给
// tests\dock_swipe_test.ps1 用 —— 自动化没法真把手指放上触摸板，又不能为了
// 测试把真实判定逻辑改松，所以留这个显式入口。真实上报见 HandlePtpRawInput。
constexpr UINT kMsgPtpTestContact = WM_APP + 24;

// 固定区拖拽重排消息子类型（wParam）
constexpr WPARAM kDockDragMove = 1;  // 按下后仍在按住 → 移动（UI 自行读取物理光标）
constexpr WPARAM kDockDragUp = 2;    // 松手（lParam = 屏幕物理坐标，UI 转客户坐标）

// 低层鼠标钩子采集的点击类型（wParam）
constexpr WPARAM kHookClickDockLeft = 1;      // Dock 图标左键（切换/打开）
constexpr WPARAM kHookClickDockMiddle = 2;    // Dock 图标中键（关闭应用）
constexpr WPARAM kHookClickStart = 3;         // 左下角开始按钮
constexpr WPARAM kHookClickShowDesktop = 4;   // 右下角显示桌面
constexpr WPARAM kHookClickTopLeftVolume = 5; // 左上角触发角：顶栏音量面板

// 启动台拖入固定（WM_COPYDATA 自定协议）：“DOCK” 魔数，lpData = UTF-16 路径
constexpr DWORD kDesktopDockPinMagic =
    static_cast<DWORD>('D') | (static_cast<DWORD>('O') << 8) |
    (static_cast<DWORD>('C') << 16) | (static_cast<DWORD>('K') << 24);

// 自家套件组件（顶栏/挂件等同样注册了托盘图标）永不进入 Dock。
// 注意 DesktopLauncher（启动台）不在此列：它是用户可固定的正常应用
const wchar_t* const kSelfExclusions[] = {
    L"desktopdock-x64.exe", L"desktoptopbar-x64.exe",
    L"mywigets-x64.exe", L"desktopclock-x64.exe",
    L"desktopcalendar-x64.exe",
};

// 运行库基础设施（可能代持托盘图标 / 并非用户意义上的“应用”）
const wchar_t* const kInfraBasenames[] = {
    L"explorer.exe", L"svchost.exe", L"conhost.exe", L"dllhost.exe",
    L"sihost.exe", L"ctfmon.exe", L"taskhostw.exe", L"runtimebroker.exe",
    L"searchhost.exe", L"searchapp.exe", L"shellexperiencehost.exe",
    L"startmenuexperiencehost.exe", L"textinputhost.exe", L"widgets.exe",
    L"widgetservice.exe", L"msiexec.exe", L"applicationframehost.exe",
};

// ---- “UI 宿主辅助进程”映射 ----
// 部分应用的可见主窗口由辅助进程承载（现代 Steam 客户端主窗口由
// steamwebhelper.exe(CEF) 承载、steam.exe 只做托盘/后台驻留）。Windows
// 任务栏按 AppUserModelID 把两者归并为一个按钮；Dock 若按进程 exe 路径
// 分组会把同一应用拆成“Steam 托盘”+“Steam Client WebHelper 窗口”两条，
// 且托盘那条无窗口可唤起。此处把辅助进程的窗口沿父进程链归并到宿主
// 应用 exe（helperBase → appBase，均小写）：窗口分组与关闭/唤起统一生效。
struct UiHostMapping {
    const wchar_t* helperBase;  // 承载 UI 的辅助进程基名（小写）
    const wchar_t* appBase;     // 宿主应用进程基名（小写）
};
constexpr UiHostMapping kUiHostMappings[] = {
    {L"steamwebhelper.exe", L"steam.exe"},
};

const UiHostMapping* FindUiHostMapping(const std::wstring& baseLower) {
    for (const auto& m : kUiHostMappings) {
        if (baseLower == m.helperBase) return &m;
    }
    return nullptr;
}

enum class ItemAction {
    None,
    ToggleFocus,
    SwitchToWindow,
    Launch,
    TogglePin,
    HideTrayItem,
    CloseAllWindows,
    ShowInExplorer,
};

struct MenuEntry {
    ItemAction action = ItemAction::None;
    size_t itemIndex = static_cast<size_t>(-1);
    HWND window = nullptr;
};

struct DockItem {
    std::wstring key;           // 归一化小写完整路径（分组主键）
    std::wstring launchPath;    // 启动用路径（固定的 .lnk 或原始 exe）
    std::wstring displayName;
    // 「按名称并入运行组」的条目：key 是运行组 exe（关闭/托盘触发要按它找进程），
    // pinKey 记录它所代表的固定项解析 key（启动器 exe/lnk）。拖拽重排与
    // 取消固定都必须用 pinKey 反查 s.pins —— 否则运行 key 与固定 key 不同，
    // 条目会被当成“找不到对应固定项”而无法拖动（钉钉等启动器/主程序分离的应用）。
    std::wstring pinKey;
    bool pinned = false;
    bool hasWindow = false;     // 有顶层窗口 → 打开
    bool trayMarked = false;    // 托盘第三方驻留 → 视同打开（特别需求）
    std::vector<HWND> windows;
    Bitmap* icon = nullptr;     // 引用 iconCache 所有权，不负责释放
    float scaleAnim = 1.0f;     // 当前渲染缩放（向目标缓动）
};

struct PendingLaunch {
    std::wstring key;
    ULONGLONG startTick = 0;
};

// 关闭后清理：每个应用同一关闭 episode 只允许一次清理。
struct ResidualTracker {
    ULONGLONG closedSince = 0;
    bool waiting = false;   // 已安排一次性宽限
    bool running = false;   // worker 正在处理
    bool done = false;      // 本次 episode 已处理（含放弃）
    bool blocked = false;   // 权限/关键进程/源头不可停，等重新打开或手动
    bool afterOpen = false; // 从「有窗口/托盘」迁移到关闭（可放宽进程年龄）
    std::wstring detail;
    std::shared_ptr<std::atomic<bool>> cancel;
};

// 固定区图标：点击还是拖拽重排？按压 → 超过阈值进入拖拽 → 松手执行其一。
// 拖拽期间：行内剔除被拖槽、插入位留空位槽、绘制落位幽灵，松手后重排持久化。
enum class DockDragPhase {
    None,
    Pressed,   // 已按下未超阈值（松手 = 正常点击）
    Dragging,  // 超过阈值（松手 = 重排）
};

struct GeomSlot {
    RectF hit{};   // 命中区（整列高度）
    RectF icon{};  // 图标本帧实际绘制矩形（未含弹跳偏移）
    float cx = 0;  // 图标中心（下一帧高斯放大参考）
};

// 「已隐藏的后台应用」清单条目（持久化在 %APPDATA%\DesktopSuite\Dock\hidden_apps.txt）。
// 名称与路径都可作为匹配依据：名称用于手写/跨版本路径迁移，路径用于精确匹配。
// 关键语义：用户把某行的「名称」删空（只留路径）或整行删除 → 该应用恢复显示。
struct HiddenAppEntry {
    std::wstring name;       // 显示名（配置文件第一列，用户删掉它即恢复）
    std::wstring nameLower;  // 小写显示名（匹配缓存）
    std::wstring key;        // 归一化完整路径（可为空：手写文件里只写了名称）
};

// 隐藏清单文件的修改标记：最后写入时间 + 大小，用于判断监听事件之后
// 清单是否真的变了（事件可能来自我们自己的写入）。
struct HiddenFileStamp {
    DWORD writeLow = 0;
    DWORD writeHigh = 0;
    DWORD sizeLow = 0;
    DWORD sizeHigh = 0;
    bool valid = false;
};

struct AppState {
    HWND hwnd = nullptr;
    int dpi = 96;
    float scale = 1.0f;
    int winW = 0;          // 当前呈现宽度（悬停放大会实时展宽）
    int winH = 0;          // 窗口高度（仅结构变化时变）
    int bufferW = 0;       // 后备位图宽度（≥ winW）
    int winX = 0;          // 当前窗口左上角（每帧由布局计算，ULW 应用）
    int winY = 0;
    int lastIdleW = 0;     // 上次静止宽度（检测结构变化用）

    HDC memDc = nullptr;
    HBITMAP dib = nullptr;
    HBITMAP dibOld = nullptr;
    void* bits = nullptr;
    Bitmap* surface = nullptr;

    std::vector<DockItem> items;
    std::vector<GeomSlot> geoms;
    std::vector<float> prevCenters;   // 上一帧图标中心（高斯参考）
    size_t pinCount = 0;              // 固定区数量（决定分隔线）
    float separatorX = -1.0f;         // 分隔线中心 x（客户坐标；<0 不画）
    std::unordered_map<std::wstring, Bitmap*> iconCache;
    std::unordered_map<std::wstring, size_t> orderMap;  // 出现顺序稳定化
    size_t nextOrdinal = 0;

    std::vector<std::wstring> pins;
    // 被隐藏的后台应用（右键「从 Dock 隐藏此后台程序」写入配置文件；
    // 文件是唯一持久化来源，见 hidden_apps.txt）
    std::vector<HiddenAppEntry> hiddenApps;
    // 旧版本把隐藏项存在注册表；只在升级后首次找不到配置文件时迁移一次。
    std::vector<std::wstring> legacyHiddenKeys;
    std::wstring hiddenConfigPath;             // 隐藏清单文件路径
    HiddenFileStamp hiddenConfigStamp{};       // 上次读/写后的文件标记
    std::unordered_set<std::wstring> closingKeys;  // 中键关闭中：立即隐藏运行圆点
    // 关闭动作开始时刻：关闭期间暂停挂起（被冻结的进程处理不了 WM_CLOSE），
    // 同时给 closingKeys 一个上限，避免应用拒绝退出时永久压住圆点/挂起。
    std::unordered_map<std::wstring, ULONGLONG> closingSince;
    int bottomGapBase = kBottomGapBase;
    RECT savedWorkArea{};  // 任务栏存在时的工作区（恢复任务栏时还原）

    float mouseX = -100000.0f;
    float mouseY = -100000.0f;
    bool mouseInside = false;
    bool trackingMouse = false;
    size_t hoverIndex = static_cast<size_t>(-1);
    ULONGLONG hoverSince = 0;

    std::vector<PendingLaunch> pendingLaunches;
    int frameIntervalMs = kFrameIntervalMs;            // 当前定时器周期（0=停止）
    ULONGLONG lastPollTick = 0;                        // 上次全量轮询时刻
    bool refreshArmed = false;                         // 事件合并定时器已挂起
    UINT taskbarCreatedMsg = 0;                        // TaskbarCreated 广播（explorer 重启）
    UINT serviceGuardDoneMsg = 0;                      // 服务守护 broker 完成
    std::unordered_set<std::wstring> runningExeCache;  // 进程路径集合缓存（省全进程枚举）
    ULONGLONG runningExeCacheAt = 0;
    bool needsRedraw = true;
    bool autoCollapse = true;     // 自动收起开关（右键菜单，注册表持久化）
    // ---- 后台应用挂起（默认关闭，右键菜单开启）----
    bool suspendInactive = false;  // 开关（注册表持久化）
    // 应用级挂起豁免（图标右键菜单「不暂停此应用」）：记录被用户关闭了
    // 自动挂起的应用 key（归一化 exe / 固定项 key）。值名沿用早期版本的
    // SuspendException*，改版后旧勾选继续生效。
    std::unordered_set<std::wstring> suspendExceptions;
    std::unordered_map<std::wstring, ULONGLONG> suspendSince;  // 未聚焦起点
    std::unordered_map<std::wstring, ULONGLONG> suspendLogAt;  // 失败日志限频
    // ---- 关闭后清理（可见关闭即零进程；事件驱动、无轮询）----
    bool residualCleanup = false;  // 总开关（注册表 ResidualCleanup）
    bool serviceGuardEnabled = false;  // 应用服务守护（注册表 ServiceGuardEnabled）
    std::unordered_set<std::wstring> serviceGuardDisabledApps;
    std::unordered_map<std::wstring, ResidualTracker> residualTrackers;
    ULONGLONG residualStartupAt = 0;   // >0 表示启动 sweep 尚未执行
    uint64_t residualGeneration = 0;   // 配置/启动取消在途任务
    bool residualWorkerStarted = false;
    // Alt+Tab 保护截止时刻（GetTickCount64）。> now 时 Reconcile 不发起新的
    // 挂起：用户正在切换器里选择，或目标窗口刚被恢复、还原动画还没落定。
    // 0 = 无保护；会话上限见 kAltTabHoldMaxMs，事件丢失也会自动过期。
    ULONGLONG altTabSuppressUntil = 0;
    bool hideRequested = false;   // 收起目标态（光标离开 Dock / 触碰下缘触发条）
    float collapseOffset = 0;     // 当前收起偏移（0=展开，winH=完全滑出屏幕底）
    std::atomic<bool> menuOpen{false};  // 右键菜单打开期间不收起（低层钩子线程也会读取）
    bool mouseOverDock = false;   // 悬停真值（LL 钩子按光标物理位置维护）
    bool wasOnDock = false;       // 钩子：上一拍光标是否在有效交互区（状态迁移）
    float diagLastTarget = -1.0f; // 诊断：上次记录的收起目标（变化才记）
    float diagLastOffset = -1.0f; // 诊断：上次完成的 offset（完成检测用）
    int diagWatchState = 0;       // 诊断：收起监视状态（0=正常 1=应收未收 2=收起请求未推进）
    ULONGLONG diagWatchLogTick = 0;  // 诊断：异常日志上次落盘时刻（防刷屏）
    int dockLinkStateSent = -1;    // 顶栏联动：上次投递的展开态（-1=未投递；变化才投递）
    Font* uiFont = nullptr;

    // ---- 固定区拖拽重排状态 ----
    DockDragPhase dragPhase = DockDragPhase::None;
    std::wstring dragKey;      // 被拖固定项 key（归一化路径；状态以 key 为准，防刷新改序）
    int dragPressIdx = -1;     // 按下时命中槽位（items 下标）
    POINT dragPressPt{};       // 按下点（屏幕坐标：不受悬停放大导致的窗口位移影响）
    float dragCursorX = 0.f;   // 拖拽中最新光标 x（客户坐标，仅日志/调试用）
    int dragInsertPos = -1;    // 目标插入位（“删除被拖项后”的可见固定槽序号 0..pinCount）
    RectF dragGhostRect{};     // 本帧空位幽灵槽（行内布局计算；空闲时为 0 尺寸）
    bool leftBtnDown = false;  // 钩子缺失回退路径：窗口自身左键消息记录的按住态

    // ---- 触控板双指左右滑动切换应用（光标在 Dock 上时生效，见「滑动切换」一节）----
    bool swipeActive = false;   // 滑动选取进行中（已有一个选中项）
    // 当前选中的应用（items 下标；-1 = 无）。选中项是滑动状态的唯一真相：
    // 选中态由绘制层的白色选中圈表达（物理鼠标不动）。
    size_t swipeIndex = static_cast<size_t>(-1);
    int swipeAccum = 0;         // 未满一格的滚轮增量累计（每 kSwipeStepDelta 走一格）
    // 方向翻转（注册表 Dock\SwipeInvert）：触控板驱动的水平滚动方向与「自然
    // 滚动」设置因设备而异，方向反了就把它设成 1，无需重新编译。
    bool swipeInvert = false;
    // 抬手兜底窗口（注册表 Dock\SwipeCommitMs，默认 kSwipeCommitIdleMs）：
    // 只在拿不到触摸板接触状态时使用（非 PTP 设备）。
    ULONGLONG swipeCommitMs = kSwipeCommitIdleMs;
    // 触摸板接触数（RawInput HID，见「触控板接触状态」一节）：
    // -1 = 还没收到报告；0 = 没有手指；>0 = 手指按着。抬手判定只看它。
    int ptpContacts = -1;
    int ptpTips = -1;               // 最近一次采样里 Tip Switch 断言数（手指数）
    int swipeTipsSeen = 0;          // 本次选取期间见过的最大手指数（抬手判定基准）
    bool swipeSawContact = false;   // 本次选取期间见过接触数 > 0
    bool swipeSilentLogged = false; // 「静默到期但手指还在」只记一条日志
    int swipeMaxContacts = 0;       // 本次选取期间见过的最大接触数（下降基准）
    ULONGLONG swipeDropSince = 0;   // 接触数开始低于峰值的时刻（0 = 未下降）
    // 诊断：滑动选取开始后继续记录一段时间的接触上报（抬手那一帧就落在这段
    // 里）。只在日志打开时生效，平时零成本（见 HandlePtpRawInput）。
    ULONGLONG ptpDiagUntil = 0;
    ULONGLONG ptpDiagLastLog = 0;
    int ptpDiagLines = 0;

    MenuEntry menu[512];
    int menuCount = 0;

    uint64_t lastSignature = 0;  // 内容签名（FNV-1a），状态无变化时跳过重绘

    // ---- 全屏应用让位（游戏全屏 / 全屏视频 / 演示模式）----
    // 前台出现铺满本 Dock 所在显示器的应用时：Dock 无条件完全滑出屏幕底，
    // 滑出后连窗口一起隐藏（不留一个像素、不抢 Z 序），下缘触发条与角部
    // 隐形按钮在低层钩子里全程放行；全屏退出后恢复常驻（保持收起态）。
    bool fullscreenActive = false;       // 当前是否处于全屏让位（本 Dock 的显示器）
    bool winHiddenByFullscreen = false;  // 窗口因全屏让位被 SW_HIDE（退出时要还原）

    // ---- 「保持顶栏」模式（见 keep_top.h）----
    // 开启后：工作区顶部让出顶栏高度（最大化窗口只填顶栏以下），顶栏恒置顶；
    // 自动收起关闭（Dock 常驻可见）时还要让出 Dock 所在高度带。
    // 开关持久化在注册表；Dock 是工作区的唯一写入者（见 UpdateKeepTopWorkArea）。
    bool keepTopEnabled = false;    // 模式开关（注册表读入，随消息/轮询刷新）
    RECT workAreaApplied{};         // 最近一次写入系统的工作区（幂等去重）
    ULONGLONG lastKeepTopPoll = 0;  // 上次重读注册表开关与顶栏几何的时刻
    ULONGLONG lastWorkAreaWatchTick = 0;  // 2s 拍里「工作区/配置」档的上次执行时刻
    // 顶栏目标缓存：顶栏在目标变化时会主动推 kMsgTopBarTargetChanged，2s 保底
    // 不必每次再跨进程 SendMessageTimeout（那会同步唤醒顶栏线程，是空闲功耗的
    // 主要来源之一）。缓存绑定「当前顶栏窗口」：顶栏重启换成新窗口即失效重查。
    HWND topBarTarget = nullptr;
    HWND topBarTargetFrom = nullptr;
    bool topBarTargetValid = false;
    int keepTopReserve = 0;         // 本模式下让出的 Dock 高度带（0=不让），
                                    // 供布局日志对账毛玻璃顶边（见 UpdateLayoutOneFrame）
};

// Dock 窗口在毛玻璃下方还留着 kShadowBottom 的阴影留白（透明像素）。
// 窗口 y 必须把这部分补回来，否则「BottomGap=4」实际得到的是
// 「窗口底边距屏幕 4px → 看得见的玻璃底边距屏幕 4+7=11px」——
// 实测 diff 位图：窗口底 1076、玻璃底 1069、屏幕底 1080（差 11px）。
// 用户的直觉口径就是"看得见的那条玻璃离屏幕多远"，所以这里按玻璃底边算。
float DockBarBottomMargin(const AppState& s) {
    const float k = (s.scale > 0.f) ? s.scale : 1.f;
    return kShadowBottom * k;
}

AppState g_state;
// 后台应用挂起控制器：整组 NtSuspendProcess/NtResumeProcess；正常退出时恢复。
appsuspend::Suspender g_suspender;

// ============================== 字符串 / 路径工具 ==============================

std::wstring ToLower(std::wstring s) {
    for (auto& ch : s) ch = static_cast<wchar_t>(towlower(ch));
    return s;
}

std::wstring NormalizePath(const std::wstring& in) {
    std::wstring out;
    out.reserve(in.size());
    bool started = false;
    for (wchar_t ch : in) {
        if (!started && ch == L'"') continue;  // 个别注册值带引号包裹，剥离
        started = true;
        ch = static_cast<wchar_t>(towlower(ch));
        out.push_back(ch == L'/' ? L'\\' : ch);
    }
    if (out.compare(0, 4, L"\\\\?\\") == 0) out.erase(0, 4);
    return out;
}

std::wstring PathDir(const std::wstring& path) {
    const size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? std::wstring() : path.substr(0, pos);
}

std::wstring StripExtension(std::wstring name) {
    const size_t dot = name.rfind(L'.');
    if (dot != std::wstring::npos && dot > 0) name.resize(dot);
    return name;
}

std::wstring PathBasename(const std::wstring& path) {
    const size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? path : path.substr(pos + 1);
}

std::wstring ExeDisplayName(const std::wstring& fullPathLower) {
    // 版本资源读取是真实文件 I/O（每次约 0.5~3 ms）。Dock 每次刷新都会重建
    // 全部条目，17 个固定项/运行项各读一次就是十几毫秒 —— 实测这就是刷新
    // 尖峰（15~30 ms）的主体。结果只与文件内容有关，进程内缓存即可；
    // 应用升级换了路径（或换了文件内容）时进程重启会重建缓存，风险可忽略。
    static std::mutex cacheMu;
    static std::unordered_map<std::wstring, std::wstring> cache;
    {
        std::lock_guard<std::mutex> lock(cacheMu);
        auto it = cache.find(fullPathLower);
        if (it != cache.end()) return it->second;
    }
    auto compute = [&fullPathLower]() -> std::wstring {
        const DWORD size =
            GetFileVersionInfoSizeW(fullPathLower.c_str(), nullptr);
        if (size == 0) return L"";
        std::vector<BYTE> buf(size);
        if (!GetFileVersionInfoW(fullPathLower.c_str(), 0, size, buf.data())) {
            return L"";
        }
        struct LangCp {
            WORD lang;
            WORD cp;
        }* lcp = nullptr;
        UINT bytes = 0;
        if (!VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation",
                            reinterpret_cast<void**>(&lcp), &bytes) ||
            !lcp || bytes < sizeof(LangCp)) {
            return L"";
        }
        wchar_t sub[128] = {};
        swprintf_s(sub, L"\\StringFileInfo\\%04x%04x\\FileDescription",
                   lcp[0].lang, lcp[0].cp);
        wchar_t* desc = nullptr;
        UINT descBytes = 0;
        if (VerQueryValueW(buf.data(), sub, reinterpret_cast<void**>(&desc),
                           &descBytes) &&
            desc && descBytes > 2 && desc[0]) {
            return desc;
        }
        return L"";
    };
    std::wstring name = compute();
    {
        std::lock_guard<std::mutex> lock(cacheMu);
        if (cache.size() < 2048) cache.emplace(fullPathLower, name);
    }
    return name;
}

// ============================== 日志 ==============================
// main 分支禁止日志：kLogEnabled=false 时 LogInit 不建目录不开文件、
// Logf 直接返回（release 行为，零 I/O）。debug 分支保持 true（完整日志）。
// 运行期开关：右键菜单「运行日志」可切换并经注册表持久化（LogEnabled，
// 与自动收起开关同机制）。关闭后 Logf 立即短路（零写入），句柄保持打开。
constexpr bool kLogEnabled = true;
std::atomic<bool> g_logEnabled{kLogEnabled};

FILE* g_logFile = nullptr;
SRWLOCK g_logLock = SRWLOCK_INIT;  // 后台关闭线程与主线程可能同时写日志

void Logf(const wchar_t* fmt, ...) {
    if (!kLogEnabled || !g_logEnabled.load(std::memory_order_relaxed) ||
        !g_logFile) {
        return;
    }
    AcquireSRWLockExclusive(&g_logLock);
    SYSTEMTIME st{};
    GetLocalTime(&st);
    fwprintf(g_logFile, L"[%02u:%02u:%02u.%03u] ",
             st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list args;
    va_start(args, fmt);
    vfwprintf(g_logFile, fmt, args);
    va_end(args);
    fputwc(L'\n', g_logFile);
    fflush(g_logFile);
    ReleaseSRWLockExclusive(&g_logLock);
}

void LogInit() {
    // 编译期开关 + 运行期（注册表持久化）开关：LoadConfig 须在 LogInit 之前，
    // 否则关闭状态会先写出一条“启动”头再被短路。
    if (!kLogEnabled || !g_logEnabled.load(std::memory_order_relaxed)) {
        return;
    }
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::wstring binDir = PathDir(exe);          // ...\bin
    const std::wstring repoDir = PathDir(binDir);      // ...\clock
    CreateDirectoryW((repoDir + L"\\logs").c_str(), nullptr);
    const std::wstring path = repoDir + L"\\logs\\dock.log";
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    bool truncate = false;
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa) &&
        (fa.nFileSizeHigh > 0 || fa.nFileSizeLow > 512 * 1024)) {
        truncate = true;
    }
    // 共享读写打开，外部 tail/编辑器可同时查看；
    // ccs=UTF-8：宽字符 Logf 直接落盘为 UTF-8，避免 MBCS 转换丢字
    g_logFile = _wfsopen(path.c_str(),
                         truncate ? L"w, ccs=UTF-8" : L"a, ccs=UTF-8",
                         _SH_DENYNO);
    if (g_logFile) {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        Logf(L"---- DesktopDock 启动 (%04u-%02u-%02u) ----", st.wYear,
             st.wMonth, st.wDay);
    }
}

void LogClose() {
    if (!kLogEnabled || !g_logFile) return;
    Logf(L"---- DesktopDock 退出 ----");
    fclose(g_logFile);
    g_logFile = nullptr;
}

// ============================== 隐藏应用清单文件 ==============================
// 被右键隐藏的后台应用不再只存注册表，而是落到一个人工可直接编辑的文本文件：
//   %APPDATA%\DesktopSuite\Dock\hidden_apps.txt
// 每行格式：应用名称<TAB>程序完整路径（只写名称也可，按名称匹配）。
// 关键语义：删掉某行的「名称」（只留路径）、或者删掉整行 → 该应用恢复显示；
// Dock 用 ReadDirectoryChangesW 监听本文件，编辑器保存后立即生效，无需重启。
// 文件不存在时视为“没有隐藏应用”。

std::wstring TrimText(const std::wstring& s) {
    const size_t first = s.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return L"";
    const size_t last = s.find_last_not_of(L" \t\r\n");
    return s.substr(first, last - first + 1);
}

// 配置文件目录优先用 %APPDATA%（可写、不污染桌面）；取不到时退回 exe 同目录。
std::wstring HiddenAppsConfigPath() {
    wchar_t appData[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr,
                                   SHGFP_TYPE_CURRENT, appData)) &&
        appData[0]) {
        std::wstring dir = appData;
        dir += L"\\DesktopSuite\\Dock";
        SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
        if (GetFileAttributesW(dir.c_str()) != INVALID_FILE_ATTRIBUTES) {
            return dir + L"\\hidden_apps.txt";
        }
    }
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return PathDir(exe) + L"\\hidden_apps.txt";
}

std::wstring DisplayNameForKey(const std::wstring& key) {
    std::wstring name = ExeDisplayName(key);
    if (name.empty()) name = StripExtension(PathBasename(key));
    return name;
}

HiddenFileStamp CaptureHiddenFileStamp(const std::wstring& path) {
    HiddenFileStamp stamp;
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa)) {
        stamp.valid = true;
        stamp.writeLow = fa.ftLastWriteTime.dwLowDateTime;
        stamp.writeHigh = fa.ftLastWriteTime.dwHighDateTime;
        stamp.sizeLow = fa.nFileSizeLow;
        stamp.sizeHigh = fa.nFileSizeHigh;
    }
    return stamp;
}

bool SameHiddenFileStamp(const HiddenFileStamp& a, const HiddenFileStamp& b) {
    return a.valid == b.valid && a.writeLow == b.writeLow &&
           a.writeHigh == b.writeHigh && a.sizeLow == b.sizeLow &&
           a.sizeHigh == b.sizeHigh;
}

// 共享读写打开：用户可能正把文件开在记事本里。
bool ReadFileBytesShared(const std::wstring& path, std::vector<char>* out) {
    FILE* f = _wfsopen(path.c_str(), L"rb", _SH_DENYNO);
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size < 0 || size > 4 * 1024 * 1024) {
        fclose(f);
        return false;
    }
    out->resize(static_cast<size_t>(size));
    const size_t got =
        out->empty() ? 0 : fread(out->data(), 1, out->size(), f);
    fclose(f);
    return got == out->size();
}

// UTF-8（含 BOM）/ UTF-16LE / UTF-16BE / 本地 ANSI 都能读。
std::wstring DecodeHiddenAppsBytes(const std::vector<char>& bytes) {
    if (bytes.empty()) return L"";
    const unsigned char* p =
        reinterpret_cast<const unsigned char*>(bytes.data());
    const size_t n = bytes.size();
    if (n >= 2 && p[0] == 0xFF && p[1] == 0xFE) {
        return std::wstring(reinterpret_cast<const wchar_t*>(p + 2),
                            (n - 2) / sizeof(wchar_t));
    }
    if (n >= 2 && p[0] == 0xFE && p[1] == 0xFF) {
        std::wstring out((n - 2) / 2, L'\0');
        for (size_t i = 0; i < out.size(); ++i) {
            out[i] = static_cast<wchar_t>((p[2 + i * 2] << 8) |
                                          p[3 + i * 2]);
        }
        return out;
    }
    const size_t offset =
        (n >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) ? 3 : 0;
    if (n <= offset) return L"";
    UINT cp = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    int wideLen = MultiByteToWideChar(cp, flags, bytes.data() + offset,
                                      static_cast<int>(n - offset), nullptr, 0);
    if (wideLen <= 0) {
        cp = CP_ACP;  // 旧记事本另存的 ANSI 文件
        flags = 0;
        wideLen = MultiByteToWideChar(cp, flags, bytes.data() + offset,
                                      static_cast<int>(n - offset), nullptr,
                                      0);
    }
    if (wideLen <= 0) return L"";
    std::wstring out(static_cast<size_t>(wideLen), L'\0');
    MultiByteToWideChar(cp, flags, bytes.data() + offset,
                        static_cast<int>(n - offset), out.data(), wideLen);
    return out;
}

std::vector<HiddenAppEntry> ParseHiddenAppsText(const std::wstring& text) {
    std::vector<HiddenAppEntry> entries;
    size_t lineStart = 0;
    while (lineStart <= text.size()) {
        size_t lineEnd = text.find(L'\n', lineStart);
        if (lineEnd == std::wstring::npos) lineEnd = text.size();
        // 先用原始行找 TAB：用户可能把名称删空（行首剩下 TAB + 路径），
        // 这时 TrimText 会吃掉前导 TAB，让“空名称”退化成“只写路径”的隐藏行。
        std::wstring rawLine = text.substr(lineStart, lineEnd - lineStart);
        while (!rawLine.empty() &&
               (rawLine.back() == L'\r' || rawLine.back() == L'\n')) {
            rawLine.pop_back();
        }
        const std::wstring line = TrimText(rawLine);
        lineStart = lineEnd + 1;
        if (line.empty() || line[0] == L'#' || line[0] == L';') continue;

        std::wstring name;
        std::wstring keyText;
        bool pathOnly = false;
        const size_t tab = rawLine.find(L'\t');
        if (tab != std::wstring::npos) {
            name = TrimText(rawLine.substr(0, tab));
            keyText = TrimText(rawLine.substr(tab + 1));
        } else if (line.find(L'\\') != std::wstring::npos ||
                   line.find(L'/') != std::wstring::npos ||
                   line.find(L':') != std::wstring::npos) {
            keyText = line;  // 兼容整行直接写路径
            pathOnly = true;
        } else {
            name = line;
        }

        auto unquote = [](std::wstring v) {
            v = TrimText(v);
            if (v.size() >= 2 && v.front() == L'"' && v.back() == L'"') {
                v = TrimText(v.substr(1, v.size() - 2));
            }
            return v;
        };
        name = unquote(std::move(name));
        keyText = unquote(std::move(keyText));
        // 名称被删空（只留着路径）→ 视为“已恢复”，忽略这一行
        if (name.empty() && !pathOnly) continue;

        HiddenAppEntry entry;
        entry.key = keyText.empty() ? L"" : NormalizePath(keyText);
        if (name.empty()) name = DisplayNameForKey(entry.key);
        if (entry.key.empty() && name.empty()) continue;
        entry.name = name;
        entry.nameLower = ToLower(name);

        bool duplicate = false;
        for (const auto& existing : entries) {
            if (!entry.key.empty() && existing.key == entry.key) {
                duplicate = true;
                break;
            }
            if (entry.key.empty() && !entry.nameLower.empty() &&
                existing.nameLower == entry.nameLower) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) entries.push_back(std::move(entry));
    }
    return entries;
}

bool WriteHiddenAppsFile(const std::wstring& path,
                         const std::vector<HiddenAppEntry>& entries) {
    FILE* f = _wfsopen(path.c_str(), L"w, ccs=UTF-8", _SH_DENYNO);
    if (!f) return false;
    fwprintf(f, L"# DesktopDock 隐藏的后台应用清单\r\n");
    fwprintf(f, L"#\r\n");
    fwprintf(f, L"# 每行一个被隐藏的应用：应用名称<TAB>程序完整路径。\r\n");
    fwprintf(f, L"# 想让它重新出现在 Dock 上：删掉该行的「应用名称」（或整行），"
                L"保存即可。\r\n");
    fwprintf(f, L"#   只删名称、保留路径也生效；名称被删空的行会被忽略。\r\n");
    fwprintf(f, L"# Dock 会监听本文件，保存后立即生效，不需要重启；以 # 开头的"
                L"行是注释。\r\n");
    fwprintf(f, L"#\r\n");
    for (const auto& entry : entries) {
        if (entry.name.empty()) continue;  // 没名称 = 已恢复，不写回
        if (entry.key.empty()) {
            fwprintf(f, L"%ls\r\n", entry.name.c_str());
        } else {
            fwprintf(f, L"%ls\t%ls\r\n", entry.name.c_str(),
                     entry.key.c_str());
        }
    }
    const bool ok = ferror(f) == 0;
    fclose(f);
    return ok;
}

bool HiddenAppsEqual(const std::vector<HiddenAppEntry>& a,
                     const std::vector<HiddenAppEntry>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].key != b[i].key || a[i].nameLower != b[i].nameLower) {
            return false;
        }
    }
    return true;
}

// key 是归一化路径；displayName 为该条目当前显示名（为空时按路径推导）。
// 任一条目的路径或名称命中即视为隐藏 —— 名称匹配让“只写名字”的手写文件生效。
bool IsHiddenApp(const AppState& s, const std::wstring& key,
                 const std::wstring& displayName = L"") {
    if (s.hiddenApps.empty() || key.empty()) return false;
    std::wstring cachedNameLower;
    for (const auto& entry : s.hiddenApps) {
        if (!entry.key.empty() && entry.key == key) return true;
        if (entry.nameLower.empty()) continue;
        if (cachedNameLower.empty()) {
            cachedNameLower = ToLower(
                displayName.empty() ? DisplayNameForKey(key) : displayName);
        }
        if (!cachedNameLower.empty() &&
            cachedNameLower == entry.nameLower) {
            return true;
        }
    }
    return false;
}

// 迁移后清掉旧版 HideCount/Hidden*，避免“文件里已删除但注册表里还留着”复活。
void ClearLegacyHiddenRegistry() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegPath, 0, KEY_SET_VALUE, &key) !=
        ERROR_SUCCESS) {
        return;
    }
    RegDeleteValueW(key, L"HideCount");
    for (DWORD i = 0; i < 500; ++i) {
        wchar_t name[32] = {};
        swprintf_s(name, L"Hidden%02u", i);
        if (RegDeleteValueW(key, name) != ERROR_SUCCESS) break;
    }
    RegCloseKey(key);
}

// 启动：配置文件存在 → 以文件为准；不存在 → 把旧注册表隐藏项迁成文件内容。
void LoadHiddenAppsAtStartup(AppState& s) {
    s.hiddenConfigPath = HiddenAppsConfigPath();
    HiddenFileStamp stamp = CaptureHiddenFileStamp(s.hiddenConfigPath);
    bool loaded = false;
    if (stamp.valid) {
        std::vector<char> bytes;
        if (ReadFileBytesShared(s.hiddenConfigPath, &bytes)) {
            s.hiddenApps =
                ParseHiddenAppsText(DecodeHiddenAppsBytes(bytes));
            loaded = true;
        }
    } else {
        for (const auto& key : s.legacyHiddenKeys) {
            HiddenAppEntry entry;
            entry.key = NormalizePath(key);
            if (entry.key.empty()) continue;
            entry.name = DisplayNameForKey(entry.key);
            entry.nameLower = ToLower(entry.name);
            s.hiddenApps.push_back(std::move(entry));
        }
        WriteHiddenAppsFile(s.hiddenConfigPath, s.hiddenApps);
        loaded = CaptureHiddenFileStamp(s.hiddenConfigPath).valid;
    }
    s.hiddenConfigStamp =
        loaded ? CaptureHiddenFileStamp(s.hiddenConfigPath) : HiddenFileStamp{};
    ClearLegacyHiddenRegistry();
}

bool WriteHiddenAppsConfig(AppState& s) {
    const bool ok = WriteHiddenAppsFile(s.hiddenConfigPath, s.hiddenApps);
    s.hiddenConfigStamp = CaptureHiddenFileStamp(s.hiddenConfigPath);
    return ok;
}

// 文件变化事件到达后重读（删名字/删行/改路径立即应用）。返回清单是否变化。
bool ReloadHiddenAppsConfig(AppState& s) {
    if (s.hiddenConfigPath.empty()) s.hiddenConfigPath = HiddenAppsConfigPath();
    const HiddenFileStamp stamp = CaptureHiddenFileStamp(s.hiddenConfigPath);
    if (stamp.valid && SameHiddenFileStamp(stamp, s.hiddenConfigStamp)) {
        return false;
    }

    std::vector<HiddenAppEntry> next;
    if (stamp.valid) {
        std::vector<char> bytes;
        if (!ReadFileBytesShared(s.hiddenConfigPath, &bytes)) {
            return false;  // 编辑器正占用：下一拍再读
        }
        next = ParseHiddenAppsText(DecodeHiddenAppsBytes(bytes));
        s.hiddenConfigStamp = stamp;
    } else {
        // 文件被删除 = 清空清单（全部恢复）；立即重建说明文件
        WriteHiddenAppsFile(s.hiddenConfigPath, next);
        s.hiddenConfigStamp = CaptureHiddenFileStamp(s.hiddenConfigPath);
    }
    if (HiddenAppsEqual(s.hiddenApps, next)) return false;
    s.hiddenApps = std::move(next);
    return true;
}

// 右键菜单：打开隐藏应用清单（文件不存在就先按当前内存清单创建）。
void OpenHiddenAppsConfig(AppState& s) {
    if (s.hiddenConfigPath.empty()) s.hiddenConfigPath = HiddenAppsConfigPath();
    if (GetFileAttributesW(s.hiddenConfigPath.c_str()) ==
        INVALID_FILE_ATTRIBUTES) {
        WriteHiddenAppsConfig(s);
    }
    Logf(L"打开隐藏应用清单：%ls", s.hiddenConfigPath.c_str());
    HINSTANCE result =
        ShellExecuteW(s.hwnd, L"open", s.hiddenConfigPath.c_str(), nullptr,
                      nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        // .txt 没有默认编辑器时退回记事本
        const std::wstring params = L"\"" + s.hiddenConfigPath + L"\"";
        ShellExecuteW(s.hwnd, L"open", L"notepad.exe", params.c_str(),
                      nullptr, SW_SHOWNORMAL);
    }
}

// ============================== 第三方判定 ==============================

bool StartsWithDir(const std::wstring& path, const std::wstring& dir) {
    if (dir.empty() || path.size() < dir.size()) return false;
    return path.compare(0, dir.size(), dir) == 0;
}

// NotifyIconSettings 的 ExecutablePath 可能是 "{GUID}\相对路径"
// （如 {F38BF404-...}\explorer.exe 即 %SystemRoot%\explorer.exe），先展开
std::wstring ExpandKnownFolderPrefix(const std::wstring& raw) {
    if (raw.empty() || raw.front() != L'{') return raw;
    const size_t braceEnd = raw.find(L'}');
    if (braceEnd == std::wstring::npos || braceEnd + 1 >= raw.size() ||
        raw[braceEnd + 1] != L'\\') {
        return raw;
    }
    CLSID clsid{};
    if (FAILED(CLSIDFromString(raw.substr(0, braceEnd + 1).c_str(),
                               &clsid))) {
        return raw;
    }
    PWSTR known = nullptr;
    if (FAILED(SHGetKnownFolderPath(clsid, KF_FLAG_DEFAULT, nullptr,
                                    &known))) {
        return raw;
    }
    std::wstring result = known;
    result += raw.substr(braceEnd + 1);
    CoTaskMemFree(known);
    return result;
}

// “Windows 自带组件”过滤。注意「第三方」以系统组件为界 ——
// 商店里第三方厂商的包仍算第三方。
bool IsSystemComponentPath(const std::wstring& p) {
    wchar_t windir[MAX_PATH] = {};
    GetWindowsDirectoryW(windir, MAX_PATH);
    const std::wstring winDir = NormalizePath(windir);
    if (StartsWithDir(p, winDir + L"\\")) return true;

    wchar_t progdata[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"ProgramData", progdata, MAX_PATH) > 0) {
        const std::wstring pd = NormalizePath(progdata);
        if (!pd.empty() && StartsWithDir(p, pd + L"\\") &&
            p.find(L"\\microsoft\\") != std::wstring::npos) {
            return true;
        }
    }
    if (p.find(L"\\windowsapps\\microsoft.") != std::wstring::npos) {
        return true;
    }
    if (p.find(L"\\microsoft\\") != std::wstring::npos) return true;
    return false;
}

bool IsInfraBaseline(const std::wstring& baseLower) {
    for (const wchar_t* name : kInfraBasenames) {
        if (baseLower == name) return true;
    }
    return false;
}

bool IsSelfSuiteBinary(const std::wstring& baseLower) {
    for (const wchar_t* name : kSelfExclusions) {
        if (baseLower == name) return true;
    }
    return false;
}

bool BasenameBlocked(const std::wstring& keyLower) {
    return IsInfraBaseline(PathBasename(keyLower)) ||
           IsSelfSuiteBinary(PathBasename(keyLower));
}

// ============================== 注册表配置 ==============================

std::wstring ReadRegString(HKEY key, const wchar_t* name) {
    DWORD type = 0;
    BYTE buf[4096];
    DWORD bytes = sizeof(buf) - sizeof(wchar_t);
    if (RegQueryValueExW(key, name, nullptr, &type, buf, &bytes) ==
            ERROR_SUCCESS &&
        type == REG_SZ && bytes >= sizeof(wchar_t)) {
        const size_t avail = bytes / sizeof(wchar_t);   // 可能不含终止符
        buf[avail * sizeof(wchar_t)] = 0;
        buf[avail * sizeof(wchar_t) + 1] = 0;
        auto* str = reinterpret_cast<const wchar_t*>(buf);
        size_t len = wcsnlen(str, avail + 1);
        return std::wstring(str, len);
    }
    return L"";
}

DWORD ReadRegDword(HKEY key, const wchar_t* name, DWORD fallback) {
    DWORD type = 0;
    DWORD value = 0;
    DWORD bytes = sizeof(value);
    if (RegQueryValueExW(key, name, nullptr, &type,
                         reinterpret_cast<BYTE*>(&value),
                         &bytes) == ERROR_SUCCESS &&
        type == REG_DWORD && bytes == sizeof(value)) {
        return value;
    }
    return fallback;
}

void LoadConfig(AppState& s, bool* existed) {
    HKEY key = nullptr;
    *existed = RegOpenKeyExW(HKEY_CURRENT_USER, kRegPath, 0, KEY_READ,
                             &key) == ERROR_SUCCESS;
    if (!*existed) return;
    const DWORD count = std::clamp<DWORD>(ReadRegDword(key, L"PinCount", 0),
                                          0, 120);
    for (DWORD i = 0; i < count; ++i) {
        wchar_t name[32] = {};
        swprintf_s(name, L"Pin%02u", i);
        std::wstring p = ReadRegString(key, name);
        if (!p.empty()) s.pins.push_back(p);
    }
    const DWORD hideCount =
        std::clamp<DWORD>(ReadRegDword(key, L"HideCount", 0), 0, 500);
    for (DWORD i = 0; i < hideCount; ++i) {
        wchar_t name[32] = {};
        swprintf_s(name, L"Hidden%02u", i);
        std::wstring p = ReadRegString(key, name);
        if (!p.empty()) s.legacyHiddenKeys.push_back(p);
    }
    s.bottomGapBase =
        static_cast<int>(ReadRegDword(key, L"BottomGap",
                                      static_cast<DWORD>(kBottomGapBase)));
    // 旧版本默认 6（悬空）→ 新版本默认 0（贴底），迁移历史配置
    if (s.bottomGapBase == 6) s.bottomGapBase = 0;
    s.autoCollapse = ReadRegDword(key, L"AutoCollapse", 1) != 0;
    // 把后台应用压到极低 CPU 属于破坏性操作（消息/渲染会严重变慢），
    // 默认关闭，由 Dock 右键菜单显式开启；老配置没有该值时保持关闭。
    // 注册表值名沿用 SuspendInactive，避免升级后开关状态被重置。
    s.suspendInactive = ReadRegDword(key, L"SuspendInactive", 0) != 0;
    // 关闭后清理：默认关闭，属于破坏性行为；与挂起互不影响。
    s.residualCleanup = ReadRegDword(key, L"ResidualCleanup", 0) != 0;
    s.serviceGuardEnabled =
        ReadRegDword(key, L"ServiceGuardEnabled", 0) != 0;
    // 应用级挂起豁免（图标右键菜单写入）：沿用 SuspendException* 值名，
    // 兼容早期窗口最小化版留下的勾选，不让用户的“永不暂停”设置丢失。
    const DWORD exceptionCount = std::clamp<DWORD>(
        ReadRegDword(key, L"SuspendExceptionCount", 0), 0, 500);
    for (DWORD i = 0; i < exceptionCount; ++i) {
        wchar_t name[32] = {};
        swprintf_s(name, L"SuspendException%02u", i);
        const std::wstring p = NormalizePath(ReadRegString(key, name));
        if (!p.empty()) s.suspendExceptions.insert(p);
    }
    g_logEnabled.store(ReadRegDword(key, L"LogEnabled", 1) != 0,
                       std::memory_order_relaxed);
    // 双指滑动切换的方向（设备相关）：默认 0，方向反了改成 1 即可，
    // 由 ReloadDockConfigFromRegistry 每 5s 拉回（无需重启）。
    s.swipeInvert = ReadRegDword(key, L"SwipeInvert", 0) != 0;
    // 抬手兜底窗口：手指停在触摸板上思考的停顿不能误判成抬手，
    // 默认 800ms，200~3000 可调。
    s.swipeCommitMs = std::clamp<ULONGLONG>(
        ReadRegDword(key, L"SwipeCommitMs",
                     static_cast<DWORD>(kSwipeCommitIdleMs)),
        200, 3000);
    RegCloseKey(key);
}

void SaveConfig(AppState& s) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegPath, 0, nullptr, 0, KEY_WRITE,
                        nullptr, &key, nullptr) != ERROR_SUCCESS) {
        Logf(L"保存配置失败（注册表拒绝写入）");
        return;
    }
    const DWORD count = static_cast<DWORD>(s.pins.size());
    RegSetValueExW(key, L"PinCount", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&count), sizeof(count));
    for (DWORD i = 0; i < count; ++i) {
        wchar_t name[32] = {};
        swprintf_s(name, L"Pin%02u", i);
        RegSetValueExW(key, name, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(s.pins[i].c_str()),
                       static_cast<DWORD>((s.pins[i].size() + 1) *
                                          sizeof(wchar_t)));
    }
    // 隐藏项已迁移到配置文件 hidden_apps.txt（唯一持久化来源），
    // 这里不再写 HideCount/Hidden*，旧值由迁移函数清理。
    const DWORD gap = static_cast<DWORD>(s.bottomGapBase);
    RegSetValueExW(key, L"BottomGap", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&gap), sizeof(gap));
    const DWORD autoCollapse = s.autoCollapse ? 1 : 0;
    RegSetValueExW(key, L"AutoCollapse", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&autoCollapse),
                   sizeof(autoCollapse));
    const DWORD suspendInactive = s.suspendInactive ? 1 : 0;
    RegSetValueExW(key, L"SuspendInactive", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&suspendInactive),
                   sizeof(suspendInactive));
    const DWORD residualCleanup = s.residualCleanup ? 1 : 0;
    RegSetValueExW(key, L"ResidualCleanup", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&residualCleanup),
                   sizeof(residualCleanup));
    const DWORD serviceGuardEnabled = s.serviceGuardEnabled ? 1 : 0;
    RegSetValueExW(key, L"ServiceGuardEnabled", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&serviceGuardEnabled),
                   sizeof(serviceGuardEnabled));
    const DWORD exceptionCount =
        static_cast<DWORD>(s.suspendExceptions.size());
    RegSetValueExW(key, L"SuspendExceptionCount", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&exceptionCount),
                   sizeof(exceptionCount));
    DWORD exceptionIndex = 0;
    for (const auto& exception : s.suspendExceptions) {
        wchar_t name[32] = {};
        swprintf_s(name, L"SuspendException%02u", exceptionIndex++);
        RegSetValueExW(
            key, name, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(exception.c_str()),
            static_cast<DWORD>((exception.size() + 1) * sizeof(wchar_t)));
    }
    // 从 3 项删到 1 项时清掉尾部残留值（LoadConfig 按 count 读取不会越界，
    // 但注册表里不该留下已删除应用的脏数据）。值总是连续写到 count-1，
    // 因此从 count 开始删到第一个不存在的项即可。
    for (DWORD cleanupIndex = exceptionCount; cleanupIndex < 500;
         ++cleanupIndex) {
        wchar_t name[32] = {};
        swprintf_s(name, L"SuspendException%02u", cleanupIndex);
        if (RegDeleteValueW(key, name) != ERROR_SUCCESS) break;
    }
    const DWORD logOn = g_logEnabled.load(std::memory_order_relaxed) ? 1 : 0;
    RegSetValueExW(key, L"LogEnabled", 0, REG_DWORD,
                   reinterpret_cast<const BYTE*>(&logOn), sizeof(logOn));
    RegCloseKey(key);
}

// 右键菜单：切换运行日志开关（持久化到注册表，与自动收起开关同机制）。
// 关闭：先写「已关闭」再短路；开启：文件未建过才补建（启动即关时的情况）。
void ToggleLogEnabled() {
    if (g_logEnabled.load(std::memory_order_relaxed)) {
        Logf(L"运行日志：关闭");
        g_logEnabled.store(false, std::memory_order_relaxed);
    } else {
        g_logEnabled.store(true, std::memory_order_relaxed);
        if (!g_logFile) LogInit();  // 启动时即关闭则此刻才建日志文件
        Logf(L"运行日志：开启");
    }
    SaveConfig(g_state);
}

// 初次运行：从仓库目录常见快捷方式挑选固定项（仅注册表无任何记录时执行）
void SeedDefaultPinsIfEmpty(AppState& s) {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::wstring binDir = PathDir(exe);
    const std::wstring repoDir = PathDir(binDir);  // ...\clock（桌面快捷方式都在此）

    auto exists = [](const std::wstring& p) {
        return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
    };
    const std::wstring candidates[] = {
        repoDir + L"\\Terminal.lnk",
        repoDir + L"\\记事本.lnk",
        repoDir + L"\\Excel.lnk",
        repoDir + L"\\Word.lnk",
        repoDir + L"\\PowerPoint.lnk",
        repoDir + L"\\此电脑.lnk",
    };
    for (const auto& c : candidates) {
        const bool ok = exists(c);
        Logf(L"种子候选 %ls ：%ls", c.c_str(), ok ? L"存在" : L"不存在");
        if (ok && s.pins.size() < 10) s.pins.push_back(c);
    }
    Logf(L"首次初始化：预置固定项 %zu 个", s.pins.size());
}

// ============================== 快捷方式解析 ==============================

struct ShortcutTarget {
    std::wstring target;
    std::wstring workDir;
};

ShortcutTarget ResolveShortcut(const std::wstring& lnkPath) {
    ShortcutTarget out;
    IShellLinkW* link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&link))) ||
        !link) {
        return out;
    }
    IPersistFile* persist = nullptr;
    if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&persist))) && persist) {
        if (SUCCEEDED(persist->Load(lnkPath.c_str(), STGM_READ))) {
            wchar_t buf[MAX_PATH] = {};
            link->GetPath(buf, MAX_PATH, nullptr, SLGP_RAWPATH);
            out.target = buf;
            if (out.target.empty()) {
                // Office 等“广告式快捷方式”RAWPATH 为空：
                // 优先读 System.Link.TargetParsingPath 属性
                IPropertyStore* ps = nullptr;
                if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&ps))) &&
                    ps) {
                    PROPERTYKEY pkey{};
                    PROPVARIANT v{};
                    PropVariantInit(&v);
                    if (SUCCEEDED(PSGetPropertyKeyFromName(
                            L"System.Link.TargetParsingPath", &pkey)) &&
                        SUCCEEDED(ps->GetValue(pkey, &v)) &&
                        v.vt == VT_LPWSTR && v.pwszVal) {
                        out.target = v.pwszVal;
                    }
                    PropVariantClear(&v);
                    ps->Release();
                }
            }
            if (out.target.empty()) {
                // 再退一步走 PIDL 让 shell 解析
                PIDLIST_ABSOLUTE pidl = nullptr;
                if (SUCCEEDED(link->GetIDList(&pidl)) && pidl) {
                    wchar_t pidlBuf[MAX_PATH] = {};
                    if (SHGetPathFromIDListW(pidl, pidlBuf)) {
                        out.target = pidlBuf;
                    }
                    ILFree(pidl);
                }
            }
            if (out.target.empty()) {
                // 最后一层：Office 广告式 lnk 的目标指向 Apps 命名空间，
                // 但图标路径通常就是真实 exe（EXCEL.EXE,0）
                wchar_t iconBuf[MAX_PATH * 2] = {};
                int iconIdx = 0;
                link->GetIconLocation(iconBuf, MAX_PATH * 2 - 1, &iconIdx);
                std::wstring iconPath = iconBuf;
                if (iconPath.size() > 4 &&
                    ToLower(iconPath).rfind(L".exe") ==
                        iconPath.size() - 4) {
                    wchar_t exp[MAX_PATH * 2] = {};
                    if (ExpandEnvironmentStringsW(iconPath.c_str(), exp,
                                                  MAX_PATH * 2 - 1) > 0) {
                        out.target = exp;
                    }
                }
            }
            wchar_t dirBuf[MAX_PATH] = {};
            link->GetWorkingDirectory(dirBuf, MAX_PATH);
            out.workDir = dirBuf;
        }
        persist->Release();
    }
    link->Release();
    return out;
}

struct PinDescriptor {
    std::wstring key;         // 归一化目标 exe（解析失败时就是 lnk 本身）
    std::wstring name;        // 显示名（lnk 文件名去掉扩展名）
    std::wstring launchPath;  // 原 pin 路径（点击启动用它）
};

// DescribePin 结果缓存：固定项解析（IShellLink COM 加载）只在首次执行。
// 固定列表变动时调用 ClearPinCache() 失效化。
static std::unordered_map<std::wstring, PinDescriptor> g_pinDescCache;

void ClearPinCache() { g_pinDescCache.clear(); }

PinDescriptor DescribePin(const std::wstring& pinPath) {
    auto it = g_pinDescCache.find(pinPath);
    if (it != g_pinDescCache.end()) return it->second;

    PinDescriptor d;
    d.launchPath = pinPath;
    // 显示名与运行区同源：FileDescription → 基名（MakeItemFromKey 同款口径）。
    // 注意不能用快捷方式文件名 —— 别名/改名会让固定区与运行区名称不一致，
    // 导致下面 2.5“按名称并入运行组”的兜底合并落空（图标与窗口无法联动）。
    const std::wstring descPin = ExeDisplayName(pinPath);
    d.name = !descPin.empty() ? descPin : StripExtension(PathBasename(pinPath));
    const std::wstring lower = ToLower(pinPath);
    const bool isLnk = lower.size() > 4 &&
                       lower.compare(lower.size() - 4, 4, L".lnk") == 0;
    if (isLnk) {
        ShortcutTarget t = ResolveShortcut(pinPath);
        if (!t.target.empty()) {
            if (t.target.size() >= 2 && t.target[1] != L':' &&
                t.target[0] != L'\\' && !t.workDir.empty()) {
                t.target = t.workDir + L"\\" + t.target;  // 补相对路径
            }
            d.key = NormalizePath(t.target);
            // 固定项显示名按“目标 exe”取（与运行区按 exe 取 FileDescription
            // 完全同源）：应用真名 = 快捷方式别名，两侧永远一致。
            const std::wstring targetDesc = ExeDisplayName(t.target);
            if (!targetDesc.empty()) {
                d.name = targetDesc;
            } else {
                const std::wstring targetBase =
                    StripExtension(PathBasename(t.target));
                if (!targetBase.empty()) d.name = targetBase;
            }
        }
        Logf(L"解析固定项：%ls → %ls（名称 %ls）", pinPath.c_str(),
             d.key.c_str(), d.name.c_str());
    }
    if (d.key.empty()) d.key = NormalizePath(pinPath);
    g_pinDescCache[pinPath] = d;
    return d;
}

// 固定列表去重：同一解析 key 只保留首条（解析失败的 lnk 用原始路径比较）。
// 为什么必须去重：固定项在 Dock 里一 key 一个图标，而拖拽重排的槽位映射
// （ShownPinIndexList 取第一条匹配、ApplyDockReorder 重写 orderMap 取最后一
// 条）在存在重复 key 时会互相矛盾 —— 图标被拖到重复项左侧会“弹回”，
// 取消固定也只删掉一条，看起来像“钉钉固定不生效/拖不动”。历史版本里
// “取消固定”对名称合并条目按运行 key 反查失败、反复追加就会留下这种重复。
// 启动读配置后收敛一次并持久化。
bool DedupePins(AppState& s) {
    std::unordered_set<std::wstring> seen;
    std::vector<std::wstring> kept;
    kept.reserve(s.pins.size());
    for (const auto& p : s.pins) {
        std::wstring k = DescribePin(p).key;
        if (k.empty()) k = NormalizePath(p);
        if (seen.insert(k).second) {
            kept.push_back(p);
        } else {
            Logf(L"固定列表去重：丢弃重复固定项 %ls（key=%ls）", p.c_str(),
                 k.c_str());
        }
    }
    if (kept.size() == s.pins.size()) return false;
    s.pins.swap(kept);
    return true;
}

// ============================== 图标提取（同 launcher 方案）===============

Bitmap* HiconToArgbBitmap(HICON hIcon) {
    // 与 launcher_main.cpp 同源：读 32bpp 颜色 + 1bpp 掩码，
    // 无 alpha 通道时退回掩码，最终统一预乘写入 PARGB 位图。
    ICONINFO ii{};
    if (!GetIconInfo(hIcon, &ii)) return nullptr;
    BITMAP bm{};
    if (!ii.hbmColor || !GetObjectW(ii.hbmColor, sizeof(bm), &bm) ||
        bm.bmWidth <= 0 || bm.bmHeight <= 0) {
        if (ii.hbmColor) DeleteObject(ii.hbmColor);
        if (ii.hbmMask) DeleteObject(ii.hbmMask);
        return nullptr;
    }
    const int w = bm.bmWidth;
    const int h = bm.bmHeight;
    HDC screenDc = GetDC(nullptr);
    Bitmap* bmp = nullptr;
    if (screenDc) {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        std::vector<BYTE> color(static_cast<size_t>(w) * h * 4u, 0);
        const bool gotColor =
            GetDIBits(screenDc, ii.hbmColor, 0, h, color.data(), &bi,
                      DIB_RGB_COLORS) != 0;

        BITMAPINFO maskBi = bi;
        maskBi.bmiHeader.biBitCount = 1;
        const size_t maskStride =
            ((static_cast<size_t>(w) + 31u) / 32u) * 4u;
        std::vector<BYTE> mask(maskStride * h, 0);
        const bool gotMask =
            ii.hbmMask &&
            GetDIBits(screenDc, ii.hbmMask, 0, h, mask.data(), &maskBi,
                      DIB_RGB_COLORS) != 0;

        bool hasAlpha = false;
        if (gotColor) {
            for (size_t i = 3; i < color.size(); i += 4) {
                if (color[i] != 0) {
                    hasAlpha = true;
                    break;
                }
            }
        }
        // 老程序图标常见坑：32bpp 但 alpha 全 0，掩码也全 0。
        // 若掩码没有任何有效位，则把整图视为不透明，否则图标会整体消失。
        bool maskHasBits = false;
        if (gotMask) {
            for (const BYTE b : mask) {
                if (b != 0) {
                    maskHasBits = true;
                    break;
                }
            }
        }
        const bool forceOpaque = gotColor && !hasAlpha && !maskHasBits;

        bmp = new Bitmap(w, h, PixelFormat32bppPARGB);
        Gdiplus::Rect rect(0, 0, w, h);
        BitmapData bd{};
        if (bmp->LockBits(&rect, ImageLockModeWrite, PixelFormat32bppPARGB,
                          &bd) == Ok) {
            auto* dst = static_cast<BYTE*>(bd.Scan0);
            for (int y = 0; y < h; ++y) {
                const size_t maskRow = static_cast<size_t>(y) * maskStride;
                for (int x = 0; x < w; ++x) {
                    const size_t c =
                        (static_cast<size_t>(y) * w + x) * 4u;
                    BYTE alpha = 0;
                    if (hasAlpha) {
                        alpha = color[c + 3];
                    } else if (forceOpaque) {
                        alpha = 255;
                    } else if (gotMask) {
                        const BYTE bit =
                            mask[maskRow + static_cast<size_t>(x) / 8u] &
                            static_cast<BYTE>(0x80u >> (x & 7));
                        alpha = bit ? 255 : 0;
                    } else if (gotColor) {
                        alpha = (color[c] || color[c + 1] || color[c + 2])
                                    ? 255
                                    : 0;
                    }
                    const size_t d =
                        static_cast<size_t>(y) * bd.Stride +
                        static_cast<size_t>(x) * 4u;
                    if (alpha == 0) {
                        dst[d] = dst[d + 1] = dst[d + 2] = 0;
                    } else {
                        // DIB 是 BGRA；PARGB 需要预乘 alpha
                        dst[d] =
                            static_cast<BYTE>(color[c + 0] * alpha / 255);
                        dst[d + 1] =
                            static_cast<BYTE>(color[c + 1] * alpha / 255);
                        dst[d + 2] =
                            static_cast<BYTE>(color[c + 2] * alpha / 255);
                    }
                    dst[d + 3] = alpha;
                }
            }
            bmp->UnlockBits(&bd);
        }
        ReleaseDC(nullptr, screenDc);
    }
    DeleteObject(ii.hbmColor);
    DeleteObject(ii.hbmMask);
    return bmp;
}

Bitmap* GetIconBitmapForPath(const std::wstring& path) {
    SHFILEINFOW sfi{};
    if (!SHGetFileInfoW(path.c_str(), 0, &sfi, sizeof(sfi),
                        SHGFI_SYSICONINDEX)) {
        return nullptr;
    }
    IImageList* imageList = nullptr;
    if (SUCCEEDED(SHGetImageList(SHIL_JUMBO, IID_IImageList,
                                 reinterpret_cast<void**>(&imageList))) &&
        imageList) {
        HICON hIcon = nullptr;
        if (SUCCEEDED(imageList->GetIcon(sfi.iIcon, ILD_TRANSPARENT, &hIcon)) &&
            hIcon) {
            imageList->Release();
            Bitmap* bmp = HiconToArgbBitmap(hIcon);
            DestroyIcon(hIcon);
            if (bmp) return bmp;
        } else {
            imageList->Release();
        }
    }
    SHFILEINFOW fallback{};
    if (SHGetFileInfoW(path.c_str(), 0, &fallback, sizeof(fallback),
                       SHGFI_ICON | SHGFI_LARGEICON) &&
        fallback.hIcon) {
        Bitmap* bmp = HiconToArgbBitmap(fallback.hIcon);
        DestroyIcon(fallback.hIcon);
        return bmp;
    }
    return nullptr;
}

// 部分 .lnk/.exe 的图标源只有小尺寸帧，Jumbo 列表返回 256x256 画布、
// 内容只占左上角一小块（如 AltDrag）。按内容包围盒裁剪，让图标撑满显示区。
Bitmap* CropToIconContent(Bitmap* bmp) {
    if (!bmp) return nullptr;
    const int W = bmp->GetWidth();
    const int H = bmp->GetHeight();
    if (W <= 0 || H <= 0) return bmp;

    Gdiplus::Rect r(0, 0, W, H);
    BitmapData bd{};
    if (bmp->LockBits(&r, ImageLockModeRead, PixelFormat32bppPARGB, &bd) !=
        Ok) {
        return bmp;
    }
    int minX = W, minY = H, maxX = -1, maxY = -1;
    for (int y = 0; y < H; ++y) {
        const BYTE* row =
            static_cast<const BYTE*>(bd.Scan0) +
            static_cast<size_t>(y) * static_cast<size_t>(bd.Stride);
        for (int x = 0; x < W; ++x) {
            if (row[static_cast<size_t>(x) * 4u + 3u] > 8) {
                if (x < minX) minX = x;
                if (x > maxX) maxX = x;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            }
        }
    }
    bmp->UnlockBits(&bd);

    if (maxX < 0) return bmp;  // 全透明，保持原样

    const int cw = maxX - minX + 1;
    const int ch = maxY - minY + 1;
    // 内容已覆盖大部分画布：正常图标，无需裁剪
    if (cw >= W * 0.55f && ch >= H * 0.55f) return bmp;

    const int pad = std::max(1, static_cast<int>(
                                    std::lround(std::max(cw, ch) * 0.06f)));
    const int sx = std::max(0, minX - pad);
    const int sy = std::max(0, minY - pad);
    const int sw = std::min(W - sx, cw + pad * 2);
    const int sh = std::min(H - sy, ch + pad * 2);

    Bitmap* cropped = new Bitmap(sw, sh, PixelFormat32bppPARGB);
    if (!cropped) return bmp;
    Graphics g(cropped);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.DrawImage(bmp, Gdiplus::Rect(0, 0, sw, sh), sx, sy, sw, sh, UnitPixel);
    return cropped;
}

// 图标源位图预缩上限：每帧 DrawImage 的成本 ≈ 源像素数 × 目标像素数。
// jumbo 源是 256×256，而渲染目标是 ≤ kMaxScale·kIconSize·dpi ≈ 73px——
// 每帧从 256px 缩放纯属浪费（实测 18 个图标占 ~17ms/帧，拖垮整帧节奏，
// 而 Dock 的 WH_MOUSE_LL 钩子跑在自身 UI 线程，线程被渲染占满会阻塞
// 全局鼠标事件 → 光标一到 Dock 就掉帧）。加载时一次性用最高质量
// Bicubic 预缩到渲染上限，之后每帧绘制成本下降 ~4 倍且视觉无损。
constexpr int kIconCacheMaxSourcePx = 160;

Bitmap* PreScaleIconSource(Bitmap* bmp) {
    if (!bmp) return nullptr;
    const int W = bmp->GetWidth();
    const int H = bmp->GetHeight();
    if (W <= kIconCacheMaxSourcePx && H <= kIconCacheMaxSourcePx) {
        return bmp;  // 无需预缩（多为已裁剪的小图标）
    }
    const float maxDim = static_cast<float>(std::max(W, H));
    const int sw = static_cast<int>(std::lround(W * (kIconCacheMaxSourcePx / maxDim)));
    const int sh = static_cast<int>(std::lround(H * (kIconCacheMaxSourcePx / maxDim)));
    if (sw <= 0 || sh <= 0) return bmp;
    Bitmap* scaled = new Bitmap(sw, sh, PixelFormat32bppPARGB);
    if (!scaled) return bmp;
    Graphics g(scaled);
    g.SetSmoothingMode(SmoothingModeHighQuality);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.DrawImage(bmp, Gdiplus::Rect(0, 0, sw, sh), 0, 0, W, H, UnitPixel);
    return scaled;
}

Bitmap* GetOrLoadIcon(AppState& s, const std::wstring& lowerKey) {
    auto it = s.iconCache.find(lowerKey);
    if (it != s.iconCache.end()) return it->second;  // 失败也缓存避免反复重试
    Bitmap* bmp = GetIconBitmapForPath(lowerKey);
    if (bmp) {
        Bitmap* cropped = CropToIconContent(bmp);
        if (cropped != bmp) {
            delete bmp;
            bmp = cropped;
        }
        Bitmap* pre = PreScaleIconSource(bmp);
        if (pre != bmp) {
            delete bmp;
            bmp = pre;
        }
    } else {
        Logf(L"图标提取失败：%ls", lowerKey.c_str());
    }
    s.iconCache[lowerKey] = bmp;
    return bmp;
}

void ClearIconCache(AppState& s) {
    for (auto& kv : s.iconCache) delete kv.second;
    s.iconCache.clear();
}

// ============================== 运行状态采集 ==============================

// 读取进程命令行（Win8.1+ 的 ProcessCommandLineInformation=60）。
// 失败返回空串：调用方必须把空串当作“不是辅助进程”，否则一次查询失败
// 就会让一个正常的托盘应用从 Dock 上消失。
std::wstring QueryProcessCommandLine(HANDLE proc) {
    using NtQueryInformationProcessFn =
        LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    static NtQueryInformationProcessFn query = [] {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll) return static_cast<NtQueryInformationProcessFn>(nullptr);
        return reinterpret_cast<NtQueryInformationProcessFn>(
            GetProcAddress(ntdll, "NtQueryInformationProcess"));
    }();
    if (!query) return L"";

    constexpr ULONG kProcessCommandLineInformation = 60;
    // 命令行上限 32767 字符；结构头 + 结尾 NUL 再留余量。
    std::vector<wchar_t> buffer(32768 + 64);
    ULONG returnLength = 0;
    const LONG status = query(
        proc, kProcessCommandLineInformation, buffer.data(),
        static_cast<ULONG>(buffer.size() * sizeof(wchar_t)), &returnLength);
    if (status < 0) return L"";

    struct UnicodeString {
        USHORT length;
        USHORT maximumLength;
        PWSTR buffer;
    };
    const auto* us = reinterpret_cast<const UnicodeString*>(buffer.data());
    if (us->buffer == nullptr || us->length == 0) return L"";
    return std::wstring(us->buffer, us->length / sizeof(wchar_t));
}

// Chromium/Electron 系应用（网易云音乐、钉钉、微信、DeepSeek Harness 等）
// 的 renderer / gpu-process / utility 子进程与主程序共用同一个 exe 路径，
// 命令行带 --type=xxx；主进程不带。主进程退出后子进程可能残留，
// 此时只按“同路径进程仍存活”判断会把已关闭的应用继续显示为运行中。
bool IsHelperProcessCommandLine(const std::wstring& cmdLine) {
    return cmdLine.find(L"--type=") != std::wstring::npos;
}

// 进程列表枚举（只为“某个 exe 基名是否还有进程存活”服务）。
//
// 为什么不用 Toolhelp:TH32CS_SNAPPROCESS 会给整个进程表拍快照（本机实测
// 5~7.5 ms，再加 2~3 ms 遍历），是托盘存活判定的固定成本，也是空闲刷新
// 尖峰的主体。NtQuerySystemInformation(SystemProcessInformation) 一次拷贝
// 全部条目，实测 2.4~3.9 ms 且不用逐句柄复制，快一半以上。
//
// 结构体字段顺序按 x64 的 SYSTEM_PROCESS_INFORMATION 布局（到
// InheritedFromUniqueProcessId 为止足以取到 ImageName 与 pid）。
struct SystemProcessInfoEntry {
    ULONG NextEntryOffset;
    ULONG NumberOfThreads;
    LARGE_INTEGER WorkingSetPrivateSize;
    ULONG HardFaultCount;
    ULONG NumberOfThreadsHighWatermark;
    ULONGLONG CycleTime;
    LARGE_INTEGER CreateTime;
    LARGE_INTEGER UserTime;
    LARGE_INTEGER KernelTime;
    USHORT ImageNameLength;      // UNICODE_STRING.ImageName
    USHORT ImageNameMaximum;
    PWSTR ImageNameBuffer;
    LONG BasePriority;
    HANDLE UniqueProcessId;
    HANDLE InheritedFromUniqueProcessId;
};

using NtQuerySystemInformationFn = LONG(NTAPI*)(ULONG, PVOID, ULONG, PULONG);
constexpr ULONG kSystemProcessInformation = 5;

// 对每个“基名命中 wantBase”的进程回调一次（pid）。
// 返回 false 表示快速路径不可用，调用方应退回 Toolhelp。
template <typename Fn>
bool ForEachProcessMatchingBasename(
    const std::unordered_set<std::wstring>& wantBase, Fn&& onMatch) {
    static const NtQuerySystemInformationFn query = [] {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll) return static_cast<NtQuerySystemInformationFn>(nullptr);
        return reinterpret_cast<NtQuerySystemInformationFn>(
            GetProcAddress(ntdll, "NtQuerySystemInformation"));
    }();
    if (!query) return false;

    // 300 个进程的条目约 270 KB；留到 1 MB 覆盖极少数超大机器。
    std::vector<BYTE> buffer(1u << 20);
    ULONG returnLength = 0;
    const LONG status =
        query(kSystemProcessInformation, buffer.data(),
              static_cast<ULONG>(buffer.size()), &returnLength);
    if (status < 0) return false;

    const BYTE* p = buffer.data();
    const BYTE* end = buffer.data() + buffer.size();
    while (p + sizeof(SystemProcessInfoEntry) <= end) {
        const auto* e = reinterpret_cast<const SystemProcessInfoEntry*>(p);
        const DWORD pid = static_cast<DWORD>(
            reinterpret_cast<ULONG_PTR>(e->UniqueProcessId));
        if (pid != 0 && e->ImageNameBuffer && e->ImageNameLength > 0) {
            const std::wstring name(e->ImageNameBuffer,
                                    e->ImageNameLength / sizeof(wchar_t));
            const std::wstring base = ToLower(PathBasename(name));
            if (wantBase.count(base) != 0) onMatch(pid, base);
        }
        if (e->NextEntryOffset == 0) break;
        p += e->NextEntryOffset;
    }
    return true;
}

// trayCandidates = 托盘注册表里的 exe 路径（归一化）。只有这些路径才需要
// 读命令行做辅助进程过滤，避免每 3 秒对所有进程都做一次额外查询。
//
// 省电要点：
//   1. 进程列表用 NtQuerySystemInformation（见上），比 Toolhelp 快一半；
//   2. 基名预筛 —— 只有基名命中候选集合的进程才开句柄确认全路径；
//   3. 结果只保留候选路径（调用方只用它判断“某个托盘条目是否还活着”）；
//   4. 同一路径确认存活后，后续同路径进程不再重复读取命令行
//      （Chromium 应用同 exe 有十几个进程，单次命令行读取约 0.9 ms）。
std::unordered_set<std::wstring> CollectRunningExePaths(
    const std::unordered_set<std::wstring>& trayCandidates) {
    std::unordered_set<std::wstring> set;
    if (trayCandidates.empty()) return set;  // 没有候选：不必枚举进程

    std::unordered_set<std::wstring> wantBase;
    wantBase.reserve(trayCandidates.size());
    std::unordered_map<std::wstring, int> baseCount;  // 同基名候选路径数
    for (const std::wstring& path : trayCandidates) {
        const std::wstring base = ToLower(PathBasename(path));
        if (base.empty()) continue;
        wantBase.insert(base);
        ++baseCount[base];
    }
    if (wantBase.empty()) return set;

    std::unordered_set<std::wstring> alive;      // 已确认存活的候选路径
    std::unordered_set<std::wstring> aliveBase;  // 已确认存活的基名
    auto consider = [&](DWORD pid, const std::wstring& base) {
        // 同基名只有一条候选路径、且已确认它有非辅助进程存活：其余同基名进程
        // （Chromium 的一个应用有十几个）不必再开句柄 —— 每次开句柄+查镜像名
        // 约 0.22 ms，这里能省掉大部分。
        if (baseCount[base] == 1 && aliveBase.count(base) != 0) return;
        HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                  pid);
        if (!proc) return;
        wchar_t img[MAX_PATH] = {};
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageNameW(proc, 0, img, &size) && size > 0) {
            const std::wstring key = NormalizePath(img);
            // 基名可能撞车（多个 python.exe 等）：只有全路径确实在候选里才算
            if (trayCandidates.find(key) != trayCandidates.end() &&
                alive.count(key) == 0) {
                if (!IsHelperProcessCommandLine(
                        QueryProcessCommandLine(proc))) {
                    alive.insert(key);
                    aliveBase.insert(base);
                    set.insert(key);
                }
            }
        }
        CloseHandle(proc);
    };

    if (ForEachProcessMatchingBasename(wantBase, consider)) return set;

    // 保底：NtQuerySystemInformation 不可用（极旧系统/被拦截）时退回 Toolhelp。
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return set;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID == 0) continue;
            const std::wstring base = ToLower(pe.szExeFile);
            if (wantBase.find(base) == wantBase.end()) continue;
            consider(pe.th32ProcessID, base);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return set;
}

std::vector<std::wstring> ReadRegisteredTrayRawPaths() {
    std::vector<std::wstring> paths;
    HKEY root = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kNotifyIconsKey, 0, KEY_READ,
                      &root) != ERROR_SUCCESS) {
        static bool warnedOnce = false;
        if (!warnedOnce) {
            warnedOnce = true;
            Logf(L"读取 NotifyIconSettings 失败（旧系统？托盘特性降级）");
        }
        return paths;
    }
    DWORD index = 0;
    for (;;) {
        wchar_t name[128] = {};
        DWORD nameLen = 127;
        if (RegEnumKeyExW(root, index++, name, &nameLen, nullptr, nullptr,
                          nullptr, nullptr) != ERROR_SUCCESS) {
            break;
        }
        HKEY sub = nullptr;
        if (RegOpenKeyExW(root, name, 0, KEY_READ, &sub) == ERROR_SUCCESS) {
            std::wstring exe = ReadRegString(sub, L"ExecutablePath");
            if (!exe.empty()) paths.push_back(exe);
            RegCloseKey(sub);
        }
    }
    RegCloseKey(root);
    return paths;
}

// 托盘图标注册表里该 exe 的「初始 Tooltip」。
//
// 为什么需要：Dock 条目的显示名取自 exe 的 FileDescription，而托盘图标的名字是
// 应用自己设的 Tooltip，两者经常互不包含。hotspot 就是这种情况：
//   条目名   = "hotspot - Everything-style NTFS file search launcher (C++/Win32)"
//   Tooltip  = "hotspot — 左键显示 · 右键菜单"
// 于是溢出弹窗里明明有它、名字匹配却始终失败，表现为「点 Dock 图标没反应」。
// 注册表 NotifyIconSettings 按 exe 路径持久化了这个名字，用它兜底最准。
std::wstring RegisteredTrayTooltipForExe(const std::wstring& exePath) {
    const std::wstring want = NormalizePath(exePath);
    if (want.empty()) return L"";
    static std::mutex mu;
    static std::unordered_map<std::wstring, std::wstring> cache;
    static ULONGLONG cacheAt = 0;
    const ULONGLONG now = GetTickCount64();
    std::lock_guard<std::mutex> lock(mu);
    if (now - cacheAt > kRunningPathsCacheMs) {
        cache.clear();
        cacheAt = now;
        HKEY root = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kNotifyIconsKey, 0, KEY_READ,
                          &root) == ERROR_SUCCESS) {
            DWORD index = 0;
            for (;;) {
                wchar_t name[128] = {};
                DWORD nameLen = 127;
                if (RegEnumKeyExW(root, index++, name, &nameLen, nullptr,
                                  nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
                    break;
                }
                HKEY sub = nullptr;
                if (RegOpenKeyExW(root, name, 0, KEY_READ, &sub) ==
                    ERROR_SUCCESS) {
                    const std::wstring exe =
                        ReadRegString(sub, L"ExecutablePath");
                    const std::wstring tip =
                        ReadRegString(sub, L"InitialTooltip");
                    RegCloseKey(sub);
                    if (!exe.empty() && !tip.empty()) {
                        const std::wstring key =
                            NormalizePath(ExpandKnownFolderPrefix(exe));
                        // 同一 exe 可能有多条（历史遗留 uid）：保留第一条
                        if (!key.empty() && cache.find(key) == cache.end()) {
                            cache[key] = tip;
                        }
                    }
                }
            }
            RegCloseKey(root);
        }
    }
    auto it = cache.find(want);
    return it == cache.end() ? L"" : it->second;
}

DWORD PidOf(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid;
}

std::wstring ImagePathOfPid(DWORD pid) {
    HANDLE proc =
        OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return L"";
    wchar_t img[MAX_PATH] = {};
    DWORD size = MAX_PATH;
    std::wstring out;
    if (QueryFullProcessImageNameW(proc, 0, img, &size) && size > 0) {
        out = NormalizePath(img);
    }
    CloseHandle(proc);
    return out;
}

bool IsCloaked(HWND hwnd) {
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked,
                                        sizeof(cloaked)))) {
        return cloaked != 0;
    }
    return false;
}

bool IsShellSystemClass(HWND hwnd) {
    wchar_t cls[64] = {};
    if (GetClassNameW(hwnd, cls, 63) <= 0) return false;
    return wcscmp(cls, L"Progman") == 0 ||
           wcscmp(cls, L"WorkerW") == 0 ||
           wcscmp(cls, L"SHELLDLL_DefView") == 0 ||
           wcscmp(cls, L"Shell_TrayWnd") == 0 ||
           wcscmp(cls, L"Shell_SecondaryTrayWnd") == 0 ||
           wcscmp(cls, L"XamlExplorerHostIslandWindow") == 0;
}

// 文件管理器窗口（explorer.exe 的 CabinetWClass / 旧版 ExploreWClass）：
// 尽管其宿主进程是基础设施，文件管理窗口本身是用户意义上的应用，
// Dock 的“来源 2”应以窗口为准放行（见 RefreshItems）
bool IsFileExplorerWindow(HWND hwnd) {
    wchar_t cls[64] = {};
    if (GetClassNameW(hwnd, cls, 63) <= 0) return false;
    return wcscmp(cls, L"CabinetWClass") == 0 ||
           wcscmp(cls, L"ExploreWClass") == 0;
}

// UWP 框架窗口的真实身份是其中 CoreWindow 所属的包进程
DWORD RealIdentityPidForFrame(HWND frame) {
    HWND core =
        FindWindowExW(frame, nullptr, L"Windows.UI.Core.CoreWindow", nullptr);
    if (!core) return 0;
    DWORD corePid = 0;
    GetWindowThreadProcessId(core, &corePid);
    return corePid;
}

struct WindowGroupContext {
    DWORD selfPid = 0;
    std::vector<std::pair<std::wstring, HWND>> ordered;  // Z 序
    // 单轮次内 pid→镜像路径缓存：多窗口应用（网易云等 5+ 顶层窗）
    // 同一 pid 反复查询会重复 OpenProcess，缓存后按进程只查一次
    std::unordered_map<DWORD, std::wstring> pathCache;
    // 单轮次内 pid→父pid 快照缓存：UI 宿主辅助进程归并（见 UiHostExeForPid）
    std::unordered_map<DWORD, DWORD> parentCache;
    // 单轮次内 pid→宿主应用路径：辅助进程多窗口时只解析一次父链
    std::unordered_map<DWORD, std::wstring> hostCache;
};

// 为“UI 宿主辅助进程”（如 steamwebhelper.exe）解析宿主应用 exe 路径
// （归一化小写）：沿父进程链（≤8 层）找 basename == appBase 的祖先进程。
// parentCache：pid→父pid 快照缓存（一次 EnumWindows 仅建一次，多窗口共享）。
// 解析失败返回空串 —— 调用方回退为原进程身份，行为无回归。
std::wstring UiHostExeForPid(WindowGroupContext* ctx, DWORD helperPid,
                             const UiHostMapping& m) {
    auto cached = ctx->hostCache.find(helperPid);
    if (cached != ctx->hostCache.end()) return cached->second;
    if (ctx->parentCache.empty()) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return L"";
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                ctx->parentCache[pe.th32ProcessID] = pe.th32ParentProcessID;
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    const std::wstring appBase(m.appBase);
    DWORD cur = helperPid;
    std::wstring host;
    for (int depth = 0; depth < 8; ++depth) {
        auto it = ctx->parentCache.find(cur);
        if (it == ctx->parentCache.end() || it->second == 0) break;
        cur = it->second;
        const std::wstring img = ImagePathOfPid(cur);
        if (img.empty()) continue;
        if (ToLower(PathBasename(img)) == appBase) {
            host = img;
            break;
        }
    }
    ctx->hostCache[helperPid] = host;  // 空值也缓存：同轮不再重复解析
    return host;
}

BOOL CALLBACK EnumAppWindowProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<WindowGroupContext*>(lParam);
    if (!ctx || !IsWindow(hwnd)) return TRUE;
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (IsShellSystemClass(hwnd)) return TRUE;
    if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex & WS_EX_TOOLWINDOW) != 0 && (ex & WS_EX_APPWINDOW) == 0) {
        return TRUE;
    }
    // DWM 查询是这一轮里最贵的一次调用：放到所有廉价过滤之后，
    // 让 cloaked 判定只落在“看起来像应用窗口”的少数窗口上。
    // 语义不变：cloaked 窗口无论何时被排除，结果都一样。
    if (IsCloaked(hwnd)) return TRUE;
    DWORD pid = PidOf(hwnd);
    if (pid == 0 || pid == ctx->selfPid) return TRUE;

    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 63);

    // 托盘回调消息窗（微信 Qt51514WxTrayIconMessageWindowClass 等）不是
    // 主窗口：正常时隐藏，但被错误唤起后会带真窗口尺寸，绝不能算“有窗口”
    if (wcsstr(cls, L"TrayIconMessage") != nullptr) return TRUE;

    std::wstring identity;
    auto it = ctx->pathCache.find(pid);
    if (it != ctx->pathCache.end()) {
        identity = it->second;
    } else {
        identity = ImagePathOfPid(pid);
        ctx->pathCache[pid] = identity;
    }
    if (identity.empty()) return TRUE;
    if (wcscmp(cls, L"ApplicationFrameWindow") == 0) {
        const DWORD realPid = RealIdentityPidForFrame(hwnd);
        if (realPid != 0) {
            const std::wstring real = ImagePathOfPid(realPid);
            if (!real.empty()) identity = real;
        }
    }

    // “UI 宿主辅助进程”归并：Steam 等应用的可见主窗口由辅助进程
    // （steamwebhelper.exe / CEF）承载，宿主进程（steam.exe）只做托盘
    // 驻留。按 exe 分组会出现“Steam【托盘】+ Steam WebHelper【窗口】”
    // 两条且托盘条无窗口可唤起；沿父进程链归并到宿主应用 exe，
    // 让该窗口进入宿主应用条目（与任务栏按 AppUserModelID 归并一致）。
    const UiHostMapping* hostMap =
        FindUiHostMapping(ToLower(PathBasename(identity)));
    if (hostMap) {
        const std::wstring host = UiHostExeForPid(ctx, pid, *hostMap);
        if (!host.empty()) {
            // 只记录一次（避免每轮询刷屏；与“固定项并入运行组”同模式）
            static std::unordered_set<std::wstring> mergedLogged;
            if (mergedLogged.insert(identity).second) {
                Logf(L"窗口归并到宿主应用：%ls → %ls",
                     PathBasename(identity).c_str(), host.c_str());
            }
            identity = host;
        }
    }
    ctx->ordered.emplace_back(identity, hwnd);
    return TRUE;
}

// ============================== DPI / 前台辅助 ==============================

void EnableDpiAwareness() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        using SetContextFn = BOOL(WINAPI*)(HANDLE);
        auto pSetContext = reinterpret_cast<SetContextFn>(
            GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (pSetContext &&
            pSetContext(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) {
            return;  // PER_MONITOR_AWARE_V2
        }
    }
    SetProcessDPIAware();
}

int QueryPrimaryDpi() {
    HDC hdc = GetDC(nullptr);
    const int dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);
    return dpi ? dpi : 96;
}

void ForceForegroundWindow(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;
    HWND fg = GetForegroundWindow();
    if (fg == hwnd) return;

    // 关键：不再使用 AttachThreadInput + BringWindowToTop 抢前台。
    // 这两个调用可能因为目标应用（特别是 Steam/CEF、资源管理器等）的
    // 窗口线程忙/未响应而阻塞；Dock 的低层鼠标钩子就运行在同一个 UI 线程上，
    // 一旦 UI 线程卡住，全局鼠标输入都会被卡死（只能键盘操作/按 Ctrl+Alt+Del）。
    //
    // 改为经典的 ALT 键模拟：先注入一次 ALT 让本线程获得设置前台权限，
    // 再 SetForegroundWindow。整个过程不附加任何线程输入队列，不会卡死。
    INPUT alt[2]{};
    alt[0].type = INPUT_KEYBOARD;
    alt[0].ki.wVk = VK_MENU;
    alt[1].type = INPUT_KEYBOARD;
    alt[1].ki.wVk = VK_MENU;
    alt[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, alt, sizeof(INPUT));

    if (IsIconic(hwnd)) {
        DWORD_PTR dummy = 0;
        SendMessageTimeoutW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0,
                            SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &dummy);
    }
    SetForegroundWindow(hwnd);
}

// 点击 Dock 图标并激活某应用窗口后,通知顶栏"聚焦该应用窗口"。
// 顶栏无条件跟随系统前台，前台事件本就会完成切换;此处由 Dock(切换的
// 发起方)直接指明目标窗口，省掉一拍事件延迟。
// target = nullptr 时由顶栏重读当前前台(托盘 UIA 触发场景:
// 窗口由应用自己的托盘处理器异步恢复,没有可预知的 HWND)。
void NotifyTopBarFocus(HWND target) {
    HWND bar = FindWindowW(L"DesktopTopBarWindow", nullptr);
    if (!bar || !IsWindow(bar)) return;
    PostMessageW(bar, kMsgTopBarFocus, 0, reinterpret_cast<LPARAM>(target));
}

RECT g_primaryWorkArea{};  // 主屏工作区缓存：鼠标移动热路径（LL 钩子/每帧）零系统调用

void RefreshPrimaryWorkArea() {
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &g_primaryWorkArea, 0);
}

RECT PrimaryWorkArea() {
    // 惰性兜底：首次调用或异常失效时重查；正常由启动、SPI_SETWORKAREA
    // 之后、WM_DPICHANGED/WM_DISPLAYCHANGE 与 DoPoll 保底刷新
    if (g_primaryWorkArea.right <= g_primaryWorkArea.left) {
        RefreshPrimaryWorkArea();
    }
    return g_primaryWorkArea;
}

// ============================== 任务栏控制 ==============================
// Dock 常驻期间隐藏 Windows 任务栏（含副屏任务栏），退出时恢复。
// 注意：ShowWindow(SW_HIDE) 只会让任务栏窗口消失，系统的工作区
// （SPI_GETWORKAREA）仍是任务栏占位时的旧值 —— 必须手动把工作区
// 扩为全屏，否则依赖工作区定位的程序（包括本 Dock）会停在任务栏
// 原有位置上方。恢复时同理，要把工作区还原为原值。

void RepositionDock(AppState& s, bool forceZOrder);  // 定义在下方（摆放）

RECT VirtualScreenRect() {
    RECT rc{
        GetSystemMetrics(SM_XVIRTUALSCREEN),
        GetSystemMetrics(SM_YVIRTUALSCREEN),
        GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN),
        GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN)};
    return rc;
}

// ============================== 「保持顶栏」模式 ==============================
// 见 keep_top.h 的模式语义。本段负责：按模式计算并写入工作区、重排已最大化的
// 窗口、以及把开关状态同步给顶栏。
//
// 为什么不注册 AppBar：本套件常驻期间隐藏系统任务栏并自行改写工作区，
// explorer 的 AppBar 协商会把这份自管工作区覆盖回去（互相打架）；
// 因此工作区一律由 Dock 单点写入，顶栏只管层级与全屏让位。

// 主屏整幅画面缓存：Dock 的贴底摆放/命中判定一律以它为准，绝不用工作区 ——
// 「保持顶栏」开启后工作区会被抬高（让出顶栏与 Dock 高度带），若还按工作区
// 摆放，Dock 会被自己预留出来的空间顶上去，越让越高（正反馈）。
RECT g_primaryScreen{};

void RefreshPrimaryScreen() {
    const RECT v = VirtualScreenRect();
    g_primaryScreen = v;
    // 多显示器时取主屏（Dock 常驻在带任务栏的那块屏）
    POINT origin{0, 0};
    const HMONITOR mon = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        g_primaryScreen = mi.rcMonitor;
    }
    (void)v;
}

RECT PrimaryScreenRect() {
    if (g_primaryScreen.right <= g_primaryScreen.left ||
        g_primaryScreen.bottom <= g_primaryScreen.top) {
        RefreshPrimaryScreen();
    }
    return g_primaryScreen;
}

bool EnsurePrimaryScreenCached() {
    if (g_primaryScreen.right <= g_primaryScreen.left ||
        g_primaryScreen.bottom <= g_primaryScreen.top) {
        RefreshPrimaryScreen();
    }
    return g_primaryScreen.right > g_primaryScreen.left;
}

// 顶栏窗口高度：顶栏未运行时退回 DPI 基准值（keep_top.h）
int TopBarHeightForWorkArea() {
    HWND bar = FindWindowW(L"DesktopTopBarWindow", nullptr);
    if (bar && IsWindow(bar)) {
        RECT rc{};
        if (GetWindowRect(bar, &rc) && rc.bottom > rc.top) {
            return rc.bottom - rc.top;
        }
    }
    return keeptop::DefaultBarHeightForDpi(g_state.dpi > 0 ? g_state.dpi : 96);
}

// 毛玻璃主体矩形（摆放/绘制阶段定义在下方）：保持顶栏让出的高度带必须与
// 真实绘制同源 —— 手写常量和公式曾经漏算悬停峰值项，算出的顶边比实际低 17px
RectF BodyRectFixed(float k, int winW, int winH);

// 毛玻璃主体（body）在客户区内的顶边 y：直接取 BodyRectFixed 的 Y，
// 与绘制/命中用同一份几何，避免「预留算出 64、实际画在 47」这类漂移。
// 框体高度恒定（悬停放大只让图标向上生长，边框不动），所以顶边不随悬停
// 抖动，工作区预留天然稳定，不会被每帧改写。
int KeepTopGlassTopLocal(const AppState& s) {
    const int winH = (s.winH > 0) ? s.winH : 0;
    if (winH <= 0) return 0;
    const float k = (s.scale > 0.f) ? s.scale : 1.f;
    const RectF body = BodyRectFixed(k, s.winW, winH);
    const int top = static_cast<int>(body.Y + 0.5f);
    return (top > 0 && top < winH) ? top : 0;
}

// 前置声明（定义在下方）：毛玻璃本体判定要用当前悬停峰值与触发条几何
float CurrentPeakScale(const AppState& s);
bool InDockStrip(POINT pt);

// 悬停判定区：毛玻璃本体在屏幕上的矩形（含极小容差）。
// 为什么不用整个窗口矩形：窗口比毛玻璃大一圈（左右各 14px 阴影预留 + 顶部
// 留白），而且旧实现把命中区一路延伸到屏幕底边 —— 用窗口矩形（或"窗口矩形
// ∪ 底边整段"）判「在 Dock 上」时，光标离毛玻璃还有十几像素、甚至还在玻璃
// 上方时就会触发悬停放大，用户看到的现象就是"还没碰到图形就 hover 了"。
// 这里以绘制用几何为准：只有光标真进了毛玻璃本体（含 2px 容差）才算在 Dock 上。
// 屏幕下缘那条 2px 展开触发条另有 InDockStrip 负责（收起态召唤），不在此放宽。
// 框体高度恒定（BodyRectFixed）：悬停时图标会顶出玻璃上沿，越界的那一小截
// 不算 Dock 本体；但下缘触发条仍算在有效区内，而"真离开"由钩子按窗口上边
// 兜底（见 ShowDesktopHookProc 的 topExit），所以不会因为图标顶出去就误收起。
bool PointInGlassBody(const AppState& s, POINT pt, int winYOverride = -1) {
    if (!s.hwnd || s.winW <= 0 || s.winH <= 0) return false;
    const float k = (s.scale > 0.f) ? s.scale : 1.f;
    const RectF body = BodyRectFixed(k, s.winW, s.winH);
    const int winY = (winYOverride >= 0) ? winYOverride : s.winY;
    const LONG tolX = 0;  // 左右不留余量：只认画出来的毛玻璃本体
    const LONG left = s.winX + static_cast<LONG>(body.X) - tolX;
    const LONG right = s.winX + static_cast<LONG>(body.X + body.Width) + tolX;
    const LONG top = winY + static_cast<LONG>(body.Y) - 1;  // 上边缘容差 1px
    // 下边缘取毛玻璃底边：窗口底部还留着 kShadowBottom 的阴影留白，不算"Dock"
    const LONG bottom =
        winY + static_cast<LONG>(body.Y + body.Height) + 1;
    return pt.x >= left && pt.x <= right && pt.y >= top && pt.y <= bottom;
}



// 常驻可见的 Dock 应让出的高度带（物理像素）。与「保持顶栏」开关无关：
// 只要 Dock 常驻可见（自动收起关闭），最大化窗口就必须停在这条带上方，
// 否则置顶的 Dock 会压住窗口底部内容。
//   自动收起开启 → Dock 平时收在屏幕外，不让（最大化窗口填满到屏幕底）；
//   自动收起关闭 → Dock 常驻可见，让出 Dock 高度带，使最大化窗口底边距
//                  **毛玻璃顶边** 恰好 keeptop::kMaxWindowToDockGapBase（2px）。
//
// 关键：让出的不是「窗口顶边以下」，而是「毛玻璃顶边 + 2px 以下」。
// Dock 窗口比毛玻璃本体大一圈（四周阴影预留 kShadowMargin + 顶部留白
// kPadTop，见 BodyRectFixed）：按窗口顶边让位时，最大化窗口与看得见的
// Dock 之间会空出 15px 以上（用户反馈「距离明显太远」的根因）。
//
// 毛玻璃顶边的屏幕坐标只与「窗口高 / DPI 缩放」有关，与窗口
// y 无关（body.Y = winH − 底边阴影 − 内容高 → glassTop = 底边阴影 + 内容高），
// 所以即使 Dock 此刻正收在屏幕外也能算准（不需要实时矩形）。
// 框体高度恒定（悬停不改边框高度）：顶边在任何时刻都等于静止态顶边，
// 不跟着每帧抖动 —— 否则工作区会随悬停反复改写，最大化窗口被反复重排。
int KeepTopDockReserve() {
    if (g_state.autoCollapse) {
        g_state.keepTopReserve = 0;
        return 0;
    }
    const RECT full = PrimaryScreenRect();
    const int gap = MulDiv(g_state.bottomGapBase, g_state.dpi, 96);
    const int winH = (g_state.winH > 0) ? g_state.winH : 0;
    if (winH <= 0) {
        g_state.keepTopReserve = 0;
        return 0;
    }

    // 毛玻璃顶边一律从 BodyRectFixed 推（与真实绘制同源），不再手写一份
    // 常量和公式 —— 曾经手写版漏算悬停峰值项，算出的顶边比真实值低 17px。
    // 窗口顶边的公式必须与 UpdateDockPosition 完全一致（含阴影补回量）。
    const int glassTopLocal = KeepTopGlassTopLocal(g_state);
    if (glassTopLocal <= 0) return 0;
    const float kScale = (g_state.scale > 0.f) ? g_state.scale : 1.f;
    const int glassBottomLocalKeep =
        winH - static_cast<int>(kShadowBottom * kScale + 0.5f);
    const int winYKeep = (full.bottom - gap - 1) - glassBottomLocalKeep;
    const int glassTopScreen = winYKeep + glassTopLocal;
    const int reserveGap =
        MulDiv(keeptop::kMaxWindowToDockGapBase, g_state.dpi, 96);

    // 工作区底边 = 毛玻璃顶边 − 间距 → 让出高度 = 屏幕底 − 工作区底边
    const int reserve = full.bottom - (glassTopScreen - reserveGap);
    g_state.keepTopReserve = reserve;  // 布局日志对账用（见 UpdateLayoutOneFrame）
    static int s_lastLoggedReserve = -1;
    if (reserve != s_lastLoggedReserve) {
        s_lastLoggedReserve = reserve;
        Logf(L"[保持顶栏] Dock 高度带：dpi=%d scale=%.3f winH=%d bottomGap=%d "
             L"毛玻璃顶边(局部)=%d 屏幕=%d 间距=%d → 让出=%d",
             g_state.dpi, g_state.scale, winH, gap, glassTopLocal,
             glassTopScreen, reserveGap, reserve);
    }
    if (reserve > 0 && reserve < (full.bottom - full.top) / 2) {
        return reserve;
    }
    return 0;
}

// 目标工作区（工作区唯一写入口的取值函数）。两段预留彼此独立：
//   顶部让出顶栏高度 —— 仅「保持顶栏」开启时。该模式下顶栏恒置顶且不被任何
//                        普通窗口遮挡，最大化窗口必须从顶栏以下开始。
//   底部让出 Dock 高度带 —— 只要 Dock 常驻可见（自动收起关闭）就让，与
//                        「保持顶栏」开关无关。Dock 是 WS_EX_TOPMOST 常驻窗，
//                        不让出时最大化窗口会一路填到屏幕底，整条 Dock 压在
//                        窗口内容上（毛玻璃半透明，窗口底部按钮被挡住）。
//                        KeepTopDockReserve() 在自动收起开启时返回 0 —— Dock
//                        平时收在屏幕外，最大化窗口应填满到屏幕底，不做无谓
//                        留白。
// 因此关闭「保持顶栏」不再等于整屏：自动收起关闭时仍要让出 Dock 带，
// 让位手法（ReserveWorkArea + RefitMaximizedWindowsToWorkArea）与顶栏同一套。
RECT KeepTopTargetWorkArea() {
    const RECT full = PrimaryScreenRect();
    const int topInset = g_state.keepTopEnabled ? TopBarHeightForWorkArea() : 0;
    return keeptop::ReserveWorkArea(full, topInset, KeepTopDockReserve());
}

// 把已最大化的窗口重排到新工作区。
// 实测（1920×1080 / Win11）：改工作区本身不会动已最大化的窗口，直接对它们
// SetWindowPos 也会被系统按最大化几何弹回；唯一有效的顺序是
// SW_RESTORE → SetWindowPos → SW_MAXIMIZE。
// 只处理「本屏、可见、带标题/边框的常规窗口」：全屏应用、无标题浮层
// （WS_EX_TOOLWINDOW）、子窗口、其它显示器上的窗口一律不碰。
void RefitMaximizedWindowsToWorkArea(const RECT& wa) {
    struct Ctx {
        const RECT* wa;
        int count;
    } ctx{&wa, 0};

    EnumWindows(
        [](HWND hwnd, LPARAM lp) -> BOOL {
            auto* c = reinterpret_cast<Ctx*>(lp);
            if (!IsWindowVisible(hwnd) || IsIconic(hwnd) ||
                !IsZoomed(hwnd)) {
                return TRUE;
            }
            const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if ((ex & WS_EX_TOOLWINDOW) != 0) return TRUE;
            if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
            if (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) return TRUE;
            // 只认本屏（Dock 所在显示器）
            HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL);
            if (!mon || mon != MonitorFromRect(c->wa, MONITOR_DEFAULTTONULL)) {
                return TRUE;
            }
            RECT rc{};
            if (!GetWindowRect(hwnd, &rc)) return TRUE;
            // 已经贴合目标工作区（含 DWM 不可见边框的 ±16px 容差）：不动
            const int tol = 16;
            const bool fits =
                rc.top >= c->wa->top - tol && rc.top <= c->wa->top + tol &&
                rc.bottom >= c->wa->bottom - tol &&
                rc.bottom <= c->wa->bottom + tol;
            if (fits) return TRUE;

            Logf(L"[保持顶栏] 重排最大化窗口 hwnd=0x%X 原矩形=(%d,%d,%d,%d) → "
                 L"工作区=(%d,%d,%d,%d)",
                 static_cast<unsigned>(reinterpret_cast<UINT_PTR>(hwnd)),
                 rc.left, rc.top, rc.right, rc.bottom, c->wa->left, c->wa->top,
                 c->wa->right, c->wa->bottom);
            ShowWindow(hwnd, SW_RESTORE);
            SetWindowPos(hwnd, nullptr, c->wa->left, c->wa->top,
                         c->wa->right - c->wa->left,
                         c->wa->bottom - c->wa->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            ShowWindow(hwnd, SW_MAXIMIZE);
            ++c->count;
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));
    if (ctx.count > 0) {
        Logf(L"[保持顶栏] 已重排 %d 个最大化窗口", ctx.count);
    }
}

// 幂等写入工作区：只在目标值与系统现值不同、或与上次写入值不同时才写。
// 不带 SPIF_SENDCHANGE（与本文件既有做法一致：广播 WM_SETTINGCHANGE 会
// 让 explorer 按任务栏占位重算工作区，把刚设置的值覆盖回去）。
void ApplyWorkArea(const RECT& wa, bool refitMaximized) {
    RECT cur{};
    const bool got =
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &cur, 0) != FALSE;
    const bool changed = !got || !keeptop::SameRect(cur, wa) ||
                         !keeptop::SameRect(g_state.workAreaApplied, wa);
    if (!changed) return;

    SystemParametersInfoW(SPI_SETWORKAREA, 0, const_cast<RECT*>(&wa), 0);
    g_state.workAreaApplied = wa;
    RefreshPrimaryWorkArea();  // 工作区缓存同步（Dock 摆放另用屏幕矩形）
    Logf(L"[保持顶栏] 工作区写入 = (%d,%d,%d,%d) 重排最大化窗口=%d", wa.left,
         wa.top, wa.right, wa.bottom, refitMaximized ? 1 : 0);
    if (refitMaximized) {
        // 让窗口管理器先完成工作区切换，再重排（避免用旧工作区算出旧几何）
        Sleep(60);
        RefitMaximizedWindowsToWorkArea(wa);
    }
}

// 模式工作区统一入口。两种模式都走这里（关闭时目标 = 整屏），因此退出模式
// 时工作区自动还原，无需额外分支。
void UpdateKeepTopWorkArea(AppState& s, bool refitMaximized) {
    if (!s.hwnd || !EnsurePrimaryScreenCached()) return;
    const RECT want = KeepTopTargetWorkArea();
    ApplyWorkArea(want, refitMaximized);
}

// ============ 托盘图标触发期间：任务栏临时可见的截止时刻 ============
// 这是**兜底**路径才用的开关，不是常态：任务栏被 Dock 隐藏时，shell 用久了会
// 把任务栏那套 XAML 宿主卸载掉（实测：同一台机器上隐藏状态下 DesktopWindowContentBridge
// 的 UIA 子树会由「10 个元素」变成空，此时可见区图标与溢出弹窗都枚举不到）。
// 这时临时显示任务栏让宿主重新渲染一次，再试最后一遍即可命中。
//
// 注意：不要把它当成常态——任务栏隐藏时托盘图标的 UIA Invoke **本来就是有效的**
// （实测：对可见区的 hotspot 图标 Invoke，任务栏保持隐藏，hotspot 窗口照常弹出），
// 所以正常路径不需要显示任务栏，也就没有任务栏闪烁。
//
// worker 线程临时显示任务栏前置位截止时刻，主线程 EnsureTaskbarHidden 在截止前
// 不抢收（否则刚显示就被隐藏，宿主渲染不完整）。
std::atomic<ULONGLONG> g_taskbarShowUntil{0};
constexpr ULONGLONG kTrayTaskbarShowMs = 3000;  // 临时显示任务栏的总时长上限

void HideTaskbar() {
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &g_state.savedWorkArea, 0);
    HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (tray) ShowWindow(tray, SW_HIDE);
    for (HWND sec = FindWindowExW(nullptr, nullptr,
                                  L"Shell_SecondaryTrayWnd", nullptr);
         sec;
         sec = FindWindowExW(nullptr, sec, L"Shell_SecondaryTrayWnd",
                             nullptr)) {
        ShowWindow(sec, SW_HIDE);
    }
    const RECT full = VirtualScreenRect();
    // 注意不能带 SPIF_SENDCHANGE：广播 WM_SETTINGCHANGE 后 explorer
    // 会按任务栏占位重算工作区，把刚设置的全屏值覆盖回去
    SystemParametersInfoW(SPI_SETWORKAREA, 0, const_cast<RECT*>(&full), 0);
    RefreshPrimaryWorkArea();  // 工作区已改为全屏，同步缓存
}

void ShowTaskbar() {
    HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (tray) ShowWindow(tray, SW_SHOW);
    for (HWND sec = FindWindowExW(nullptr, nullptr,
                                  L"Shell_SecondaryTrayWnd", nullptr);
         sec;
         sec = FindWindowExW(nullptr, sec, L"Shell_SecondaryTrayWnd",
                             nullptr)) {
        ShowWindow(sec, SW_SHOW);
    }
    if (g_state.savedWorkArea.right > g_state.savedWorkArea.left &&
        g_state.savedWorkArea.bottom > g_state.savedWorkArea.top) {
        // 同上：不带 SPIF_SENDCHANGE，避免 explorer 覆盖
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &g_state.savedWorkArea, 0);
    }
}

// 周期性保护：explorer 崩溃自动重启后任务栏会重建为可见，
// 轮询发现可见则再次隐藏（与 RefreshItems 同节奏，开销可忽略）
void EnsureTaskbarHidden(AppState& s) {
    // 托盘图标触发期间任务栏临时可见（见 g_taskbarShowUntil 注释）：不得抢收，
    // 否则溢出弹窗装配到一半就被隐藏，图标永远点不到
    if (GetTickCount64() < g_taskbarShowUntil.load(std::memory_order_relaxed)) {
        return;
    }
    bool touched = false;
    HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (tray && IsWindowVisible(tray)) {
        ShowWindow(tray, SW_HIDE);
        touched = true;
    }
    for (HWND sec = FindWindowExW(nullptr, nullptr,
                                  L"Shell_SecondaryTrayWnd", nullptr);
         sec;
         sec = FindWindowExW(nullptr, sec, L"Shell_SecondaryTrayWnd",
                             nullptr)) {
        if (IsWindowVisible(sec)) {
            ShowWindow(sec, SW_HIDE);
            touched = true;
        }
    }

    // 关键：任务栏即使已经处于隐藏状态，工作区也可能被 explorer/开始菜单/
    // 临时显示任务栏等操作重新改回“任务栏占位”值（例如底边从 1080 变成 1032）。
    // 原实现只在“本次发现任务栏可见并隐藏”时扩充工作区，导致这种隐藏但工作区
    // 未恢复的情况不会自愈，Dock 就会停在任务栏原位置上方。
    //
    // 「保持顶栏」模式下目标工作区不是整屏（顶部让出顶栏高度、视情况让出 Dock
    // 高度带），因此这里统一交给 UpdateKeepTopWorkArea 计算 —— 它按目标值与
    // 系统现值做幂等判定，关闭模式时目标即整屏，恢复路径同样覆盖。
    UpdateKeepTopWorkArea(s, /*refitMaximized=*/true);
    if (touched) RepositionDock(s, true);  // 任务栏隐藏，dock 重新贴底
}

// ============================== 显示桌面（右下角）+ 开始菜单（左下角）==============================
// Dock 常驻时任务栏隐藏，屏幕两角让位给 Windows 系统按钮语义：
//   右下角：显示桌面隐形按钮（与 Windows 显示桌面按钮同尺寸 12×48 逻辑像素），
//            点击 = Windows 的显示桌面（再点恢复）；
//   左下角：开始按钮隐形按钮（同尺寸），点击 = 触发 Win 键（打开/切换开始菜单），
//            等价于 Windows 开始按钮。
// 两者均由 WH_MOUSE_LL 低层鼠标钩子识别并吞掉点击，零窗口零像素遮挡，完全隐形。
//
// 关于系统 Win+D 与“组件被最小化”：
// 早期版本任务栏可见时，系统 Show Desktop 只最小化任务栏窗口，套件组件
// （WS_EX_NOACTIVATE 工具窗）天然被排除；任务栏被 Dock 隐藏后，shell 的
// Show Desktop 不再能按任务栏窗口组计算排除集，会把组件一并最小化。
// 不拦截 Win+D（拦截会破坏 Win 修饰键状态并引发 Start 菜单/切换语义问题），
// 而是让其正常发生并由 Dock 每帧自愈：组件窗口一旦被最小化立即 SW_RESTORE，
// 对用户可见的闪烁 ≤1 帧；普通应用窗口维持系统 Show Desktop 的原生行为。
// 右下角隐形按钮走自家 ToggleShowDesktop（显式排除套件组件，零窗口零像素）。

constexpr int kShowDesktopWLogical = 12;  // 隐形按钮宽（逻辑像素，与 Windows 按钮一致）
constexpr int kShowDesktopHLogical = 48;  // 隐形按钮高（逻辑像素，与 Windows 按钮一致）

HHOOK g_showDesktopHook = nullptr;
// 全屏应用让位（游戏全屏等）：UI 线程判定后置位，低层鼠标钩子线程每拍读取。
// 置位期间钩子彻底不介入 —— 不判角部、不吞任何点击、不投递进出场。
std::atomic<bool> g_fullscreenActive{false};
bool g_hookLeftDownOnDock = false;         // 低层钩子吞掉过 Dock 左键按下：抬起也须吞掉
bool g_hookMiddleDownOnDock = false;       // 低层钩子吞掉过 Dock 中键按下：抬起也须吞掉（配对防孤儿事件）
bool g_hookPressOnDock = false;            // 左键在 Dock 上按下且未抬起（固定区拖拽重排的按钮态跟踪）
bool g_hookLeftDownGlobal = false;         // 全局左键按住态：LL 事件流直接记录。
                                           // 不用 GetAsyncKeyState —— 注入事件/输入隔离下
                                           // 该查询可能恒为 0（实测），拖拽推进会被漏掉。
bool g_hookLastOnDock = false;             // 低层钩子线程本地：上次“在 Dock”状态
DWORD g_hookThreadId = 0;                  // WH_MOUSE_LL 钩子专用线程 ID
std::thread g_hookThread;                  // WH_MOUSE_LL 钩子专用线程
std::vector<HWND> g_showDesktopMinimized;  // 本次显示桌面最小化的窗口（再点恢复）
bool g_showDesktopActive = false;          // 显示桌面状态（true=再点恢复）

// 屏幕角部点击区（主屏物理坐标；尺寸随 DPI 缩放，与 Windows 按钮一致）
bool InCornerZone(POINT pt, bool left) {
    const int w = MulDiv(kShowDesktopWLogical, g_state.dpi, 96);
    const int h = MulDiv(kShowDesktopHLogical, g_state.dpi, 96);
    const int sw = GetSystemMetrics(SM_CXSCREEN);
    const int sh = GetSystemMetrics(SM_CYSCREEN);
    if (pt.y < sh - h || pt.y >= sh) return false;
    if (left) return pt.x >= 0 && pt.x < w;
    return pt.x >= sw - w && pt.x < sw;
}

// 左上角触发角（主屏物理坐标；同尺寸，贴屏幕左上缘）。
// 注意与左下/右下角的竖直判据相反：上边缘从 y=0 向下延伸 h。
// 点击 = 展开/收起顶栏当前应用的音量面板。
bool InTopLeftCornerZone(POINT pt) {
    const int w = MulDiv(kShowDesktopWLogical, g_state.dpi, 96);
    const int h = MulDiv(kShowDesktopHLogical, g_state.dpi, 96);
    return pt.x >= 0 && pt.x < w && pt.y >= 0 && pt.y < h;
}

// 触发 Win 键（干净的一下：按下+弹起，等同系统开始按钮），打开/切换开始菜单
void TriggerWinKey() {
    INPUT in[2]{};
    in[0].type = INPUT_KEYBOARD;
    in[0].ki.wVk = VK_LWIN;
    in[1].type = INPUT_KEYBOARD;
    in[1].ki.wVk = VK_LWIN;
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, in, sizeof(INPUT));
}

// 套件组件顶层窗口（自愈缓存：Win+D 被最小化时立即恢复）
// 类名与各组件源码一致；MyWigetsTrayWindow 通常隐藏，不影响判断
std::vector<HWND> g_suiteWindows;

// 是否为套件组件窗口（类名判定：显式归属，防御同名窗口）
bool IsSuiteWindowClass(HWND hwnd) {
    if (!hwnd) return false;
    wchar_t cls[64] = {};
    if (GetClassNameW(hwnd, cls, 63) <= 0) return false;
    static const wchar_t* kSuiteCls[] = {
        L"DesktopTopBarWindow", L"DesktopAnalogClockWindow",
        L"DesktopCalendarWindow", L"DesktopLauncherWindow",
        L"MyWigetsTrayWindow",
    };
    for (const wchar_t* c : kSuiteCls) {
        if (wcscmp(cls, c) == 0) return true;
    }
    return false;
}

void RefreshSuiteWindowCache() {
    g_suiteWindows.clear();
    EnumWindows(
        [](HWND hwnd, LPARAM) -> BOOL {
            if (IsSuiteWindowClass(hwnd)) g_suiteWindows.push_back(hwnd);
            return TRUE;
        },
        0);
}

// 每帧调用：任何套件组件被最小化（系统 Win+D 的 Show Desktop 残留）
// 立即恢复 —— 保证“Win+D 不影响组件隐藏”
void HealMinimizedSuiteWindows() {
    for (HWND w : g_suiteWindows) {
        if (IsWindow(w) && IsIconic(w)) {
            ShowWindow(w, SW_RESTORE);
            Logf(L"显示桌面自愈：恢复被系统最小化的组件窗口 0x%X",
                 static_cast<unsigned>(reinterpret_cast<UINT_PTR>(w)));
        }
    }
}

// 自家套件进程（exe 基名）：显示桌面时绝不最小化
bool IsOwnSuitePid(DWORD pid) {
    if (pid == 0 || pid == GetCurrentProcessId()) return true;
    const std::wstring img = ImagePathOfPid(pid);
    if (img.empty()) return false;
    const std::wstring base = ToLower(PathBasename(img));
    for (const wchar_t* name : kSelfExclusions) {
        if (base == name) return true;  // 表内全部为小写
    }
    return false;
}

// 是否为“显示桌面”应最小化的窗口：可见、未最小化、非桌面/系统/套件组件。
bool ShouldShowDesktopMinimize(HWND hwnd) {
    if (!IsWindowVisible(hwnd)) return false;  // 隐藏窗不动
    if (IsIconic(hwnd)) return false;          // 已最小化不动
    if (IsCloaked(hwnd)) return false;         // UWP 幽灵窗不动
    if (GetWindow(hwnd, GW_OWNER)) return false;  // 跟随属主
    if (IsShellSystemClass(hwnd)) return false;   // 桌面/任务栏本体
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 63);
    if (wcsstr(cls, L"Ghost") || wcsstr(cls, L"Island")) {
        return false;
    }
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    // 工具窗（无任务栏按钮）与系统热键窗：不参与显示桌面
    if ((ex & WS_EX_TOOLWINDOW) != 0 && (ex & WS_EX_APPWINDOW) == 0) {
        return false;
    }
    if (IsOwnSuitePid(PidOf(hwnd))) return false;  // 自家组件永不隐藏
    return true;
}

// 当前是否还有“应该被显示桌面最小化”的可见窗口：
// 展示桌面后新打开的窗口、或被用户手动恢复的旧窗口都算。
bool HasVisibleShowDesktopCandidate() {
    bool found = false;
    EnumWindows(
        [](HWND hwnd, LPARAM lp) -> BOOL {
            auto* p = reinterpret_cast<bool*>(lp);
            if (ShouldShowDesktopMinimize(hwnd)) {
                *p = true;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&found));
    return found;
}

// 最小化全部“应显示桌面”的可见窗口，并追加到恢复列表。
// 返回本次新增进恢复列表的窗口数量（已恢复过的旧窗口不重复计入）。
int MinimizeShowDesktopCandidates() {
    int added = 0;
    EnumWindows(
        [](HWND hwnd, LPARAM lp) -> BOOL {
            if (!ShouldShowDesktopMinimize(hwnd)) return TRUE;
            ShowWindow(hwnd, SW_MINIMIZE);
            auto* p = reinterpret_cast<int*>(lp);
            if (std::find(g_showDesktopMinimized.begin(),
                          g_showDesktopMinimized.end(), hwnd) ==
                g_showDesktopMinimized.end()) {
                g_showDesktopMinimized.push_back(hwnd);
                ++*p;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&added));
    return added;
}

// 显示桌面：最小化除桌面/系统/套件组件外的全部可见顶层窗口；
// 处于显示桌面状态时再次调用则恢复上次最小化的窗口（与 Windows 一致）。
// 修正：若展示桌面后用户又打开了新窗口（或手动恢复了旧窗口），第二次点击
// 不应无脑恢复上次窗口，而应先继续把这些可见窗口最小化、保持桌面态；
// 只有桌面已经真正干净时，再点才恢复上次最小化的全部窗口。
void ToggleShowDesktop() {
    if (g_showDesktopActive) {
        if (HasVisibleShowDesktopCandidate()) {
            const int n = MinimizeShowDesktopCandidates();
            Logf(L"显示桌面：检测到新窗口，继续最小化 %d 个", n);
            return;
        }

        const size_t n = g_showDesktopMinimized.size();
        for (HWND w : g_showDesktopMinimized) {
            if (IsWindow(w) && IsIconic(w)) ShowWindow(w, SW_RESTORE);
        }
        g_showDesktopMinimized.clear();
        g_showDesktopActive = false;
        Logf(L"显示桌面：恢复上次最小化的 %zu 个窗口", n);
        return;
    }

    g_showDesktopMinimized.clear();
    const int n = MinimizeShowDesktopCandidates();

    // 没有任何窗口需要最小化时（如已在桌面态）不进入“恢复”状态，
    // 下次点击重新尝试最小化 —— 与 Windows 的显示桌面语义一致
    g_showDesktopActive = n > 0;
    Logf(L"显示桌面：最小化 %d 个窗口", n);
}

// 交互动作定义在下方；低层鼠标钩子只采集点击并投递给 WndProc 统一执行
// （透明底部空隙/贴底边缘可能收不到窗口消息，钩子负责命中采集）
int HitIndexAt(AppState& s, float x, float y);
// iconClick = 直接点击 Dock 图标（含固定区松手判定）；false = 右键菜单的
// 「打开全部窗口 / 最小化所有窗口」显式窗口操作。托盘图标应用在 iconClick
// 时按「有未最小化窗口→最小化全部；否则→点击托盘图标」处理，菜单则保留
// 显式窗口语义。
void ToggleFocusOrLaunch(AppState& s, size_t idx, bool iconClick);
void SetFrameCadence(AppState& s, bool fast);
void SyncTopBarDockState(AppState& s, bool force);  // 顶栏联动：展开/收起态同步（定义在下方）
void UpdateKeepTopWorkArea(AppState& s, bool refitMaximized);  // 保持顶栏：工作区（定义在下方）
bool ReloadDockConfigFromRegistry(AppState& s);  // 配置轮询：外部改动拉回（定义在下方）
uint64_t MakeSignature(const AppState& s);       // 内容签名（定义在下方）

// 关闭后清理：事件路径只安排一次性宽限，不做周期轮询。
bool IsResidualThirdParty(const DockItem& item);
void MaybeScheduleResidualForItem(AppState& s, const DockItem& item,
                                  bool afterOpen = false);
void CancelResidualForApp(AppState& s, const std::wstring& key);
void ReconcileResidualDue(AppState& s);
void SeedResidualStartupSweep(AppState& s);
void ArmResidualTimer(AppState& s);
void StartResidualWorker(HWND hwnd);
void StopResidualWorker();
void DrainResidualResults(AppState& s);
bool ResidualTrayProbe(const appcleanup::CleanupRequest& request,
                       const std::vector<DWORD>& pids);
bool ServiceGuardInstalled();
void RequestServiceGuard(AppState& s, const std::wstring& action,
                         const std::wstring& appKey,
                         const std::wstring& pinKey);
void EnsureServiceGuardRestoredForApp(AppState& s, const std::wstring& key,
                                      const std::wstring& pinKey);
void ToggleServiceGuard(AppState& s);
void ManageServiceGuard(AppState& s);
void ApplyKeepTopEnabled(AppState& s, bool enabled, bool refitMaximized);  // 定义在下方
void ToggleKeepTopFromMenu(AppState& s);  // 右键菜单切换「保持顶栏」（定义在下方）
void RequestCloseByIndex(AppState& s, size_t idx);  // 中键关闭：固定项隐藏圆点，临时项直接移除
size_t FindItemByKey(AppState& s, const std::wstring& key);          // 按 key 定位条目
std::wstring PinLookupKeyFor(const DockItem& item);  // 条目 → 固定项反查 key（定义在下方）
void BeginDockPress(AppState& s, size_t idx, POINT pt);              // 固定区按下
void ProcessDockDragMove(AppState& s);                               // 拖拽推进
void ProcessDockDragUp(AppState& s, POINT client);                   // 松手收尾

// 展开触发条：与 Dock 栏同宽（含当前呈现宽度）、高 2px（随 DPI）的
// 屏幕下边缘区域；光标触碰即从收起状态升起
bool InDockStrip(POINT pt) {
    const int h = MulDiv(kDockStripHeightLogical, g_state.dpi, 96);
    const int bottom = PrimaryScreenRect().bottom;  // 贴底一律用整幅画面底边
    // 含 bottom 这一行：物理屏幕最底像素/贴边时系统可能报 sh-1、sh 或 sh+1，
    // 一律算 Dock 有效区，避免最低一列丢失悬停/点击。上界再放宽 2px，
    // 吸收光标贴底时坐标在 sh-1/sh/sh+1 之间的抖动（否则 onDock 每秒
    // 在 0/1 间高频翻转，触发收起-展开往返与消息风暴）。
    if (pt.y < bottom - h || pt.y > bottom + 2) return false;
    return pt.x >= g_state.winX && pt.x < g_state.winX + g_state.winW;
}

// 光标是否算「在 Dock 上」= 在毛玻璃本体上，或碰到屏幕下缘的展开触发条。
// 悬停放大、悬停提示、点击采集/吞掉、展开保持共用这一个口径（钩子线程与
// 帧自愈同源）。winYOverride：帧自愈路径传入「本帧目标窗口顶边」（含收起
// 偏移），避免用上一帧的 winY 把刚离开的光标误判回玻璃上。
bool OnDockPointer(const AppState& s, POINT pt, int winYOverride = -1) {
    return PointInGlassBody(s, pt, winYOverride) || InDockStrip(pt);
}

// 点是否位于 Dock 有效交互区。
//
// 注意：这里**不能**用整个 Dock 窗口矩形。窗口比毛玻璃本体大一圈（上方
// 阴影/留白、左右阴影预留），而且矩形还一直延伸到屏幕底边；低层鼠标钩子
// 用它来决定「吞掉点击」时，那圈看不见的区域会把点击从下方窗口手里抢走。
// 实测（Dock 静止、BottomGap=4）：窗口 y=971..1082，看得见的毛玻璃只有
// y=1018..1075 —— 于是毛玻璃上方 47px 整条带内的点击（正好压在下方窗口的
// 底栏按钮上）全部被 Dock 吞掉，按钮点不动。
// 因此口径与悬停一致：毛玻璃本体 ∪ 屏幕下缘 2px 触发条。
// 钩子线程只读 UI 线程维护的缓存几何，绝不调用 GetWindowRect /
// SystemParametersInfo 等可能等待 UI 线程的函数（否则 UI 线程一阻塞，
// 钩子线程被拖住，全局鼠标卡死）。
bool PointInDockOrStrip(POINT pt) {
    return OnDockPointer(g_state, pt);
}

// 低层钩子收到的光标坐标是"未裁剪"的原始位置：光标贴住屏幕外缘（如贴底）
// 继续推动时，系统把真实光标钳制在虚拟屏内，但递交给钩子的位置仍带原始
// 增量，可任意越界（实测贴底每次 +3/-5 推动即出现 y=1602/1605，大增量可到
// 1650+）。若直接用该越界值做"是否在 Dock"判定，贴底继续向下推动会被误判
// 为已离开 → 收起；随后帧自愈用真实（钳制后）坐标又判为"仍在 Dock" →
// 立即取消收起，形成"先向下收起再迅速展开"的往返跳动（贴底推动时 Dock
// 上下抖动的根因）。因此凡是要用光标位置做"在 Dock / 角部"判定，一律先
// 按虚拟屏边界钳制原始坐标（钳制结果 == 系统对真实光标的钳制位置）。
POINT RealHookPoint(MSLLHOOKSTRUCT* ms) {
    POINT pt = ms->pt;
    const RECT v = VirtualScreenRect();
    if (pt.x < v.left) pt.x = v.left;
    else if (pt.x >= v.right) pt.x = v.right - 1;
    if (pt.y < v.top) pt.y = v.top;
    else if (pt.y >= v.bottom) pt.y = v.bottom - 1;
    return pt;
}

// 收起方向：上方/左侧/右侧离开，或越过有效区下缘（如移到主屏下方的副屏）
// 才收起；底部离开但仍在有效区（空隙/触发条/贴边容差）内则不收起。
// wasOnDock 只在收起触发时复位（环带中间区域不复位），缓慢离开一样触发。
LRESULT CALLBACK ShowDesktopHookProc(int code, WPARAM wParam, LPARAM lParam) {
    // 本回调运行在专用的 WH_MOUSE_LL 钩子线程上，绝不阻塞/等待 UI 线程。
    // 职责仅限：采集点击（投递 kMsgHookClick）、检测进入/离开 Dock（投递
    // kMsgHookMouse），以及成对吞掉 Dock 上的左键按下/抬起。
    if (code == HC_ACTION) {
        auto* ms = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam);

        // 全局左键状态：LL 钩子事件流直接记录（注入事件同样可见）。
        // 置于 menuOpen 分支之前 —— 菜单期间放行的事件也参与状态维护。
        if (wParam == WM_LBUTTONDOWN || wParam == WM_LBUTTONDBLCLK) {
            g_hookLeftDownGlobal = true;
        } else if (wParam == WM_LBUTTONUP) {
            g_hookLeftDownGlobal = false;
        }

        // 全屏应用（游戏全屏等）运行期间：钩子彻底不介入。
        // 不判屏幕角部、不吞任何点击（按下/抬起/中键一并放行，全部交给
        // 全屏应用自己处理），也不投递进出场；按钮配对与进场状态一并复位，
        // 退出全屏后按光标实际位置重新判定进出场。
        // 放行/恢复各记一条日志（每次让位只记一次，不刷屏）：这是"全屏期间
        // 钩子确实在跑且确实没介入"的直接证据。
        static bool s_bypassLogged = false;  // 钩子线程本地
        if (g_fullscreenActive.load(std::memory_order_relaxed)) {
            if (!s_bypassLogged) {
                s_bypassLogged = true;
                Logf(L"[全屏] 低层鼠标钩子进入放行态：不判角部/不吞点击/不投递进出场");
            }
            g_hookLeftDownOnDock = false;
            g_hookMiddleDownOnDock = false;
            g_hookPressOnDock = false;
            g_hookLastOnDock = false;
            return CallNextHookEx(nullptr, code, wParam, lParam);
        }
        if (s_bypassLogged) {
            s_bypassLogged = false;
            Logf(L"[全屏] 低层鼠标钩子恢复介入：全屏已退出，角部/触发条/点击采集照常");
        }

        // 右键菜单（TrackPopupMenu）打开期间，低层钩子必须完全放行鼠标事件，
        // 否则菜单项一旦落在 Dock 命中区内就会被 Dock 吞掉，导致菜单点了没反应。
        if (g_state.menuOpen) {
            // 放行同时维护配对状态：菜单期到达的“抬起”，其“按下”可能早已
            // 被吞（或反之）——此时清掉配对标志，否则菜单关闭后残留标志会
            // 吞掉下一次无关的抬起，制造孤儿按键（下方应用点不动）。
            if (wParam == WM_LBUTTONUP) g_hookLeftDownOnDock = false;
            else if (wParam == WM_MBUTTONUP) g_hookMiddleDownOnDock = false;
            g_hookPressOnDock = false;  // 菜单期一律视为非拖拽
            return CallNextHookEx(nullptr, code, wParam, lParam);
        }

        // 统一真实（钳制后）光标位置：见 RealHookPoint 的说明，钩子原始
        // 坐标在屏幕外缘可越界，所有判定都必须用钳制后的物理真值。
        const POINT pt = RealHookPoint(ms);

        if (wParam == WM_MOUSEMOVE) {
            const bool onDock = PointInDockOrStrip(pt);
            if (onDock != g_hookLastOnDock) {
                g_hookLastOnDock = onDock;
                // lParam 携带触发本次状态翻转的光标位置（钳制后的真值）：
                // UI 线程用它判断离开方向（上/左/右 = 收起），避免 UI 线程
                // 再次 GetCursorPos 读到抖动后的新位置，导致贴顶离开判定
                // 失败、收起永不触发。
                PostMessageW(g_state.hwnd, kMsgHookMouse, onDock ? 1 : 0,
                             MAKELPARAM(pt.x, pt.y));
            }
            // 固定区拖拽重排：左键在 Dock 按下且仍在按住 → 持续投递“移动”，
            // UI 线程据此推进拖拽（阈值判定/重排/幽灵）。坐标由 UI 每帧读取
            // 物理光标自愈，这里只做还在拖的踢帧信令。
            if (g_hookPressOnDock && g_hookLeftDownGlobal) {
                PostMessageW(g_state.hwnd, kMsgDockDrag, kDockDragMove, 0);
            }
        } else if (wParam == WM_MOUSEHWHEEL) {
            // 触控板双指左右滑动 = 水平滚轮：光标在 Dock 上时转成「切换应用」
            // 的选取事件（wParam = 带符号 delta，lParam = 光标屏幕坐标），并
            // 吞掉原消息 —— 否则它会落到 Dock 窗口（无害）或下方窗口（误滚动）。
            // 只在 Dock 已展开时接管：收起态下光标还贴在触发条上，此时滑动会
            // 把选中项带到屏幕外看不见的图标上（展开由触碰触发条负责）。
            if (g_state.collapseOffset < 1.0f && PointInDockOrStrip(pt)) {
                const short delta = static_cast<short>(HIWORD(ms->mouseData));
                PostMessageW(g_state.hwnd, kMsgDockSwipe,
                             static_cast<WPARAM>(delta),
                             MAKELPARAM(pt.x, pt.y));
                return 1;
            }
        } else if (wParam == WM_LBUTTONDOWN || wParam == WM_LBUTTONUP ||
                   wParam == WM_LBUTTONDBLCLK) {
            // 双击的第二拍系统以 WM_LBUTTONDBLCLK 到达，语义等同“按下”：
            // 必须与按下同路径处理并成对吞掉，否则 DBLCLK 及其后续抬起会
            // 作为无伴生按下的孤儿序列穿透到 Dock 下方窗口。
            const bool isDown =
                wParam == WM_LBUTTONDOWN || wParam == WM_LBUTTONDBLCLK;
            if (isDown && InTopLeftCornerZone(pt)) {
                // 左上角触发角：展开/收起顶栏当前应用的音量面板。
                // 顶栏让位时（当前聚焦窗口压着它）角区被应用窗口盖住，
                // 只有角部全局钩子才能保证"窗口盖住顶栏也能触发"
                // （与左下/右下角一致）。
                // 仅当顶栏在运行时才吞掉点击（顶栏关闭时角区下方窗口可点，
                // 避免吃掉一个无声无息的 12×48 区域）。
                HWND bar = FindWindowW(L"DesktopTopBarWindow", nullptr);
                if (bar && IsWindow(bar)) {
                    PostMessageW(g_state.hwnd, kMsgHookClick,
                                 kHookClickTopLeftVolume, 0);
                    g_hookLeftDownOnDock = true;
                    return 1;  // 吞掉：点击不穿透到下方窗口
                }
                // 顶栏未运行：不吞，继续走下方常规路径
            }
            if (isDown && InCornerZone(pt, true)) {
                // 左下角：仿 Windows 开始按钮 —— 触发 Win 键（打开开始菜单）
                PostMessageW(g_state.hwnd, kMsgHookClick, kHookClickStart, 0);
                g_hookLeftDownOnDock = true;
                return 1;  // 吞掉：点击不穿透到下方窗口
            }
            if (isDown && InCornerZone(pt, false)) {
                // 右下角：显示桌面（再点恢复）
                PostMessageW(g_state.hwnd, kMsgHookClick,
                             kHookClickShowDesktop, 0);
                g_hookLeftDownOnDock = true;
                return 1;  // 吞掉：点击不穿透到下方窗口
            }

            // 只采集 Dock/透明底部缝隙/贴底边缘的点击，动作由 UI 线程执行。
            // 诊断：每次被吞掉的按下都记一行（含窗口矩形与毛玻璃矩形），
            // 用来对账「哪个区域偷走了点击」——窗口底栏按钮点不动时可据此定位。
            if (isDown && PointInDockOrStrip(pt)) {
                // 诊断（只记毛玻璃外的吞点，每次位置变化记一条，不刷屏）：
                // 毛玻璃内的点击本来就是 Dock 自己的，无需记录；毛玻璃外仍被
                // 吞掉才是「偷走下方窗口点击」的证据。
                {
                    const float kLog = (g_state.scale > 0.f) ? g_state.scale : 1.f;
                    // 与命中/绘制同源：框体恒定，不再按当前峰值算
                    const RectF bodyLog =
                        BodyRectFixed(kLog, g_state.winW, g_state.winH);
                    const int bL = g_state.winX + static_cast<int>(bodyLog.X);
                    const int bT = g_state.winY + static_cast<int>(bodyLog.Y);
                    const int bR = bL + static_cast<int>(bodyLog.Width);
                    const int bB = bT + static_cast<int>(bodyLog.Height);
                    const bool onGlass = pt.x >= bL && pt.x <= bR &&
                                         pt.y >= bT && pt.y <= bB;
                    static int s_lastOutsideX = -1;
                    static int s_lastOutsideY = -1;
                    if (!onGlass &&
                        (pt.x != s_lastOutsideX || pt.y != s_lastOutsideY)) {
                        s_lastOutsideX = pt.x;
                        s_lastOutsideY = pt.y;
                        Logf(L"[吞点] 毛玻璃外吞掉按下 光标=(%d,%d) "
                             L"毛玻璃=(%d,%d..%d,%d) 窗口=(%d,%d..%d,%d) "
                             L"触发条=%d —— 若非期望请上报",
                             pt.x, pt.y, bL, bT, bR, bB, g_state.winX,
                             g_state.winY, g_state.winX + g_state.winW,
                             g_state.winY + g_state.winH,
                             InDockStrip(pt) ? 1 : 0);
                    }
                }
                float mx = static_cast<float>(pt.x - g_state.winX);
                float my = static_cast<float>(pt.y - g_state.winY);
                // 空隙处于窗口矩形下方时，按最近有效边缘处理
                if (my >= static_cast<float>(g_state.winH)) {
                    my = static_cast<float>(g_state.winH) - 1.f;
                }
                PostMessageW(
                    g_state.hwnd, kMsgHookClick, kHookClickDockLeft,
                    MAKELPARAM(static_cast<short>(mx), static_cast<short>(my)));
                g_hookLeftDownOnDock = true;
                g_hookPressOnDock = true;  // 进入拖拽重排的按钮态跟踪
                return 1;
            }

            // 未在上面 return 的按下 = 不是 Dock/角部消费的按下：
            // 清除可能残留的旧“钩子吞掉按下”状态，避免误吞后续普通抬起。
            if (isDown) {
                g_hookLeftDownOnDock = false;
                g_hookPressOnDock = false;
            }

            // 如果按下是被上面吞掉的（Dock/角部），对应的抬起也要吞掉，
            // 否则系统会把一个没有按下的“孤儿抬键”派给资源管理器等窗口，
            // 造成鼠标按钮状态错乱、点击失效。
            if (wParam == WM_LBUTTONUP && g_hookLeftDownOnDock) {
                g_hookLeftDownOnDock = false;
                if (g_hookPressOnDock) {
                    g_hookPressOnDock = false;
                    // 松手：投递拖拽结束（lParam = 屏幕物理坐标，UI 转客户坐标）。
                    // 即使松手时已离开 Dock（拖出取消/移出重排），也照常投递，
                    // 由 UI 按松手点位置决定“重排 / 取消”。
                    PostMessageW(g_state.hwnd, kMsgDockDrag, kDockDragUp,
                                 MAKELPARAM(pt.x, pt.y));
                }
                return 1;
            }
        } else if (wParam == WM_MBUTTONDOWN || wParam == WM_MBUTTONUP) {
            // 中键必须成对处理：早期实现只吞 Dock 区内“抬起”、放行“按下”，
            // 按下会穿透到 Dock 下方窗口，而该应用随后永远等不到抬起
            // （进入自动滚动/中键拖拽捕获态，吞掉其后全部鼠标输入，
            // 即“Dock 外界面点不动、键盘正常”的元凶）。
            // 现在：按下落在 Dock 有效区同样吞掉，抬起按配对吞掉并投递关闭。
            if (wParam == WM_MBUTTONDOWN) {
                if (PointInDockOrStrip(pt)) {
                    g_hookMiddleDownOnDock = true;
                    return 1;
                }
                // 按下发生在 Dock 之外：清除残留配对标志，绝不让它吞掉
                // 下方应用自己的抬起（孤儿抬键同样会破坏窗口按钮状态）。
                g_hookMiddleDownOnDock = false;
            }
            if (wParam == WM_MBUTTONUP && g_hookMiddleDownOnDock) {
                g_hookMiddleDownOnDock = false;
                // 与窗口内中键一致：底部空隙/贴边也能中键关闭，并立即隐藏圆点。
                // 同样只采集，投递到 UI 线程后执行（避免钩子内做窗口管理）。
                if (PointInDockOrStrip(pt)) {
                    float mx = static_cast<float>(pt.x - g_state.winX);
                    float my = static_cast<float>(pt.y - g_state.winY);
                    if (my >= static_cast<float>(g_state.winH)) {
                        my = static_cast<float>(g_state.winH) - 1.f;
                    }
                    PostMessageW(
                        g_state.hwnd, kMsgHookClick, kHookClickDockMiddle,
                        MAKELPARAM(static_cast<short>(mx),
                                   static_cast<short>(my)));
                }
                return 1;
            }
            // 按下未被吞（发生在 Dock 之外）：抬起也放行 —— 绝不吞掉
            // 无关窗口的抬起，避免破坏其按钮配对状态。
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

// WH_MOUSE_LL 钩子线程：把低层鼠标钩子从 UI 线程隔离出来。
// 这样即使 UI 线程在窗口操作/刷新上偶发阻塞，也不会把全局鼠标输入拖死；
// 鼠标钩子线程总能及时返回，键盘/鼠标不会整体失去响应。
DWORD WINAPI ShowDesktopHookThreadProc(LPVOID) {
    g_hookThreadId = GetCurrentThreadId();
    g_hookLastOnDock = false;
    g_hookPressOnDock = false;   // 钩子线程本地按钮态：开启即复位
    g_hookLeftDownGlobal = false;
    g_showDesktopHook = SetWindowsHookExW(
        WH_MOUSE_LL, ShowDesktopHookProc, GetModuleHandleW(nullptr), 0);
    if (!g_showDesktopHook) {
        Logf(L"显示桌面钩子安装失败（err=%lu）", GetLastError());
    }
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_showDesktopHook) {
        UnhookWindowsHookEx(g_showDesktopHook);
        g_showDesktopHook = nullptr;
    }
    return 0;
}

// 安装/卸载右下角显示桌面钩子（失败不致命：仅失去该入口）
void InstallShowDesktopHook() {
    if (g_hookThread.joinable()) return;
    g_hookThread = std::thread(ShowDesktopHookThreadProc, nullptr);
}

void UninstallShowDesktopHook() {
    g_hookLeftDownOnDock = false;    // 卸载即清空配对状态，避免重装后残留
    g_hookMiddleDownOnDock = false;  // （中键配对同样清理）
    g_hookPressOnDock = false;       // 拖拽按钮态同样清理
    g_hookLeftDownGlobal = false;
    if (g_hookThreadId) {
        PostThreadMessageW(g_hookThreadId, WM_QUIT, 0, 0);
    }
    if (g_hookThread.joinable()) {
        g_hookThread.join();
        g_hookThread = std::thread();
    }
    g_hookThreadId = 0;
    g_showDesktopHook = nullptr;
}

// ============================== 事件驱动（替代轮询）==============================
// 原实现的“全量刷新”由定时器每 1.2s 轮询触发（EnumWindows + 全进程枚举），
// 空闲时也持续唤醒。改为 Windows 原生事件机制，空闲零唤醒：
//   1. 窗口集合变化 → SetWinEventHook（CREATE/DESTROY/SHOW/HIDE）→ 合并刷新；
//   2. Win+D 把组件最小化 → EVENT_SYSTEM_MINIMIZESTART → 立即恢复（自愈）；
//   3. explorer 重启重建任务栏 → TaskbarCreated 广播 → 立即重新隐藏；
//   4. 托盘注册表变化 → RegNotifyChangeKeyValue 阻塞等待（专用线程），
//      变化即刷新，托盘条目不依赖轮询。
// 另保留 1 次/分钟的保底刷新（防极端情况下事件丢失），功耗可忽略。

std::vector<HWINEVENTHOOK> g_winEventHooks;

// Windows 11 的“任务切换”窗口是一个持久化的 XAML 岛：
//   类名 XamlExplorerHostIslandWindow，标题“任务切换”（英文 Task Switching）。
// 键盘 Alt+Tab 和触摸板“左右轻扫切换应用”最终都显示这个窗口；触摸板手势
// 不会产生键盘事件，也不保证发 EVENT_SYSTEM_SWITCHSTART/END，所以直接
// 监听它的 show/uncloak/hide/cloak 作为切换会话的起止信号。
// 只按类名+标题识别：同类的开始菜单/快速设置/任务视图标题不同。
HWND g_taskSwitcherHwnd = nullptr;
bool g_taskSwitcherActive = false;

bool IsTaskSwitcherWindow(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    wchar_t cls[64] = {};
    if (GetClassNameW(hwnd, cls, 63) <= 0) return false;
    if (_wcsicmp(cls, L"XamlExplorerHostIslandWindow") != 0) return false;
    wchar_t title[128] = {};
    if (GetWindowTextW(hwnd, title, 127) <= 0) return false;
    // 标题随系统 UI 语言本地化；当前用户中文系统为“任务切换”，
    // 英文系统为 Task Switching / Task Switch。
    return _wcsicmp(title, L"任务切换") == 0 ||
           _wcsicmp(title, L"Task Switching") == 0 ||
           _wcsicmp(title, L"Task Switch") == 0;
}

void CALLBACK DockWinEventProc(HWINEVENTHOOK /*hook*/, DWORD event, HWND hwnd,
                               LONG idObject, LONG /*idChild*/,
                               DWORD /*idThread*/, DWORD /*time*/) {
    if (!g_state.hwnd) return;
    // 任务切换器（Alt+Tab / 触摸板手势）：show/uncloak 表示用户开始切换，
    // hide/cloak 表示切换结束。先于 shell 的激活恢复候选应用；这对不产生
    // 键盘事件的触摸板手势是唯一可用的“切换前”信号。
    if (hwnd && (event == EVENT_OBJECT_SHOW ||
                 event == EVENT_OBJECT_UNCLOAKED)) {
        if (IsTaskSwitcherWindow(hwnd)) {
            if (!g_taskSwitcherActive) {
                g_taskSwitcherActive = true;
                g_taskSwitcherHwnd = hwnd;
                PostMessageW(g_state.hwnd, kMsgAltTab, 4,
                             reinterpret_cast<LPARAM>(hwnd));
            }
            return;
        }
    } else if (hwnd && g_taskSwitcherActive &&
               hwnd == g_taskSwitcherHwnd &&
               (event == EVENT_OBJECT_HIDE ||
                event == EVENT_OBJECT_CLOAKED ||
                event == EVENT_OBJECT_DESTROY)) {
        g_taskSwitcherActive = false;
        g_taskSwitcherHwnd = nullptr;
        PostMessageW(g_state.hwnd, kMsgAltTab, 5,
                     reinterpret_cast<LPARAM>(hwnd));
        return;
    }
    // Alt+Tab 切换窗口：系统在 SWITCHSTART/SWITCHEND 回调的 hwnd 参数里
    // 直接给出“正在/已经切换到的窗口”（见 MSAA event constants）。
    // 这里只把目标句柄投递给 UI 线程；恢复进程必须在 UI 线程执行
    // （Suspender 的线程约束见 app_suspend.h）。
    if (event == EVENT_SYSTEM_SWITCHSTART ||
        event == EVENT_SYSTEM_SWITCHEND) {
        PostMessageW(g_state.hwnd, kMsgAltTab,
                     event == EVENT_SYSTEM_SWITCHSTART ? 1u : 2u,
                     reinterpret_cast<LPARAM>(hwnd));
        return;
    }
    if (event == EVENT_SYSTEM_MINIMIZESTART && idObject == OBJID_WINDOW) {
        // Win+D 把套件组件最小化：立即恢复（事件级延迟 <10ms，无闪烁）
        if (IsSuiteWindowClass(hwnd)) {
            PostMessageW(g_state.hwnd, kMsgHeal, 0, 0);
        }
        return;
    }
    if (event == EVENT_SYSTEM_FOREGROUND) {
        // 前台切换：全屏应用（游戏全屏）进出大多由此暴露，立即复核让位状态；
        // lParam 带上新前台，Dock 可先恢复“已经是挂起应用”的目标。
        PostMessageW(g_state.hwnd, kMsgFullscreen, 0,
                     reinterpret_cast<LPARAM>(hwnd));
        return;
    }
    if (idObject != OBJID_WINDOW) return;  // 只关心窗口级事件
    PostMessageW(g_state.hwnd, kMsgRefresh, 0, 0);
}

void InstallDockWinEventHook() {
    // 创建/销毁/显示/隐藏（0x8000-0x8003 连续区间）：窗口集合变化 → 刷新条目
    HWINEVENTHOOK h1 = SetWinEventHook(
        EVENT_OBJECT_CREATE, EVENT_OBJECT_HIDE, GetModuleHandleW(nullptr),
        DockWinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT);
    // 最小化开始/结束（0x0016-0x0017 连续区间）：组件自愈
    HWINEVENTHOOK h2 = SetWinEventHook(
        EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND,
        GetModuleHandleW(nullptr), DockWinEventProc, 0, 0,
        WINEVENT_OUTOFCONTEXT);
    // 前台切换：全屏应用（游戏全屏）让位复核（事件级，替代轮询前台窗口）
    HWINEVENTHOOK h3 = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
        GetModuleHandleW(nullptr), DockWinEventProc, 0, 0,
        WINEVENT_OUTOFCONTEXT);
    // Alt+Tab 开始/结束（0x0014-0x0015 连续区间）：切换前恢复挂起应用。
    // hwnd = 用户正在/已经切换到的窗口；细节见 kMsgAltTab 注释。
    HWINEVENTHOOK h4 = SetWinEventHook(
        EVENT_SYSTEM_SWITCHSTART, EVENT_SYSTEM_SWITCHEND,
        GetModuleHandleW(nullptr), DockWinEventProc, 0, 0,
        WINEVENT_OUTOFCONTEXT);
    // 任务切换器 XAML 岛的 cloak/uncloak（XAML 界面隐藏时通常是 cloak
    // 而不是 show/hide）：触摸板手势也走这个窗口。
    HWINEVENTHOOK h5 = SetWinEventHook(
        EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED,
        GetModuleHandleW(nullptr), DockWinEventProc, 0, 0,
        WINEVENT_OUTOFCONTEXT);
    if (h1) g_winEventHooks.push_back(h1);
    if (h2) g_winEventHooks.push_back(h2);
    if (h3) g_winEventHooks.push_back(h3);
    if (h4) g_winEventHooks.push_back(h4);
    if (h5) g_winEventHooks.push_back(h5);
    if (!h4) {
        // 不是致命错误：顶栏键盘钩子的提前触发仍能在 shell 处理 Tab 前恢复，
        // 最坏情况下退回前台事件（恢复时机晚一拍，但不会切断已挂起进程）。
        Logf(L"[挂起] Alt+Tab 切换事件钩子安装失败：改用键盘提前触发/前台事件");
    }
    if (g_winEventHooks.empty()) {
        Logf(L"WinEvent 钩子安装失败（回退 60s 保底轮询）");
    }
}

void UninstallDockWinEventHook() {
    for (HWINEVENTHOOK h : g_winEventHooks) UnhookWinEvent(h);
    g_winEventHooks.clear();
    g_taskSwitcherActive = false;
    g_taskSwitcherHwnd = nullptr;
}

// 托盘注册表变化标志：置位后下一次刷新立即重扫“托盘应用是否还活着”，
// 不必等缓存 TTL 到期（纯托盘应用启动/退出时托盘图标会注册/注销，
// 这条事件比 TTL 更及时，也让常态刷新可以跳过整轮进程枚举）。
std::atomic<bool> g_trayRegistryDirty{false};

// 托盘注册表阻塞式监听：RegNotifyChangeKeyValue 阻塞等待变化，
// 变化时通知主窗口刷新（托盘条目零轮询）
void TrayRegistryWatchThread() {
    for (;;) {
        HKEY root = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kNotifyIconsKey, 0,
                          KEY_NOTIFY | KEY_READ, &root) != ERROR_SUCCESS) {
            Sleep(30000);  // 键不存在（旧系统）时低速重试
            continue;
        }
        // REG_NOTIFY_CHANGE_LAST_WRITE(0x4) | REG_NOTIFY_CHANGE_SUBKEYS(0x1)
        // （常量在部分 SDK 头配置下未导出，按 ABI 值使用）
        const DWORD filter = 0x4 | 0x1;
        // fAsynchronous=FALSE：本线程阻塞等待下一次托盘注册表变化
        const LONG hr =
            RegNotifyChangeKeyValue(root, TRUE, filter, nullptr, FALSE);
        RegCloseKey(root);
        if (hr != ERROR_SUCCESS) {
            Sleep(30000);
            continue;
        }
        g_trayRegistryDirty.store(true, std::memory_order_relaxed);
        PostMessageW(g_dockHwnd.load(), kMsgRefresh, 0, 0);
    }
}

void StartTrayRegistryWatch() {
    // 进程内组件可反复重启（托盘关闭后再打开）：监听线程只随进程创建一次，
    // 通过原子句柄 g_dockHwnd 追踪当前 Dock 窗口（窗口销毁期间投递自然失效）
    static std::once_flag once;
    std::call_once(once, []() {
        std::thread([]() { TrayRegistryWatchThread(); }).detach();
    });
}

// 隐藏应用清单目录的阻塞式监听：ReadDirectoryChangesW 只在文件系统真正变化
// 时返回（文件夹句柄在内核里等待，没有轮询），然后通知主窗口重读清单。
// 只关心 hidden_apps.txt 的通知记录；目录暂时不可用（首次运行前/被删除）时
// 低频退避重开目录句柄，而不是反复读文件内容。
void HiddenAppsWatchThread(std::wstring dir) {
    for (;;) {
        HANDLE watch = CreateFileW(
            dir.c_str(), FILE_LIST_DIRECTORY,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (watch == INVALID_HANDLE_VALUE) {
            Sleep(3000);
            continue;
        }
        std::vector<BYTE> buffer(4096);
        for (;;) {
            DWORD bytes = 0;
            const BOOL ok = ReadDirectoryChangesW(
                watch, buffer.data(), static_cast<DWORD>(buffer.size()), FALSE,
                FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE |
                    FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_CREATION,
                &bytes, nullptr, nullptr);
            if (!ok) break;  // 目录被删除/移动：重开目录句柄
            if (bytes == 0) {
                // 通知缓冲区溢出：保守地当作“有变化”重读一次
                HWND hwnd = g_dockHwnd.load(std::memory_order_relaxed);
                if (hwnd) {
                    PostMessageW(hwnd, kMsgHiddenConfigChanged, 0, 0);
                }
                continue;
            }
            bool relevant = false;
            size_t offset = 0;
            while (offset + sizeof(FILE_NOTIFY_INFORMATION) <= bytes) {
                const auto* info =
                    reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(
                        buffer.data() + offset);
                const std::wstring name(info->FileName,
                                        info->FileNameLength / sizeof(wchar_t));
                if (_wcsicmp(name.c_str(), L"hidden_apps.txt") == 0) {
                    relevant = true;
                    break;
                }
                if (info->NextEntryOffset == 0) break;
                offset += info->NextEntryOffset;
            }
            if (relevant) {
                // g_dockHwnd 为 0 表示 Dock 窗口已销毁（组件暂时关闭）
                HWND hwnd = g_dockHwnd.load(std::memory_order_relaxed);
                if (hwnd) PostMessageW(hwnd, kMsgHiddenConfigChanged, 0, 0);
            }
        }
        CloseHandle(watch);
        Sleep(1000);  // 目录被删除/重命名：稍后重开，不是文件内容轮询
    }
}

void StartHiddenAppsWatch(const std::wstring& dir) {
    // 与托盘监听同理：进程内组件可重启，监听线程只建一次，通过 g_dockHwnd
    // 追踪当前 Dock 窗口（窗口销毁期间投递自然失效）。
    static std::once_flag once;
    std::call_once(once, [dir]() {
        std::thread([dir]() { HiddenAppsWatchThread(dir); }).detach();
    });
}

// ============================== 刷新合并 ==============================

DockItem MakeItemFromKey(const std::wstring& key) {
    DockItem item;
    item.key = key;
    item.launchPath = key;
    item.displayName = ExeDisplayName(key);
    if (item.displayName.empty()) {
        item.displayName = StripExtension(PathBasename(key));
    }
    return item;
}

// 新 key 分配稳定序号：延续上一帧的出现位置，新出现的追加尾部
size_t OrdinalFor(AppState& s,
                  const std::unordered_map<std::wstring, size_t>& prevOrder,
                  const std::wstring& key) {
    auto mine = s.orderMap.find(key);
    if (mine != s.orderMap.end()) return mine->second;
    auto old = prevOrder.find(key);
    const size_t value =
        (old != prevOrder.end()) ? old->second : s.nextOrdinal++;
    s.orderMap[key] = value;
    return value;
}

// 每次 poll 重建 items：
//   固定区 → pins 顺序（未运行也显示）
//   运行区 → 有顶层窗口的应用（orderMap 稳定排序）
//           → 托盘驻留第三方（特别需求核心逻辑）
// 同一 key 多来源合并成一条。返回内容是否发生变化。
bool RefreshItems(AppState& s) {
    std::vector<std::wstring> prevKeys;
    prevKeys.reserve(s.items.size());
    std::unordered_map<std::wstring, bool> prevOpen;
    for (const auto& it : s.items) {
        prevKeys.push_back(it.key);
        prevOpen[it.key] = it.hasWindow || it.trayMarked;
    }

    std::unordered_map<std::wstring, size_t> prevOrder(s.orderMap);
    std::unordered_map<std::wstring, float> prevAnim;
    for (const auto& it : s.items) prevAnim[it.key] = it.scaleAnim;

    struct Cand {
        DockItem item;
        size_t ordinal = SIZE_MAX;
        bool absorbed = false;  // 固定项已被同名运行组取代（不再显示）
    };
    std::vector<Cand> cands;
    std::unordered_map<std::wstring, size_t> indexOfKey;

    auto getCand = [&](const std::wstring& key) -> Cand& {
        auto it = indexOfKey.find(key);
        if (it != indexOfKey.end()) return cands[it->second];
        Cand c;
        c.item = MakeItemFromKey(key);
        c.ordinal = OrdinalFor(s, prevOrder, key);
        indexOfKey[key] = cands.size();
        cands.push_back(std::move(c));
        return cands.back();
    };

    // 诊断：分段计时（只在刷新总耗时 >5ms 时落一条日志；日志关闭时零成本）
    LARGE_INTEGER qf{};
    LARGE_INTEGER qt{};
    QueryPerformanceFrequency(&qf);
    QueryPerformanceCounter(&qt);
    auto msMark = [&qf, &qt]() {
        LARGE_INTEGER n{};
        QueryPerformanceCounter(&n);
        return qf.QuadPart ? static_cast<double>(n.QuadPart - qt.QuadPart) *
                                 1000.0 / static_cast<double>(qf.QuadPart)
                           : 0.0;
    };

    // ---- 来源 1：固定项（保持注册表顺序）----
    for (const auto& pin : s.pins) {
        PinDescriptor d = DescribePin(pin);
        if (d.key.empty()) continue;
        if (BasenameBlocked(d.key)) continue;
        Cand& c = getCand(d.key);
        c.item.pinned = true;
        c.item.launchPath = d.launchPath;
        c.item.displayName = d.name;
    }
    const double tPins = msMark();

    // ---- 来源 2：顶层窗口分组 ----
    // 注意：这里不能套用 IsSystemComponentPath —— 商店应用
    // （Terminal/计算器/记事本等）路径在 WindowsApps\Microsoft.* 下，
    // 但有可见窗口就是正常的运行应用；“系统组件”过滤只用于托盘来源。
    WindowGroupContext wgctx;
    wgctx.selfPid = GetCurrentProcessId();
    EnumWindows(EnumAppWindowProc, reinterpret_cast<LPARAM>(&wgctx));
    for (const auto& kv : wgctx.ordered) {
        const std::wstring& key = kv.first;
        // 基础设施（explorer 等）整体排除；唯一例外：文件管理器窗口 ——
        // explorer.exe 同时承载桌面/任务栏与“文件管理器”，后者是用户
        // 意义上的应用，必须进 Dock（可聚焦/最小化/关闭）
        if (BasenameBlocked(key) && !IsFileExplorerWindow(kv.second)) continue;
        Cand& c = getCand(key);
        c.item.hasWindow = true;
        c.item.windows.push_back(kv.second);
    }
    const double tEnum = msMark();

    // ---- 来源 3：托盘驻留第三方 —— 特别需求核心 ----
    // 进程级全量枚举（每个进程 OpenProcess + 查询镜像路径）较耗电，
    // “是否存活”容忍 3s 缓存延迟（应用启动/退出后托盘条目 ≤3s 校正）
    //
    // 先读托盘注册项并归一化出候选路径：来源 3 需要它，存活判定也只需要
    // 对这些候选路径做“辅助进程过滤”（见 CollectRunningExePaths）。
    // 只按 exe 路径判断会遇到：Chromium/Electron 应用主进程退出后仍有
    // --type=renderer 子进程残留（网易云音乐实测），于是应用明明已经关闭，
    // Dock 却继续把它当成托盘驻留并显示运行圆点（点击也只会去点不存在的
    // 托盘图标，必然失败）。
    const std::vector<std::wstring> trayRawPaths = ReadRegisteredTrayRawPaths();
    const double tReg = msMark();
    std::unordered_set<std::wstring> trayCandidates;
    trayCandidates.reserve(trayRawPaths.size());
    for (const auto& raw : trayRawPaths) {
        const std::wstring key = NormalizePath(ExpandKnownFolderPrefix(raw));
        if (!key.empty()) trayCandidates.insert(key);
    }

    const ULONGLONG nowForCache = GetTickCount64();
    // 托盘注册表刚变过 → 立刻重扫（纯托盘应用启动/退出时图标会注册/注销）；
    // 否则走 TTL 兜底，让没有托盘变化的刷新完全跳过整轮进程枚举。
    const bool trayDirty =
        g_trayRegistryDirty.exchange(false, std::memory_order_relaxed);
    if (trayDirty ||
        nowForCache - s.runningExeCacheAt > kRunningPathsCacheMs) {
        s.runningExeCache = CollectRunningExePaths(trayCandidates);
        s.runningExeCacheAt = nowForCache;
    }
    const double tProcs = msMark();
    const auto& runningNow = s.runningExeCache;
    for (const auto& raw : trayRawPaths) {
        const std::wstring expanded = ExpandKnownFolderPrefix(raw);
        const std::wstring key = NormalizePath(expanded);
        if (key.empty()) continue;
        if (runningNow.find(key) == runningNow.end()) continue;  // 必须存活
        if (BasenameBlocked(key)) continue;
        if (IsSystemComponentPath(key)) continue;  // 排除 Windows 自带组件
        auto found = indexOfKey.find(key);
        if (found != indexOfKey.end()) {
            cands[found->second].item.trayMarked = true;
            continue;
        }
        if (IsHiddenApp(s, key)) continue;  // 用户手动隐藏的后台项
        Cand& c = getCand(key);
        c.item.trayMarked = true;
    }

    // ---- 来源 2.5：固定项与运行组/托盘组按名称模糊合并 ----
    // 有的应用“启动器 exe”和“实际主程序 exe”不是同一个文件
    // （例如钉钉：钉钉.lnk → dingtalklauncher.exe，而运行/托盘是
    // dingtalk.exe），会导致 Dock 出现同名重复图标。这里不再只处理
    // 解析失败的 lnk，只要固定项和某个运行/托盘组显示名一致，就把
    // 运行/托盘组升级为固定项（保留 lnk 启动路径），消除重复。
    // 关键：运行组必须**继承固定项的槽位序 ordinal**，否则打开应用后它会
    // 带着运行组自己的尾序号跳到固定区末尾（钉钉打开后图标飞到 Dock 结尾）；
    // 同时记下 pinKey —— 运行 key ≠ 固定 key（dingtalk.exe vs
    // dingtalklauncher.exe），没有它拖拽重排/取消固定就反查不到 s.pins，
    // 名称合并后的条目会“能显示但拖不动”。
    auto PinNameMatchesWindow = [](const std::wstring& pinNameLower,
                                   const std::wstring& winKey) {
        const std::wstring base =
            StripExtension(ToLower(PathBasename(winKey)));
        if (!pinNameLower.empty() && base == pinNameLower) return true;
        const std::wstring desc = ToLower(ExeDisplayName(winKey));
        if (pinNameLower.empty() || desc.empty()) return false;
        // 双向包含：既允许“运行描述含固定名”（钉钉.lnk → 描述“钉钉”），
        // 也允许“固定名含运行描述”（zcode-3.10.1-win-x64.exe → 描述 ZCode）。
        // 原实现只检查 desc.contains(pin)，方向相反时兜底合并永远落空。
        return desc.find(pinNameLower) != std::wstring::npos ||
               pinNameLower.find(desc) != std::wstring::npos;
    };
    for (Cand& p : cands) {
        if (!p.item.pinned || p.item.hasWindow || p.item.trayMarked) continue;
        const std::wstring nameLower = ToLower(p.item.displayName);
        if (nameLower.empty()) continue;
        for (Cand& w : cands) {
            if (&w == &p || w.absorbed) continue;
            if (!w.item.hasWindow && !w.item.trayMarked) continue;
            if (w.item.key == p.item.key) continue;
            if (!PinNameMatchesWindow(nameLower, w.item.key)) continue;
            w.item.pinned = true;
            w.item.launchPath = p.item.launchPath;
            w.item.displayName = p.item.displayName;
            // 留在固定槽位：继承固定项序号（不可沿用运行组尾序号）
            w.item.pinKey = p.item.key;
            w.ordinal = p.ordinal;
            // 每对 (固定项, 运行组) 只记录一次，避免每轮询刷日志
            static std::unordered_set<std::wstring> mergedLogged;
            if (mergedLogged.insert(p.item.displayName + L"→" +
                                    w.item.key).second) {
                Logf(L"固定项按名称并入运行组：%ls → %ls（槽位序 %zu）",
                     p.item.displayName.c_str(), w.item.key.c_str(),
                     w.ordinal);
            }
            // 启动器固定项本体不再显示，避免同名重复图标
            p.absorbed = true;
            break;  // 一个固定项只并入一个运行组
        }
    }

    // ---- 过滤 + 排序：固定区在前（pins 序），其余按稳定序号 ----
    std::vector<Cand*> shownPtrs;
    shownPtrs.reserve(cands.size());
    for (auto& c : cands) {
        if (c.absorbed) continue;  // 已被同名运行组取代的固定项本体
        // 非固定项中键按下后：立即从 Dock 消失，即使窗口/进程还没真正退出；
        // 否则关闭慢时图标会“消失一瞬间又被下一次刷新重新加回”。
        // 托盘驻留项同样要在关闭完成前隐藏（战网等会先以托盘形式短暂残留，
        // 若不过滤会再次出现）。
        if (s.closingKeys.count(c.item.key) && !c.item.pinned) {
            continue;
        }
        if (c.item.trayMarked && !c.item.hasWindow && !c.item.pinned &&
            IsHiddenApp(s, c.item.key, c.item.displayName)) {
            continue;
        }
        if (c.item.pinned || c.item.hasWindow || c.item.trayMarked) {
            shownPtrs.push_back(&c);
        }
    }
    std::stable_sort(shownPtrs.begin(), shownPtrs.end(),
                     [](const Cand* a, const Cand* b) {
                         const bool pa = a->item.pinned;
                         const bool pb = b->item.pinned;
                         if (pa != pb) return pa > pb;  // 固定区排前
                         return a->ordinal < b->ordinal;
                     });

    // ---- 中键关闭抑制状态清理 ----
    // 必须在“应用到状态”之前基于完整 cands 判断：被抑制的非固定项虽然
    // 不会进入 shownPtrs/s.items，但只要底层仍有窗口/托盘驻留（正在慢速
    // 关闭），就继续保持抑制，避免下一次刷新把图标重新加回；真正退出后
    // 才解除。
    for (auto it = s.closingKeys.begin(); it != s.closingKeys.end();) {
        bool stillRunning = false;
        for (const auto& c : cands) {
            if (c.item.key == *it &&
                (c.item.hasWindow || c.item.trayMarked)) {
                stillRunning = true;
                break;
            }
        }
        const ULONGLONG nowTick = GetTickCount64();
        auto since = s.closingSince.find(*it);
        const bool expired =
            since == s.closingSince.end() ||
            nowTick - since->second > kClosingSuppressMs;
        if (!stillRunning || expired) {
            s.closingSince.erase(*it);
            it = s.closingKeys.erase(it);
        } else {
            ++it;
        }
    }

    // ---- 应用到状态 ----
    s.items.clear();
    s.items.reserve(shownPtrs.size());
    s.pinCount = 0;
    s.separatorX = -1.0f;
    for (Cand* cp : shownPtrs) {
        DockItem item = std::move(cp->item);
        auto animIt = prevAnim.find(item.key);
        item.icon = GetOrLoadIcon(s, item.key);
        if (animIt != prevAnim.end()) item.scaleAnim = animIt->second;
        if (item.pinned) ++s.pinCount;
        s.items.push_back(std::move(item));
    }

    // ---- 关闭后清理：只在「打开 → 可见关闭」迁移时安排一次 ----
    // 这里不杀进程，也不做周期扫描：只是把一个一次性宽限任务登记到
    // tracker，由 kResidualTimerId 到期后交给 worker。见 4xxx 的实现。
    if (s.residualCleanup) {
        // 某个有窗口/托盘的运行项刚刚从 Dock 消失（典型：Quark 的版本化
        // 主进程退出、固定项是根启动器，key 不同）也算一次 close 迁移。
        std::vector<std::wstring> prevOpenMissing;
        for (const auto& kv : prevOpen) {
            if (!kv.second) continue;
            bool stillPresent = false;
            for (const DockItem& it : s.items) {
                if (it.key == kv.first) {
                    stillPresent = true;
                    break;
                }
            }
            if (!stillPresent) prevOpenMissing.push_back(kv.first);
        }
        for (const DockItem& item : s.items) {
            if (!IsResidualThirdParty(item)) continue;
            const bool nowOpen = item.hasWindow || item.trayMarked;
            auto old = prevOpen.find(item.key);
            const bool wasOpen = old != prevOpen.end() ? old->second : false;
            if (nowOpen) {
                if (s.serviceGuardEnabled && ServiceGuardInstalled() &&
                    IsResidualThirdParty(item)) {
                    // 上一次运行可能把服务临时禁用了；应用重新打开时恢复。
                    // 每个「关闭 → 打开」迁移只请求一次；broker 无状态时快速返回。
                    auto disabled =
                        s.serviceGuardDisabledApps.find(item.key);
                    if (disabled != s.serviceGuardDisabledApps.end() ||
                        !wasOpen) {
                        RequestServiceGuard(s, L"restore", item.key,
                                            item.pinKey);
                        if (disabled != s.serviceGuardDisabledApps.end()) {
                            s.serviceGuardDisabledApps.erase(disabled);
                        }
                    }
                }
                CancelResidualForApp(s, item.key);
                continue;
            }
            // 只把「同一个应用」的消失映射到本条目：同 key、同 basename
            // 或同显示名。避免一个无关应用关闭就把所有后台应用按
            // minAge=0 清理。
            bool relatedMissing = false;
            const std::wstring itemBase =
                ToLower(PathBasename(item.key));
            const std::wstring itemName = ToLower(item.displayName);
            for (const std::wstring& gone : prevOpenMissing) {
                const std::wstring goneBase =
                    ToLower(PathBasename(gone));
                const std::wstring goneName =
                    ToLower(ExeDisplayName(gone));
                if (gone == item.key || gone == item.pinKey ||
                    (!goneBase.empty() && goneBase == itemBase) ||
                    (!goneName.empty() && goneName == itemName)) {
                    relatedMissing = true;
                    break;
                }
            }
            const bool closingMigration = wasOpen || relatedMissing;
            // 只处理关闭迁移；首次启动的关闭状态由 30s 一次性 sweep 覆盖。
            // 60s 保底刷新不会因此变成清理轮询。
            if (closingMigration) {
                // 服务禁用不能只依赖残留清理结果：即使应用关闭时已经没有
                // 残留进程（cleanup 返回 NoProcesses），也要在关闭迁移时
                // 直接让 broker 停服务。这样“关闭后禁用”不依赖进程扫描。
                if (s.serviceGuardEnabled && ServiceGuardInstalled()) {
                    RequestServiceGuard(s, L"disable", item.key,
                                        item.pinKey);
                    s.serviceGuardDisabledApps.insert(item.key);
                }
                MaybeScheduleResidualForItem(s, item, /*afterOpen=*/true);
            }
        }
    }

    // ---- 变更检测与日志（仅状态切换的那一次 poll 会触发）----
    bool changed = prevKeys.size() != s.items.size();
    for (size_t i = 0; i < s.items.size() && !changed; ++i) {
        if (prevKeys[i] != s.items[i].key) changed = true;
    }
    if (changed) {
        for (const auto& pk : prevKeys) {
            bool stillThere = false;
            for (const auto& it : s.items) {
                if (it.key == pk) {
                    stillThere = true;
                    break;
                }
            }
            if (!stillThere) Logf(L"离开 Dock：%ls", pk.c_str());
        }
        for (const auto& it : s.items) {
            bool isNew = true;
            for (const auto& pk : prevKeys) {
                if (pk == it.key) {
                    isNew = false;
                    break;
                }
            }
            if (isNew) {
                Logf(L"进入 Dock：%ls [%ls%ls%ls]", it.displayName.c_str(),
                     it.pinned ? L"固定/" : L"", it.hasWindow ? L"窗口/" : L"",
                     it.trayMarked ? L"托盘" : L"");
            }
        }
        // 条目清单快照：排查显示问题时一目了然（顺序即槽位顺序）
        std::wstring roster = L"清单(" +
                              std::to_wstring(s.items.size()) + L"):";
        for (const auto& it : s.items) {
            roster += L" " + it.displayName.substr(0, 12) +
                      (it.icon ? L"" : L"【无图标】") + L";";
        }
        Logf(L"%ls", roster.c_str());
    }

    // ---- 弹跳完成检测 ----
    const ULONGLONG now = GetTickCount64();
    for (auto pit = s.pendingLaunches.begin();
         pit != s.pendingLaunches.end();) {
        bool done = false;
        for (const auto& it : s.items) {
            if (it.key == pit->key && (it.hasWindow || it.trayMarked)) {
                done = true;
                Logf(L"启动完成：%ls（%.1fs）", it.displayName.c_str(),
                     static_cast<double>(now - pit->startTick) / 1000.0);
                break;
            }
        }
        if (done || now - pit->startTick > kLaunchBounceMs) {
            pit = s.pendingLaunches.erase(pit);
        } else {
            ++pit;
        }
    }

    // 只有内容真的变了才需要重绘：原来这里无条件置 true，等于每次事件刷新
    // 都整窗重画一次（实测约 10 ms，ULW 提交 + 17 个图标）。
    // 用内容签名判定：key、显示名、固定/窗口/托盘标记与数量都参与，
    // 任何会改变画面的变化都会翻转签名。
    {
        const uint64_t sig = MakeSignature(s);
        if (sig != s.lastSignature) {
            s.lastSignature = sig;
            s.needsRedraw = true;
        }
    }
    const double tTotal = msMark();
    if (tTotal > 4.0) {
        Logf(L"[条目耗时] 合计=%.1fms 固定项=%.1f 窗口枚举=%.1f 窗口并入=%.1f "
             L"托盘注册表=%.1f 进程枚举=%.1f 其余=%.1f (cands=%zu items=%zu)",
             tTotal, tPins, tEnum - tPins, 0.0, tReg - tEnum, tProcs - tReg,
             tTotal - tProcs, cands.size(), s.items.size());
    }
    return changed;
}

// 内容签名（FNV-1a 64）：比较后不变则跳过重绘。零分配，可每帧调用；
// 条目 key、固定/窗口/托盘标记、数量与固定数全部混入，任何内容变化
// 都会改变签名。
uint64_t MakeSignature(const AppState& s) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&h](const void* data, size_t bytes) {
        const auto* p = static_cast<const unsigned char*>(data);
        for (size_t i = 0; i < bytes; ++i) {
            h ^= p[i];
            h *= 1099511628211ull;
        }
    };
    for (const auto& it : s.items) {
        mix(it.key.data(), it.key.size() * sizeof(wchar_t));
        // 显示名也要混入：名称合并（固定项并入运行组）会改显示名而不改 key，
        // 只比 key 会漏掉这类重绘。
        mix(it.displayName.data(),
            it.displayName.size() * sizeof(wchar_t));
        const unsigned char flags =
            static_cast<unsigned char>((it.pinned ? 1 : 0) |
                                       (it.hasWindow ? 2 : 0) |
                                       (it.trayMarked ? 4 : 0));
        mix(&flags, 1);
    }
    const size_t counts[2] = {s.items.size(), s.pinCount};
    mix(counts, sizeof(counts));
    return h;
}

// ============================== 绘图缓冲 ==============================

void DestroyBacking(AppState& s) {
    delete s.surface;
    s.surface = nullptr;
    if (s.memDc) {
        if (s.dib) {
            if (s.dibOld) SelectObject(s.memDc, s.dibOld);
            DeleteObject(s.dib);
            s.dib = nullptr;
        }
        DeleteDC(s.memDc);
        s.memDc = nullptr;
    }
    s.bits = nullptr;
}

bool CreateBacking(AppState& s, int width, int height) {
    DestroyBacking(s);
    HDC screenDc = GetDC(nullptr);
    if (!screenDc) return false;
    s.memDc = CreateCompatibleDC(screenDc);
    ReleaseDC(nullptr, screenDc);
    if (!s.memDc) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    s.dib =
        CreateDIBSection(s.memDc, &bmi, DIB_RGB_COLORS, &s.bits, nullptr, 0);
    if (!s.dib) {
        DestroyBacking(s);
        return false;
    }
    s.dibOld = static_cast<HBITMAP>(SelectObject(s.memDc, s.dib));
    s.surface = new Bitmap(width, height, PixelFormat32bppPARGB);
    if (!s.surface) {
        DestroyBacking(s);
        return false;
    }
    s.bufferW = width;
    s.winH = height;
    return true;
}

void PresentSurface(AppState& s) {
    if (!s.surface || !s.memDc || !s.bits) return;
    const int presentW = std::min(s.winW, s.bufferW);
    Gdiplus::Rect lockRect(0, 0, s.bufferW, s.winH);
    BitmapData bd{};
    if (s.surface->LockBits(&lockRect, ImageLockModeRead,
                            PixelFormat32bppPARGB, &bd) != Ok) {
        return;
    }
    auto* dst = static_cast<BYTE*>(s.bits);
    const auto* src = static_cast<const BYTE*>(bd.Scan0);
    // 目标 DIB 的行距按缓冲全宽计算；源位图行距用 LockBits 返回值。
    // 呈现宽度小于缓冲宽度时两者不同，混用会导致逐行错位（花屏）。
    const size_t copyBytes = static_cast<size_t>(presentW) * 4u;
    const size_t dstStride = static_cast<size_t>(s.bufferW) * 4u;
    for (int y = 0; y < s.winH; ++y) {
        std::memcpy(dst + static_cast<size_t>(y) * dstStride,
                    src + static_cast<size_t>(y) *
                              static_cast<size_t>(bd.Stride),
                    copyBytes);
    }
    s.surface->UnlockBits(&bd);

    // ULW 同时应用位置与尺寸：悬停放大的展宽/收窄和底部居中都在这一步完成，
    // 不需要 SetWindowPos（全透明像素自动点击穿透，多出的缓冲区不参与呈现）
    POINT ptDst{s.winX, s.winY};
    POINT ptSrc{0, 0};
    SIZE size{presentW, s.winH};
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;
    HDC screenDc = GetDC(nullptr);
    if (screenDc) {
        const BOOL ulwOk = UpdateLayeredWindow(
            s.hwnd, screenDc, &ptDst, &size, s.memDc, &ptSrc, 0, &blend,
            ULW_ALPHA);
        if (!ulwOk) {
            static int ulwFails = 0;
            if (ulwFails++ < 5) {
                Logf(L"UpdateLayeredWindow 失败 err=%lu size=%dx%d",
                     GetLastError(), size.cx, size.cy);
            }
        }
        ReleaseDC(nullptr, screenDc);
    }
}

// ============================== 结构尺寸与摆放 ==============================

float IdleContentWidth(float k, size_t n, bool withSeparator) {
    const float unit = kIconSize * k + kIconGapHalf * 2.f * k;
    float w = unit * static_cast<float>(n);
    if (withSeparator) w += kSepGap * k;
    return w + kBarPadX * k * 2.f;
}

bool HasSeparatorCondition(AppState& s) {
    return s.pinCount > 0 && s.pinCount < s.items.size();
}

SIZE DesiredWindowSize(AppState& s) {
    // 静止尺寸：精确贴合当前条目内容（放大展宽由每帧布局另行处理）
    const float k = s.scale;
    const float w =
        IdleContentWidth(k, s.items.size(), HasSeparatorCondition(s)) +
        kShadowMargin * k * 2.f;
    const float hGrow = (kMaxScale - 1.0f) * kIconSize * k;  // 放大增高预算
    const float h = kShadowMargin * k + kShadowBottom * k + kPadTop * k +
                    kIconSize * k + hGrow + kPadBottom * k + 4.f * k;
    const RECT screen = PrimaryScreenRect();  // 宽度上限同样以整幅画面为准
    const int capPx = static_cast<int>((screen.right - screen.left) * 0.92f);
    SIZE sz{std::min(static_cast<int>(w + 0.5f), capPx),
            static_cast<int>(h + 0.5f)};
    return sz;
}

// 窗口顶边（屏幕坐标）的**唯一出口**：给定收起偏移，算 Dock 窗口应在的 y。
//
// BottomGap 量的是「看得见的毛玻璃底边」到屏幕底边之间的空隙，且按空行数计：
// 玻璃占据的最低一行 = 屏幕底边 - gap - 1。由该约束反解窗口 y（不靠 winH
// 相减，避免四舍五入差一行）：
//     玻璃底边(屏幕) = 窗口 y + winH - kShadowBottom*k
//
// 为什么必须只有这一份公式：UpdateLayoutOneFrame 的「帧内自愈」曾经自己写
// 了一份 `screen.bottom - gap - winH`（漏掉 -1 与 kShadowBottom*k），算出的
// 窗口顶边比真实值高 kShadowBottom*k（150% DPI 下 10px）。而自愈每帧都覆盖
// 钩子的判定结果，于是整条悬停命中矩形被抬高 10px：
//   · 毛玻璃底边往上 10px（**看得见的玻璃内**）判成「不在 Dock」→ 悬停放大
//     在贴近屏幕底边的一整条带里彻底失效（1591..1596 实测无 hover，
//     1597 起才被 2px 触发条救回）；
//   · 毛玻璃顶边往上 10px 又判成「在 Dock」→ 没碰到玻璃就 hover 的幽灵带。
// 因此位置只有一个出口，两处调用同一份。
int DockWindowYAt(const AppState& s, float collapseOffset) {
    // 一律以「本屏整幅画面」贴底居中：工作区在「保持顶栏」模式下会被抬高
    // （让出顶栏与 Dock 高度带），用工作区定位会把 Dock 自己顶上去形成
    // 正反馈（预留越多 → Dock 越高 → 预留更多）
    const RECT screen = PrimaryScreenRect();
    const int gap = MulDiv(s.bottomGapBase, s.dpi, 96);
    const float k = (s.scale > 0.f) ? s.scale : 1.f;
    const int glassBottom = screen.bottom - gap - 1;
    const int glassBottomLocal =
        s.winH - static_cast<int>(kShadowBottom * k + 0.5f);
    return glassBottom - glassBottomLocal +
           static_cast<int>(collapseOffset + 0.5f);
}

// 依据当前呈现宽度计算窗口应处位置（底部对齐、水平居中）
// 收起偏移并入 winY：ULW 呈现、SetWindowPos、GetWindowRect、命中检测
// 全部使用同一位置源，避免"ULW 展示收起位、SetWindowPos 拉回展开位"的
// 打架（此前导致窗口矩形跳变、几何事件风暴与展开不稳定）
void UpdateDockPosition(AppState& s) {
    const RECT screen = PrimaryScreenRect();
    s.winX = screen.left + ((screen.right - screen.left) - s.winW) / 2;
    s.winY = DockWindowYAt(s, s.collapseOffset);
}

void RepositionDock(AppState& s, bool forceZOrder) {
    UpdateDockPosition(s);
    SetWindowPos(s.hwnd, forceZOrder ? HWND_TOPMOST : nullptr, s.winX, s.winY,
                 s.winW, s.winH,
                 SWP_NOACTIVATE | (forceZOrder ? 0 : SWP_NOZORDER));
}

// 结构尺寸（条目数/固定列表/DPI）变化时调整窗口与后备缓冲
void EnsureWindowSize(AppState& s) {
    SIZE want = DesiredWindowSize(s);
    if (abs(want.cx - s.lastIdleW) <= 2 && abs(want.cy - s.winH) <= 2) return;
    const int bufferW = want.cx + static_cast<int>(kMagWidthBudget * s.scale);
    if (!CreateBacking(s, bufferW, want.cy)) return;
    s.winW = want.cx;
    s.lastIdleW = want.cx;
    RepositionDock(s, true);
    s.prevCenters.clear();
    s.needsRedraw = true;
}

// 当前峰值缩放（只用于图标自身的缓动判定/日志；不再参与毛玻璃高度）
float CurrentPeakScale(const AppState& s) {
    float peak = 1.0f;
    for (const auto& it : s.items) {
        if (it.scaleAnim > peak) peak = it.scaleAnim;
    }
    return peak;
}

// 毛玻璃本体（边框）矩形：尺寸**恒定**，与悬停峰值无关。
//
// 为什么钉死不动：悬停放大是「图标自己长高」，边框只是一层壳。壳跟着峰值
// 长高时，整条毛玻璃会在鼠标掠过的每一帧上下伸缩（顶边随峰值抖动），既让
// 贴着 Dock 上沿的窗口看到边框"呼吸"，也让工作区预留/命中判定跟着一起漂。
// 现在框体一律按静止态（peak = 1.0）排版：底边贴 kShadowBottom 阴影留白，
// 高度 = kPadTop + kIconSize + kPadBottom，恒等于静止态高度。图标放大后其
// 顶部允许越过玻璃顶边向上生长（窗口高度早已留出 kMaxScale 的生长预算，
// 见 DesiredWindowSize，因此不会被裁掉），视觉上就像图标冲出壳外。
//
// 所有「看得见的边框」相关判定（悬停命中、点击吞掉、悬停提示定位、绘制）
// 都必须用这一份几何，避免出现两套口径。
RectF BodyRectFixed(float k, int winW, int winH) {
    const float margin = kShadowMargin * k;
    const float bottomMargin = kShadowBottom * k;
    const float contentH = kPadTop * k + kIconSize * k + kPadBottom * k;
    return RectF(margin, static_cast<float>(winH) - bottomMargin - contentH,
                 static_cast<float>(winW) - margin * 2.f, contentH);
}

// 弹跳偏移：启动后的余弦弹跳（幅度随时间衰减）
float BounceOffsetFor(AppState& s, const std::wstring& key) {
    const ULONGLONG now = GetTickCount64();
    for (const auto& p : s.pendingLaunches) {
        if (p.key != key) continue;
        const double t = static_cast<double>(now - p.startTick) / 1000.0;
        constexpr double kCycle = 0.62;         // 单次弹跳周期秒
        const double u = std::fmod(t, kCycle);
        const double fade =
            std::max(0.0, 1.0 - t / (static_cast<double>(kLaunchBounceMs) /
                                     1000.0));
        return static_cast<float>(-std::sin(u / kCycle * 3.14159265) *
                                  static_cast<double>(kMaxScale) * fade *
                                  g_state.scale * 17.0);
    }
    return 0.0f;
}

// 一帧布局：
//   1. 以上一帧各图标中心为参考计算高斯放大目标并缓动 scaleAnim
//   2. 以缓动后的宽度重摆槽位（底端对齐到恒定的毛玻璃底边），记录命中框/图框/中心
// 注意：悬停只改图标自身尺寸（scaleAnim）与整窗宽度，毛玻璃框体高度恒定
// （BodyRectFixed），窗口高度因此不随悬停变化。
// 返回是否有动画仍在进行。
bool UpdateLayoutOneFrame(AppState& s) {
    const size_t n = s.items.size();
    const float k = s.scale;
    if (s.geoms.size() != n) s.geoms.assign(n, GeomSlot{});
    if (n == 0) {
        s.prevCenters.clear();
        s.separatorX = -1.0f;
        s.hoverIndex = static_cast<size_t>(-1);
        return false;
    }

    // ---- 实时游标：窗口每帧随展宽位移，事件坐标会过期，直接换算 ----
    float hitBottomY = static_cast<float>(s.winH);  // 命中区下沿（窗口客户坐标）
    {
        POINT cp{};
        GetCursorPos(&cp);
        RECT wr{};
        if (GetWindowRect(s.hwnd, &wr)) {
            s.mouseX = static_cast<float>(cp.x - wr.left);
            s.mouseY = static_cast<float>(cp.y - wr.top);
            // 每帧用物理光标位置自愈 mouseOverDock：不依赖 LL 钩子是否
            // 正好送达最底一行，贴底/空隙悬停更稳定。
            // 注意：判定必须用「本帧目标几何」—— 顶边 = 本帧目标窗口顶边
            // （DockWindowYAt：与 UpdateDockPosition 同一份公式，FrameTick 已
            // 先行推进 offset）。绝不能用缓存 winY 或 GetWindowRect 的旧矩形：
            // 收起动画第一帧窗口尚未实际下移，旧矩形会把刚从顶边离开的光标
            // 误判回区内，立即撤销刚发起的收起（17:15:27 事故：收起被“自愈”
            // 荡回，Dock 滞留展开 5.5 秒）。
            const int effTop = DockWindowYAt(s, s.collapseOffset);
            // 全屏让位期间不做进场自愈：Dock 已完全滑出/隐藏，光标位置不
            // 构成"应展开"的理由（否则会立刻撤销收起请求、把 Dock 拉到全屏
            // 画面上）；真值一律按"不在场内"处理
            if (s.fullscreenActive) {
                s.mouseOverDock = false;
            } else {
                // 只用「毛玻璃本体 ∪ 屏幕下缘触发条」判定，不再用整窗矩形
                // 一路延伸到屏幕底边（那是"还没碰到图形就 hover"的根因）
                s.mouseOverDock = OnDockPointer(s, cp, effTop);
                if (s.mouseOverDock) {
                    if (!s.wasOnDock || s.hideRequested) {
                        // 诊断：帧间自愈进场（钩子事件缺失/折返的旁证）
                        const float kNow = (s.scale > 0.f) ? s.scale : 1.f;
                        const RectF bodyNow =
                            BodyRectFixed(kNow, s.winW, s.winH);
                        Logf(L"[帧] 自愈进场 光标=(%d,%d) 目标顶边=%d wasOnDock=%d "
                             L"hideRequested=%d → 复位收起请求"
                             L"（毛玻璃屏幕矩形=[%d,%d..%d,%d]）",
                             cp.x, cp.y, effTop, s.wasOnDock ? 1 : 0,
                             s.hideRequested ? 1 : 0,
                             s.winX + static_cast<int>(bodyNow.X),
                             effTop + static_cast<int>(bodyNow.Y),
                             s.winX + static_cast<int>(bodyNow.X + bodyNow.Width),
                             effTop + static_cast<int>(bodyNow.Y + bodyNow.Height));
                    }
                    s.wasOnDock = true;
                    if (s.hideRequested) s.hideRequested = false;
                }
            }
            // 命中区覆盖到“屏幕底边”（含 Dock 与屏幕下边缘之间的整段空隙），
            // 不再把空隙坐标向上钳制到窗口内，最低一行也能直接命中。
            // +1 让“屏幕底边这一行”（y==bottom）也落入命中区间。
            const int bottom = PrimaryScreenRect().bottom;  // 屏幕底边（非工作区）
            hitBottomY = static_cast<float>(bottom - wr.top + 1);
        }
    }
    const float sigma = kMagnifySigma * k;

    // 悬停以低层钩子/每帧自愈的物理真值 mouseOverDock 为准。mouseInside 只是
    // 窗口 WM_MOUSEMOVE 的旁证，在分层窗口快速移动/输入队列附加异常时会残留
    // true，仅当低层钩子安装失败时才回退使用它（否则人已离开 Dock 仍横向
    // 移动会误触发悬停动画）。
    // 滑动选取期间一律不放大：选中态由白色选中圈（独立光标）表达，物理鼠标
    // 的悬停放大若同时生效会出现「两个高亮」，图标尺寸随手指滑动抖动也会让
    // 圈的位置不稳。
    const bool pointerActive =
        !s.swipeActive &&
        (s.mouseOverDock || (s.mouseInside && g_showDesktopHook == nullptr));

    // ---- 目标缩放（悬停生效，悬停真值由 LL 钩子按光标物理位置维护，
    //     窗口事件在边缘/静止场景不可靠）----
    float activeAny = false;
    for (size_t i = 0; i < n; ++i) {
        float target = 1.0f;
        if (pointerActive && s.prevCenters.size() == n) {
            const float d = s.mouseX - s.prevCenters[i];
            const float f = std::exp(-(d * d) / (2.f * sigma * sigma));
            target = 1.0f + (kMaxScale - 1.0f) * f;
        }
        float cur = s.items[i].scaleAnim;
        cur += (target - cur) * (target > cur ? 0.42f : 0.20f);
        if (std::fabs(target - cur) < 0.004f) cur = target;
        if (cur > 1.001f) activeAny = true;
        s.items[i].scaleAnim = cur;
    }

    // ---- 窗口宽度实时贴合内容：静止时精确包住图标，悬停随放大展宽 ----
    const size_t pinN = s.pinCount;
    const bool withSep = pinN > 0 && pinN < n;

    // ---- 拖拽插入位：按光标 x 与各可见固定槽中心（跳过被拖项）的关系计算。
    // 使用“上一帧”几何（此时尚无空位）：避免“空位移动 → 中心移动 →
    // 插入位再变”的连锁振荡；2px 滞后带防边界抖动。
    if (s.dragPhase == DockDragPhase::Dragging) {
        const float mx = s.mouseX;  // 物理光标客户坐标（本函数顶部每帧自愈）
        int pos = 0, vis = 0;
        for (size_t i = 0; i < pinN; ++i) {
            if (s.items[i].key == s.dragKey) continue;
            const GeomSlot& gm = s.geoms[i];
            if (mx > gm.cx + 2.f * k) pos = vis + 1;
            ++vis;
        }
        if (pos != s.dragInsertPos) {
            s.dragInsertPos = pos;
            s.needsRedraw = true;  // 插入位变化 → 幽灵移槽需要一帧
        }
    }

    // ---- 拖拽重排：行内剔除被拖项，在插入位留出等宽空位槽 ----
    // 空位槽宽度 = 被拖项槽宽 → 总内容宽度不变，窗口不随拖动伸缩/跳动。
    const bool reordering =
        s.dragPhase == DockDragPhase::Dragging && !s.dragKey.empty();
    const float half0 = kIconGapHalf * k;
    float dSlotW = 0.f;      // 空位槽总宽（图标 + 两侧半隙）
    float dIconW = 0.f;      // 空位槽内图标边长（随被拖项当前缩放）
    int gapAtItem = -1;      // 在其槽前插入空位的 items 下标（-1 = 无 / 末尾）
    bool gapAtEnd = false;   // 空位在固定区末尾（分隔线之前）
    s.dragGhostRect = RectF();
    if (reordering) {
        const size_t di = FindItemByKey(s, s.dragKey);
        dIconW = kIconSize * k *
                 (di != static_cast<size_t>(-1) ? s.items[di].scaleAnim
                                                : 1.0f);
        dSlotW = dIconW + half0 * 2.f;
        // 空位插在“可见固定槽序号 == dragInsertPos”的槽位之前；
        // 序号已剔除被拖项（被拖项自身不占可见槽）。
        int vis = 0;
        for (size_t i = 0; i < pinN; ++i) {
            if (s.items[i].key == s.dragKey) continue;
            if (vis == s.dragInsertPos) {
                gapAtItem = static_cast<int>(i);
                break;
            }
            ++vis;
        }
        if (gapAtItem < 0) gapAtEnd = true;  // 插入位在固定区末尾
    }

    float used = kBarPadX * k * 2.f;
    for (size_t i = 0; i < n; ++i) {
        if (reordering && s.items[i].key == s.dragKey) continue;
        used += kIconSize * k * s.items[i].scaleAnim +
                kIconGapHalf * 2.f * k;
        if (static_cast<int>(i) == gapAtItem) used += dSlotW;
    }
    if (reordering && gapAtEnd) used += dSlotW;
    if (withSep) used += kSepGap * k;

    {
        const float margin = kShadowMargin * k;
        const int wantW = static_cast<int>(used + margin * 2.f + 0.5f);
        if (wantW > s.bufferW) {
            // 极端情况兜底：直接扩容缓冲（正常放大预算内不会走到）
            CreateBacking(s, wantW + static_cast<int>(kMagWidthBudget * k),
                          s.winH);
            s.lastIdleW = 0;  // 触发下轮 EnsureWindowSize 校准
        }
        s.winW = std::min(wantW, s.bufferW);
        UpdateDockPosition(s);
    }

    // 框体几何恒定：槽位、图标基线、命中区全部以 BodyRectFixed 为基准。
    // 悬停时 scaleAnim 只放大图标自身（宽高同步），图标底边不动 → 视觉上
    // 图标从壳内向上长，壳（边框）高度一格不变。
    const RectF body = BodyRectFixed(k, s.winW, s.winH);

    float x = body.X + std::max((body.Width - used) * 0.5f, 0.f) +
              kBarPadX * k;
    const float iconBottom = body.Y + body.Height - kPadBottom * k;

    // 「保持顶栏」模式：把毛玻璃顶边的真实屏幕坐标记一行日志（只在变化时写），
    // 供让出的高度带对账：KeepTopDockReserve 必须让最大化窗口底边正好落在
    // 这里 2px 之上（keep_top.h 的 kMaxWindowToDockGapBase）。
    // 框体恒定后，这里的顶边在任何时刻都等于静止态顶边（预留值与实际间距
    // 不再有"悬停时 ≥ 目标值"的偏差）。
    if (s.keepTopReserve > 0) {
        const int glassTopScreen = s.winY + static_cast<int>(body.Y + 0.5f);
        const int reserveGapPx =
            MulDiv(keeptop::kMaxWindowToDockGapBase, s.dpi, 96);
        // 每个「让出高度带」只记一条：预留值一变（模式切换 / 自动收起切换 /
        // 顶栏高度变化）就重新记一条，方便事后对账
        static int s_lastGlassForReserve = -1;
        if (s_lastGlassForReserve != s.keepTopReserve) {
            s_lastGlassForReserve = s.keepTopReserve;
            const int waBottom = PrimaryScreenRect().bottom - s.keepTopReserve;
            // 框体恒定：这里的顶边不随悬停变化（ActualGap 任何时刻都等于
            // 目标间距）。日志附上当前峰值仅作参考——峰值只影响图标高度。
            Logf(L"[保持顶栏] 毛玻璃顶边对账：客户y=%.0f 屏幕y=%d 工作区底边=%d "
                 L"实际间距=%d 目标间距=%d 当前峰值=%.2f 框体高=%.0f "
                 L"（winY=%d offset=%.1f winH=%d）",
                 body.Y, glassTopScreen, waBottom, glassTopScreen - waBottom,
                 reserveGapPx, CurrentPeakScale(s), body.Height, s.winY,
                 s.collapseOffset, s.winH);
        }
    }

    s.separatorX = -1.0f;
    bool animLeft = activeAny;

    if (s.prevCenters.size() != n) s.prevCenters.assign(n, 0.f);

    for (size_t i = 0; i < n; ++i) {
        const DockItem& it = s.items[i];
        const bool dragged = reordering && it.key == s.dragKey;
        if (dragged) {
            // 被拖项行内剔除（宽度由插入位空位槽补回，见 used 计算）：
            // 几何置空 → 不可命中、不参与高斯放大，本帧也不绘制。
            GeomSlot& gm = s.geoms[i];
            gm.hit = RectF();
            gm.icon = RectF();
            gm.cx = -1e6f;
            s.prevCenters[i] = gm.cx;
            continue;
        }
        const float half = kIconGapHalf * k;
        const float w = kIconSize * k * it.scaleAnim;
        if (static_cast<int>(i) == gapAtItem) {
            // 插入位：先落幽灵槽（等宽空位），后续图标整体右移留出空间
            s.dragGhostRect =
                RectF(x + half0, iconBottom - dIconW, dIconW, dIconW);
            x += dSlotW;
        }
        x += half;  // 前导半隙：与 used 的每槽 2*half 口径一致，
                    // 缺了会把每槽 6px 全部累积成右端空隙
        const float left = x;
        GeomSlot& gm = s.geoms[i];
        // 命中区从玻璃主体顶部一直延伸到屏幕底边（含透明下边缘/贴底空隙），
        // 这样光标贴近屏幕下边缘（含空隙内最低一行）仍能稳定命中并悬停到对应图标。
        gm.hit = RectF(left, body.Y + 2.f, w + half * 2.f,
                       hitBottomY - (body.Y + 2.f));
        gm.icon = RectF(left, iconBottom - w, w, w);
        gm.cx = left + w * 0.5f;
        s.prevCenters[i] = gm.cx;
        x = left + w + half;

        if (withSep && i + 1 == pinN) {
            if (reordering && gapAtEnd) {
                // 空位在固定区末尾：分隔线与运行区整体右移，幽灵槽落在
                // 分隔线左侧（与“固定区末尾”的直觉一致）
                s.dragGhostRect =
                    RectF(x + half0, iconBottom - dIconW, dIconW, dIconW);
                x += dSlotW;
            }
            s.separatorX = x + kSepGap * k * 0.5f;
            x += kSepGap * k;
        }
    }
    if (reordering && gapAtEnd && !withSep) {
        // 无分隔线（只有固定区）：空位槽直接追加在行尾
        s.dragGhostRect =
            RectF(x + half0, iconBottom - dIconW, dIconW, dIconW);
        x += dSlotW;
    }

    // ---- 悬停命中（含悬停时间戳维护）----
    // 使用鼠标物理位置（LL 钩子维护的 mouseOverDock）而不是仅依赖窗口
    // WM_MOUSEMOVE：透明下边缘/空隙可能不派发窗口鼠标消息，否则贴近
    // 屏幕下边缘时悬停会闪烁。
    LONG newHover = -1;
    if (pointerActive) {
        for (size_t i = 0; i < n; ++i) {
            const RectF& r = s.geoms[i].hit;
            if (s.mouseX >= r.X && s.mouseX < r.X + r.Width &&
                s.mouseY >= r.Y && s.mouseY < r.Y + r.Height) {
                newHover = static_cast<LONG>(i);
                break;
            }
        }
    }
    const size_t hoverIdx = newHover < 0 ? static_cast<size_t>(-1)
                                         : static_cast<size_t>(newHover);
    if (hoverIdx != s.hoverIndex) {
        s.hoverIndex = hoverIdx;
        s.hoverSince = GetTickCount64();
        s.needsRedraw = true;
        // 悬停名称提示是时间驱动（480ms 后需要一帧绘制）。空闲已停帧，
        // 用一次性定时器到期踢帧，替代“悬停期间持续跑帧”。
        SetTimer(s.hwnd, kTooltipTimerId,
                 static_cast<UINT>(kTooltipDelayMs), nullptr);
    }

    // 一次性布局自检日志（排查显示问题时对账：窗口宽 ↔ 首末槽位）
    static bool geomLogged = false;
    if (!geomLogged) {
        geomLogged = true;
        Logf(L"布局自检：winW=%d n=%u pinN=%u 首槽left=%.0f 末槽cx=%.0f",
             s.winW, static_cast<unsigned>(n), static_cast<unsigned>(pinN),
             s.geoms.front().icon.X, s.geoms.back().cx);
    }

    // 只返回槽位缓动是否仍在进行。悬停状态不再让每帧持续跑（空闲零
    // 唤醒的关键）：悬停提示由 kTooltipTimerId 踢帧，悬停态变化本身
    // 由鼠标事件踢帧。
    return animLeft;
}

// ============================== 绘制 ==============================

void AddRoundRect(GraphicsPath& path, const RectF& r, float radius) {
    const float d = radius * 2.f;
    path.AddArc(r.X, r.Y, d, d, 180.f, 90.f);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270.f, 90.f);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.f, 90.f);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90.f, 90.f);
    path.CloseFigure();
}

void DrawGlassBody(Graphics& g, const RectF& body, float radius, float k) {
    GraphicsPath p;
    AddRoundRect(p, body, radius);

    // 竖向渐变玻璃体：整体高透近乎无色，仅底部用中性灰轻压
    // （"底部颜色有点深"，顶部完全让壁纸透过来）
    LinearGradientBrush lg(
        body,
        Color(30, 255, 255, 255),
        Color(96, 96, 100, 112),
        LinearGradientModeVertical);
    {
        Color colors[3] = {
            Color(22, 255, 255, 255),   // 顶：几乎全透
            Color(58, 180, 184, 196),   // 中：轻微灰雾
            Color(96, 92, 96, 108),     // 底：偏深的冷灰托底
        };
        REAL positions[3] = {0.0f, 0.6f, 1.0f};
        lg.SetInterpolationColors(colors, positions, 3);
    }
    g.FillPath(&lg, &p);

    // 顶缘微光带（极低 alpha，只留一丝玻璃感，避免形成白色细线）
    {
        RectF gloss(body.X, body.Y, body.Width, 8.f * k);
        LinearGradientBrush glossGrad(
            gloss, Color(42, 255, 255, 255), Color(0, 255, 255, 255),
            LinearGradientModeVertical);
        Region clipRegion(&p);
        g.SetClip(&clipRegion);
        g.FillRectangle(&glossGrad, gloss);
        g.ResetClip();
    }

    // 单一边框：仅一条低对比亮边勾出轮廓（不再叠加内沿暗线）
    {
        Pen rim(Color(78, 255, 255, 255), 1.2f * k);
        g.DrawPath(&rim, &p);
    }
}

void DrawSeparator(Graphics& g, AppState& s, float iconBottom, float k) {
    if (s.separatorX < 0) return;
    const float h = kIconSize * k * 0.58f;
    const float y0 = iconBottom - h;
    // 深色玻璃上用单条低透明度亮线，避免双线视觉杂质
    Pen line(Color(70, 255, 255, 255), 1.0f * k);
    g.DrawLine(&line, s.separatorX, y0, s.separatorX, y0 + h);
}

void DrawFrame(Graphics& g, AppState& s) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    // 图标源已预缩至 ≤160px（见 PreScaleIconSource），目标 ≤73px：
    // Bilinear 已足够（Bicubic 慢 ~6 倍，视觉差异在此比例可忽略）。
    g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
    g.Clear(Color(0, 0, 0, 0));

    const float k = s.scale;
    // 框体（毛玻璃 + 边框）用恒定几何：悬停放大只作用在图标上，边框高度
    // 一格不变（这是本文件"悬停不改边框高度"的唯一出口）。
    const RectF body = BodyRectFixed(k, s.winW, s.winH);
    const float radius = kCornerRadius * k;
    const float iconBottom = body.Y + body.Height - kPadBottom * k;
    const float dotCy = iconBottom + kDotDrop * k;

    DrawGlassBody(g, body, radius, k);
    DrawSeparator(g, s, iconBottom, k);

    const size_t n = s.items.size();

    // 第 1 层：悬停光晕（画在图标之下）
    if (s.hoverIndex < n) {
        const RectF& ib = s.geoms[s.hoverIndex].icon;
        const float cx = ib.X + ib.Width * 0.5f;
        const float cy = ib.Y + ib.Height * 0.5f;
        const float gr = ib.Width * 0.78f;
        GraphicsPath gp;
        gp.AddEllipse(cx - gr, cy - gr, gr * 2.f, gr * 2.f);
        PathGradientBrush pg(&gp);
        pg.SetCenterColor(Color(64, 255, 255, 255));
        const Color surround = Color(0, 255, 255, 255);
        INT cnt = 1;
        pg.SetSurroundColors(&surround, &cnt);
        g.FillPath(&pg, &gp);
    }

    // 第 2 层：图标（底端对齐 + 启动弹跳偏移）
    const bool reordering =
        s.dragPhase == DockDragPhase::Dragging && !s.dragKey.empty();
    for (size_t i = 0; i < n; ++i) {
        const DockItem& it = s.items[i];
        if (reordering && it.key == s.dragKey) continue;  // 被拖项由落位幽灵绘制
        const GeomSlot& gm = s.geoms[i];
        const float dy = BounceOffsetFor(s, it.key);
        RectF box = gm.icon;
        box.Y += dy;
        if (it.icon) {
            g.DrawImage(it.icon, box, 0.f, 0.f,
                        static_cast<REAL>(it.icon->GetWidth()),
                        static_cast<REAL>(it.icon->GetHeight()), UnitPixel,
                        nullptr);
        } else {
            // 提取失败占位：圆角方块
            GraphicsPath pp;
            AddRoundRect(pp, RectF(box.X + box.Width * .15f,
                                   box.Y + box.Width * .15f,
                                   box.Width * .7f, box.Width * .7f),
                         8.f * k);
            SolidBrush br(Color(180, 178, 182, 194));
            g.FillPath(&br, &pp);
        }
        // 第 3 层：运行圆点（深色玻璃上用白色，macOS 深色 Dock 同款）
        // 中键关闭已发出后立即抑制圆点，不等待实际退出/下一次刷新。
        if ((it.hasWindow || it.trayMarked) &&
            s.closingKeys.find(it.key) == s.closingKeys.end()) {
            const float r = 2.6f * k;
            SolidBrush dot(Color(225, 244, 246, 250));
            g.FillEllipse(&dot, gm.cx - r, dotCy - r + dy * 0.2f, r * 2.f,
                          r * 2.f);
        }
    }

    // 第 3.5 层：拖拽重排的空位幽灵（图标 + 白圈高亮，落在插入位空槽内）
    if (reordering) {
        const size_t di = FindItemByKey(s, s.dragKey);
        if (di != static_cast<size_t>(-1) && s.dragGhostRect.Width > 0.1f) {
            const RectF& gr = s.dragGhostRect;
            const DockItem& dit = s.items[di];
            GraphicsPath gp;
            AddRoundRect(gp, gr, 9.f * k);
            SolidBrush fill(Color(66, 255, 255, 255));
            g.FillPath(&fill, &gp);
            if (dit.icon) {
                g.DrawImage(dit.icon, gr, 0.f, 0.f,
                            static_cast<REAL>(dit.icon->GetWidth()),
                            static_cast<REAL>(dit.icon->GetHeight()),
                            UnitPixel, nullptr);
            }
            Pen ring(Color(200, 255, 255, 255), 1.5f * k);
            g.DrawPath(&ring, &gp);
        }
    }

    // 第 3.6 层：滑动切换的「选中圈」—— Dock 自己的光标（不是鼠标指针）。
    // 白圈绕选中应用图标一圈：先在圈外侧垫一道半透明深色描边（浅色壁纸/
    // 白色图标上也留得住轮廓），再压一道白色主圈。圈随 s.swipeIndex 移动，
    // 物理鼠标全程不动。
    if (s.swipeActive && s.swipeIndex < n && !reordering) {
        const GeomSlot& gm = s.geoms[s.swipeIndex];
        if (gm.icon.Width > 0.f && gm.icon.Height > 0.f) {
            const float inner = 2.5f * k;   // 圈与图标之间的呼吸间隙
            const float outer = 2.0f * k;   // 深色垫圈再往外一档
            const RectF ring(gm.icon.X - inner, gm.icon.Y - inner,
                             gm.icon.Width + inner * 2.f,
                             gm.icon.Height + inner * 2.f);
            GraphicsPath shadow;
            AddRoundRect(shadow,
                         RectF(ring.X - outer, ring.Y - outer,
                               ring.Width + outer * 2.f,
                               ring.Height + outer * 2.f),
                         13.0f * k);
            Pen dark(Color(84, 0, 0, 0), 3.2f * k);
            g.DrawPath(&dark, &shadow);

            GraphicsPath rp;
            AddRoundRect(rp, ring, 11.0f * k);
            // 圈内极淡的白色填充：把图标从背景里轻轻托起来（跟随壁纸，
            // 不破坏毛玻璃的高透观感）
            SolidBrush glow(Color(22, 255, 255, 255));
            g.FillPath(&glow, &rp);
            Pen white(Color(246, 255, 255, 255), 2.4f * k);
            g.DrawPath(&white, &rp);
        }
    }

    // 第 4 层：悬停名称提示
    if (s.uiFont && s.hoverIndex < n && !reordering &&
        GetTickCount64() - s.hoverSince > kTooltipDelayMs) {
        const DockItem& it = s.items[s.hoverIndex];
        // 度量缓存：MeasureString 是 GDI+ 高成本操作。以完整显示名为键，
        // 截断结果只在名称或最大宽度（窗口宽随悬停展宽变化）改变时重测。
        static std::wstring cachedKey;
        static std::wstring cachedText;
        static RectF cachedMeasured;
        static float cachedMaxTextW = -1.f;
        std::wstring text = it.displayName;
        const float maxTextW = body.Width * 0.4f;
        if (text != cachedKey ||
            std::fabs(maxTextW - cachedMaxTextW) > 1.0f) {
            // 文本截断（超出 maxTextW 时逐字缩短）
            std::wstring t = text;
            for (;;) {
                RectF m{};
                g.MeasureString(t.c_str(), static_cast<INT>(t.size()),
                                s.uiFont, PointF(0.f, 0.f), &m);
                if (m.Width <= maxTextW || t.size() <= 2) break;
                t.resize(t.size() - 1);
                if (t.size() > 1) t[t.size() - 1] = L'…';
            }
            RectF m{};
            g.MeasureString(t.c_str(), static_cast<INT>(t.size()), s.uiFont,
                            PointF(0.f, 0.f), &m);
            cachedKey = text;
            cachedText = std::move(t);
            cachedMeasured = m;
            cachedMaxTextW = maxTextW;
        }
        text = cachedText;
        const RectF& measured = cachedMeasured;
        const float tw = measured.Width + 24.f * k;
        const float th = 27.f * k;
        const float tipCenterX = s.geoms[s.hoverIndex].cx;
        const float tipX = std::max(std::min(tipCenterX - tw * 0.5f,
                                             body.X + body.Width - tw -
                                                 4.f * k),
                                    body.X + 4.f * k);
        const float tipY = std::max(body.Y - th * 0.42f, 3.f * k);
        RectF pill(tipX, tipY, tw, th);
        GraphicsPath pillPath;
        AddRoundRect(pillPath, pill, th * 0.5f);
        SolidBrush pillBg(Color(228, 26, 27, 33));
        g.FillPath(&pillBg, &pillPath);
        SolidBrush fgWhite(Color(255, 245, 246, 248));
        StringFormat sf;
        sf.SetAlignment(StringAlignmentCenter);
        sf.SetLineAlignment(StringAlignmentCenter);
        g.DrawString(text.c_str(), static_cast<INT>(text.size()), s.uiFont,
                     pill, &sf, &fgWhite);
    }
}

void DrawAndPresent(AppState& s) {
    if (!s.surface) return;
    Graphics g(s.surface);
    DrawFrame(g, s);
    PresentSurface(s);
    s.needsRedraw = false;
}

// ============================== 交互动作 ==============================

int HitIndexAt(AppState& s, float x, float y) {
    for (size_t i = 0; i < s.geoms.size(); ++i) {
        const RectF& r = s.geoms[i].hit;
        if (x >= r.X && x < r.X + r.Width && y >= r.Y && y < r.Y + r.Height) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// 主窗口形态门槛：≥ 400×300（多窗口应用的辅助窗——网易云歌词/迷你/弹窗
// 等——都不达标，不会被当成“应用本体”）
constexpr long kMainWindowMinArea = 400L * 300L;

// 询问顶栏:它是否也认为"该窗口所属应用"就是当前聚焦应用。
// 返回 1 = 顶栏确认 / 0 = 顶栏明确否认 / -1 = 顶栏未运行或未应答
// (调用方退回系统前台判定,行为与旧版一致)。
int QueryTopBarFocusAgreement(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return -1;
    HWND bar = FindWindowW(L"DesktopTopBarWindow", nullptr);
    if (!bar || !IsWindow(bar)) return -1;
    DWORD_PTR answer = 0;
    if (SendMessageTimeoutW(bar, kMsgTopBarFocusQuery,
                            reinterpret_cast<WPARAM>(hwnd), 0,
                            SMTO_ABORTIFHUNG | SMTO_BLOCK, 200,
                            &answer) == 0) {
        return -1;
    }
    return answer ? 1 : 0;
}

// 顶栏明确否认"前台窗口所属应用 = 当前聚焦应用"时返回 false：
// 顶栏的聚焦应用无条件跟随系统前台，正常不会否认；只有前台事件还没被
// 顶栏处理完（目标仍是旧值）时才可能出现不一致。此时点 Dock 图标应走
// "聚焦该应用"分支,而不是把它当成"已在前台"去最小化。
bool ForegroundAppConfirmedByTopBar(HWND fg) {
    if (QueryTopBarFocusAgreement(fg) != 0) return true;
    Logf(L"前台应用与顶栏聚焦目标不一致 → 按“未聚焦”处理（点图标 = 聚焦）");
    return false;
}

bool AppOwnsForeground(const DockItem& item) {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    if (IsCloaked(fg)) return false;
    // 桌面/任务栏等 shell 窗口不能算“应用前台”。尤其是 explorer.exe
    // 同时是系统 shell 和文件管理器宿主：桌面没有其他窗口时，前台可能
    // 是 Progman/WorkerW/ApplicationFrameWindow 等 shell 窗口，若按同
    // 进程误判为“资源管理器已聚焦”，点击 Dock 图标只会走最小化分支，
    // 永远无法打开被隐藏/最小化的文件管理器窗口。
    if (IsShellSystemClass(fg)) return false;
    // 前台必须是“主窗口形态”：歌词/迷你/弹窗等辅助窗抢前台时不算聚焦态，
    // 否则点 Dock 图标会误触发“最小化全部”而非“聚焦主窗口”
    RECT rc{};
    if (!GetWindowRect(fg, &rc)) return false;
    const long area = static_cast<long>(rc.right - rc.left) *
                      static_cast<long>(rc.bottom - rc.top);
    if (area < kMainWindowMinArea) return false;
    for (HWND w : item.windows) {
        if (!IsWindow(w)) continue;
        if (fg == w) return ForegroundAppConfirmedByTopBar(fg);
    }
    // 同进程多顶级窗口：前台属于同 exe 即算聚焦态。
    // 但对 explorer.exe 这个“shell + 文件管理器”双身份进程做特判：
    // 只有真正的文件管理器窗口（CabinetWClass/ExploreWClass）才算该
    // Dock 项的前台；其余同进程 shell/辅助窗口不属于用户的应用窗口。
    DWORD fgPid = PidOf(fg);
    if (ToLower(PathBasename(ImagePathOfPid(fgPid))) == L"explorer.exe" &&
        !IsFileExplorerWindow(fg)) {
        return false;
    }
    for (HWND w : item.windows) {
        if (!IsWindow(w)) continue;
        if (PidOf(w) == fgPid) return ForegroundAppConfirmedByTopBar(fg);
    }
    return false;
}

// ============================== 后台应用挂起 ==============================
//
// 口径（详见 app_suspend.h）：
//   应用身份 = DockItem.key（归一化 exe 完整路径）
//   进程集合 = 同 exe 的全部进程 + 安装目录树内由它们派生的辅助进程
//   挂起条件 = 窗口全部最小化，或纯托盘驻留（没有任何可见窗口）且用户
//              未单独豁免；还有可见且未最小化窗口的应用保持正常运行
// 顶栏焦点 = 顶栏当前 targetHwnd 所属的应用；顶栏无条件跟随系统前台，
// 因此它通常就等于 GetForegroundWindow 的应用。系统前台应用仍额外保护，
// 避免消息时序差（顶栏目标还没来得及切换）时把用户正在操作的应用冻结。
//
// 三条时间/安全边界：
//   1. 焦点离开后等 kSuspendGraceMs，避免切换瞬间的假“未聚焦”；
//   2. 刚启动的进程由 Suspender 的最小年龄保护挡下；
//   3. UAC/锁屏安全桌面期间不发新的挂起请求。

HWND QueryTopBarTargetHwnd() {
    HWND bar = FindWindowW(L"DesktopTopBarWindow", nullptr);
    if (!bar || !IsWindow(bar)) return nullptr;
    DWORD_PTR answer = 0;
    if (SendMessageTimeoutW(bar, kMsgTopBarTargetQuery, 0, 0,
                            SMTO_ABORTIFHUNG | SMTO_BLOCK, 150,
                            &answer) == 0) {
        return nullptr;
    }
    return reinterpret_cast<HWND>(answer);
}

// 顶栏目标的带缓存读取。
//
// 为什么不再每次都问：SendMessageTimeoutW 是一次**跨进程同步**调用，除了 Dock
// 自己的开销，还会把顶栏线程从等待里唤醒并让它计算一次目标 —— 2s 保底每拍都问，
// 等于给两个组件各加了一份常驻唤醒。顶栏本来就实现了“目标变化主动推
// kMsgTopBarTargetChanged”（见 topbar_main.cpp 的 kDockTargetChangedMsg），
// 缓存只是把这条已有的事件通道用起来。
//
// 失效条件只有两个，都很便宜：
//   1. 顶栏没运行 / 换了窗口（重启）→ 绑定窗口变了就重查一次；
//   2. 缓存从未建立（Dock 先于顶栏启动、或顶栏刚重启还没来得及推）。
HWND TopBarTargetCached(AppState& s) {
    HWND bar = FindWindowW(L"DesktopTopBarWindow", nullptr);
    if (!bar || !IsWindow(bar)) {
        s.topBarTargetValid = false;
        s.topBarTargetFrom = nullptr;
        return nullptr;
    }
    if (!s.topBarTargetValid || s.topBarTargetFrom != bar) {
        s.topBarTarget = QueryTopBarTargetHwnd();
        s.topBarTargetFrom = bar;
        s.topBarTargetValid = true;
    }
    return s.topBarTarget;
}

// 把一个窗口映射回 Dock 的分组 key：与 EnumAppWindowProc 完全同口径。
// UWP 穿透 ApplicationFrameHost 取真实 CoreWindow 进程；Steam 等 UI 宿主
// 辅助进程沿父链归并到宿主应用。返回空 = 该窗口不属于任何可挂起应用。
std::wstring AppIdentityKeyForWindow(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd) || IsCloaked(hwnd)) return L"";
    if (IsShellSystemClass(hwnd)) return L"";
    const DWORD pid = PidOf(hwnd);
    if (pid == 0 || IsOwnSuitePid(pid)) return L"";

    std::wstring identity = ImagePathOfPid(pid);
    if (identity.empty()) return L"";

    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 63);
    if (wcscmp(cls, L"ApplicationFrameWindow") == 0) {
        const DWORD realPid = RealIdentityPidForFrame(hwnd);
        if (realPid != 0) {
            const std::wstring real = ImagePathOfPid(realPid);
            if (!real.empty()) identity = real;
        }
    }

    const UiHostMapping* hostMap =
        FindUiHostMapping(ToLower(PathBasename(identity)));
    if (hostMap) {
        WindowGroupContext ctx;
        ctx.selfPid = GetCurrentProcessId();
        const std::wstring host = UiHostExeForPid(&ctx, pid, *hostMap);
        if (!host.empty()) identity = host;
    }
    return identity;
}

// 该条目是否属于“可自动挂起的应用”（与是否正在运行无关：固定但未
// 运行的应用也可以先设置偏好，启动后生效）。系统/套件进程本来就不会
// 被挂起，不显示应用级开关。
bool IsSuspendAppItem(const DockItem& item) {
    const std::wstring base = ToLower(PathBasename(item.key));
    // 只对真实 exe 应用显示开关：目录/未解析的 .lnk 固定项没有可挂起的
    // 进程，给它们显示“暂停”开关只会让人误以为设置生效了。
    if (base.size() <= 4 ||
        base.compare(base.size() - 4, 4, L".exe") != 0) {
        return false;
    }
    return !IsSelfSuiteBinary(base) && !IsInfraBaseline(base);
}

// 用户是否在图标右键菜单里勾选了「不暂停此应用」。同时检查
// 运行 key 与固定项 key：名称合并后的条目（如钉钉 dingtalk.exe ↔ 启动器
// lnk）两个 key 不同，任一命中都算用户已经豁免；旧版 SuspendException*
// 里也混有这两种 key。
bool IsSuspendExcluded(const AppState& s, const std::wstring& key,
                       const std::wstring& pinKey) {
    const std::wstring normalized = appsuspend::NormalizePath(key);
    if (!normalized.empty() && s.suspendExceptions.count(normalized) != 0) {
        return true;
    }
    if (!pinKey.empty()) {
        const std::wstring normalizedPin =
            appsuspend::NormalizePath(pinKey);
        if (!normalizedPin.empty() &&
            s.suspendExceptions.count(normalizedPin) != 0) {
            return true;
        }
    }
    return false;
}

// 「窗口全部最小化」：条目收集到的顶层窗口里，没有任何一个是“可见且
// 未最小化”的。应用自己隐藏/收进托盘的窗口（不可见或被 DWM cloak）同样
// 算已收起。纯托盘应用没有顶层窗口，同样返回 true。
bool AppWindowsAllMinimized(const DockItem& item) {
    for (HWND w : item.windows) {
        if (!IsWindow(w) || IsCloaked(w)) continue;
        // IsWindowVisible 对最小化窗口仍为 TRUE，必须配合 IsIconic 判断。
        if (IsWindowVisible(w) && !IsIconic(w)) return false;
    }
    return true;
}

// 挂起条件：应用仍然打开（有窗口或托盘驻留）、所有窗口都已最小化或
// 根本没有窗口、且没有被用户单独豁免。只要还有一张可见且未最小化的窗口
// 就保持正常运行 —— 用户正在看/随时会切回，冻结会让界面直接卡住；
// 最小化表示用户暂时不用，和纯托盘应用一样可以挂起。基础设施/套件除外。
bool ShouldManageAppSuspend(const AppState& s, const DockItem& item) {
    if (!IsSuspendAppItem(item)) return false;
    // 正在关闭：绝不能冻结。否则应用无法处理 WM_CLOSE，1.5s 内的优雅退出
    // 窗口被浪费，最后只能走强制退出；更糟的是「确认退出？」对话框会被冻住。
    if (s.closingKeys.count(item.key) != 0) return false;
    const bool excluded = IsSuspendExcluded(s, item.key, item.pinKey);
    return appsuspend::ShouldPauseApp(item.hasWindow || item.trayMarked,
                                      !AppWindowsAllMinimized(item),
                                      excluded);
}

// UAC/锁屏会切到安全桌面：此时不做新的挂起切换。否则 UAC 确认框
// 背后的安装程序被冻结后，用户点“是”之后会明显变慢。
bool IsInteractiveDesktopAvailable() {
    HDESK desk = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!desk) return false;
    wchar_t name[64] = {};
    DWORD needed = 0;
    const BOOL ok = GetUserObjectInformationW(
        desk, UOI_NAME, name, sizeof(name), &needed);
    CloseDesktop(desk);
    return ok && _wcsicmp(name, L"Default") == 0;
}

bool IsLaunchPending(const AppState& s, const std::wstring& key) {
    for (const PendingLaunch& p : s.pendingLaunches) {
        if (p.key == key) return true;
    }
    return false;
}

// Dock 图标点击/菜单动作前先把应用恢复运行：被挂起的进程不会处理
// 任何窗口消息，SendMessageTimeout 聚焦/关窗/托盘唤起都会超时。
bool EnsureAppResumedForInteraction(AppState& s, const std::wstring& key) {
    if (s.serviceGuardEnabled) {
        const size_t idx = FindItemByKey(s, key);
        if (idx != static_cast<size_t>(-1)) {
            EnsureServiceGuardRestoredForApp(s, key, s.items[idx].pinKey);
        }
    }
    if (!g_suspender.IsSuspended(key)) return true;
    std::wstring detail;
    const bool ok = g_suspender.Resume(key, &detail);
    s.suspendSince.erase(key);
    Logf(ok ? L"[挂起] 交互前恢复：%ls（%ls）"
            : L"[挂起] 交互前恢复失败：%ls（%ls）",
         key.c_str(), detail.c_str());
    return ok;
}

// 条目是否仍有 Alt+Tab 可见的顶层窗口。item.windows 来自
// EnumAppWindowProc（已过滤隐藏窗/属主窗/工具窗/cloaked 窗），这里只做
// 存活复核。挂起应用按定义没有“可见且未最小化”的窗口，因此命中的必然
// 是仍最小化的窗口 —— 它仍是 Alt+Tab 的合法目标，需要提前恢复。
bool AppHasAltTabWindow(AppState& s, const std::wstring& key) {
    const size_t idx = FindItemByKey(s, key);
    if (idx == static_cast<size_t>(-1)) return false;
    for (HWND w : s.items[idx].windows) {
        if (!IsWindow(w) || IsCloaked(w)) continue;
        if (!IsWindowVisible(w)) continue;
        return true;
    }
    return false;
}

// 把 Alt+Tab 目标窗口映射回仍处于挂起态的应用 key。
// 正常路径与 Dock 分组口径一致（AppIdentityKeyForWindow）；映射失败时
// 按窗口句柄/进程 id 在条目窗口集合里兜底（UWP 宿主、辅助进程、刷新
// 延迟等情况）。返回空 = 目标不属于任何挂起应用。
std::wstring SuspendedKeyForWindow(AppState& s, HWND target) {
    if (!target || !IsWindow(target)) return L"";
    std::wstring key = AppIdentityKeyForWindow(target);
    if (!key.empty() && g_suspender.IsSuspended(key)) return key;

    const DWORD pid = PidOf(target);
    if (pid == 0) return L"";
    for (const DockItem& item : s.items) {
        if (!g_suspender.IsSuspended(item.key)) continue;
        for (HWND w : item.windows) {
            if (!IsWindow(w)) continue;
            if (w == target || PidOf(w) == pid) return item.key;
        }
    }
    return L"";
}

// Alt+Tab 切换前恢复挂起应用。
//
// 为什么不是“只恢复目标”：
//   - EVENT_SYSTEM_SWITCHSTART 只给出初始目标；Alt 按住期间再按 Tab 的
//     选择变化没有公开事件，最终目标在松手前不可知；
//   - 可能被选中的集合 = 仍有可见顶层窗口的挂起应用。纯托盘应用没有
//     窗口，不会出现在 Alt+Tab，继续挂起不唤醒。
// 先恢复目标（若有），再恢复其余候选；重复调用幂等（已恢复的 key 会被
// Suspender 跳过），所以提前触发 + SWITCHSTART 可以放心叠加。
size_t ResumeAltTabCandidates(AppState& s, HWND target,
                              const wchar_t* phase) {
    if (!s.suspendInactive) return 0;

    std::unordered_set<std::wstring> keys;
    const std::wstring targetKey = SuspendedKeyForWindow(s, target);
    if (!targetKey.empty()) keys.insert(targetKey);
    for (const std::wstring& key : g_suspender.SuspendedKeys()) {
        if (AppHasAltTabWindow(s, key)) keys.insert(key);
    }

    size_t resumed = 0;
    std::wstring names;
    for (const std::wstring& key : keys) {
        if (!g_suspender.IsSuspended(key)) continue;
        std::wstring detail;
        const bool ok = g_suspender.Resume(key, &detail);
        s.suspendSince.erase(key);
        if (!ok) {
            Logf(L"[挂起] Alt+Tab 恢复失败：%ls（%ls）", key.c_str(),
                 detail.c_str());
            continue;
        }
        ++resumed;
        if (names.size() < 120) {
            if (!names.empty()) names += L", ";
            names += PathBasename(key);
        }
    }
    if (resumed > 0) {
        Logf(L"[挂起] Alt+Tab（%ls）→ 恢复 %zu 个挂起应用：%ls", phase,
             resumed, names.c_str());
    }
    return resumed;
}

// 前台已经切到一个挂起应用：立即只恢复它。
// 触摸板手势、任务栏/托盘唤起等路径可能在激活后才产生前台事件；这是
// 没有“切换前”信号时的最快兜底，不扩大候选集合（只恢复目标应用）。
void ResumeForegroundSuspendedApp(AppState& s, HWND foreground) {
    if (!s.suspendInactive || g_suspender.TrackedProcessCount() == 0) return;
    if (!foreground || !IsWindow(foreground)) return;
    const std::wstring key = SuspendedKeyForWindow(s, foreground);
    if (key.empty()) return;
    std::wstring detail;
    if (!g_suspender.Resume(key, &detail)) {
        Logf(L"[挂起] 前台切到挂起应用但恢复失败：%ls（%ls）", key.c_str(),
             detail.c_str());
        return;
    }
    s.suspendSince.erase(key);
    Logf(L"[挂起] 前台已切到挂起应用 → 恢复 %ls（%ls）", key.c_str(),
         detail.c_str());
}

void LogSuspendResultThrottled(AppState& s, const std::wstring& key,
                               const wchar_t* fmt, const std::wstring& a,
                               const std::wstring& b) {
    const ULONGLONG now = GetTickCount64();
    auto it = s.suspendLogAt.find(key);
    if (it != s.suspendLogAt.end() &&
        now - it->second < kSuspendLogRepeatMs) {
        return;
    }
    s.suspendLogAt[key] = now;
    Logf(fmt, a.c_str(), b.c_str());
}

// 复核所有 Dock 应用的挂起/恢复状态。恢复立即执行，挂起先过宽限期。
// focusHint/useHint：顶栏目标变化消息直接带来的目标（避免再查询一次）；
// 其余路径（2s 保底、开关切换）传 false 由本函数向顶栏查询。
void ReconcileAppSuspend(AppState& s, HWND focusHint = nullptr,
                         bool useHint = false) {
    if (!s.hwnd) return;

    if (!s.suspendInactive) {
        if (g_suspender.TrackedProcessCount() > 0) {
            g_suspender.ResumeAll();
            Logf(L"[挂起] 功能关闭 → 已恢复全部挂起进程");
        }
        s.suspendSince.clear();
        return;
    }

    // 已挂起进程数 + 是否真的存在“可挂起候选”：两者都为空时这一拍无事可做，
    // 不必花一次跨进程 SendMessageTimeout 去问顶栏目标、也不必开输入桌面探针。
    // （候选判定与下面主循环同口径，只是提前短路，代价是每个条目几次廉价查询。）
    bool anyCandidate = false;
    for (const DockItem& item : s.items) {
        if (!ShouldManageAppSuspend(s, item)) continue;
        anyCandidate = true;
        break;
    }
    if (!anyCandidate && g_suspender.TrackedProcessCount() == 0) {
        s.suspendSince.clear();
        return;
    }

    // 顶栏是“当前焦点”的唯一来源；顶栏被关掉时没有判定依据，恢复全部，
    // 不能把“无顶栏”当成“所有应用都未聚焦”而冻结整个后台。
    if (!FindWindowW(L"DesktopTopBarWindow", nullptr)) {
        if (g_suspender.TrackedProcessCount() > 0) {
            g_suspender.ResumeAll();
            Logf(L"[挂起] 顶栏未运行 → 已恢复全部挂起进程");
        }
        s.suspendSince.clear();
        return;
    }

    // 安全桌面/锁屏：只维持现状，不发新切换。等回到 Default 桌面后，
    // 下一次 2s 保底会继续。
    if (!IsInteractiveDesktopAvailable()) return;

    const HWND focusWnd = useHint ? focusHint : TopBarTargetCached(s);
    const HWND foregroundWnd = GetForegroundWindow();
    const std::wstring focusKey = AppIdentityKeyForWindow(focusWnd);
    // 安全兜底：即使顶栏还粘着旧目标，也绝不把系统当前前台应用冻结。
    const std::wstring foregroundKey =
        AppIdentityKeyForWindow(foregroundWnd);
    const DWORD focusPid = focusWnd ? PidOf(focusWnd) : 0;
    const DWORD foregroundPid = foregroundWnd ? PidOf(foregroundWnd) : 0;

    std::unordered_set<std::wstring> keep;
    if (!focusKey.empty()) keep.insert(focusKey);
    if (!foregroundKey.empty()) keep.insert(foregroundKey);
    // key 映射失败时的第二道保险：只要目标/前台窗口的进程出现在条目
    // 已收集的窗口里，也按“聚焦”处理，绝不把用户正在看的应用冻结。
    auto itemHasPid = [](const DockItem& item, DWORD pid) {
        if (pid == 0) return false;
        for (HWND w : item.windows) {
            if (IsWindow(w) && PidOf(w) == pid) return true;
        }
        return false;
    };

    const ULONGLONG now = GetTickCount64();
    ULONGLONG nextRetry = UINT64_MAX;
    std::unordered_set<std::wstring> managed;
    std::vector<appsuspend::SuspendRequest> due;
    std::vector<std::wstring> dueNames;

    for (const DockItem& item : s.items) {
        const std::wstring& key = item.key;
        if (!ShouldManageAppSuspend(s, item)) {
            // 还有可见且未最小化的窗口 / 用户已豁免 / 非后台应用：
            // 不挂起，且如果之前已挂起（条件在运行中发生了变化）
            // 立即恢复。
            if (g_suspender.IsSuspended(key)) {
                std::wstring detail;
                g_suspender.Resume(key, &detail);
                Logf(L"[挂起] 不符合挂起条件 → 恢复 %ls（%ls）",
                     key.c_str(), detail.c_str());
            }
            s.suspendSince.erase(key);
            continue;
        }
        managed.insert(key);

        const bool keepByPid = itemHasPid(item, focusPid) ||
                               itemHasPid(item, foregroundPid);
        if (keep.count(key) || keepByPid) {
            if (g_suspender.IsSuspended(key)) {
                std::wstring detail;
                const bool ok = g_suspender.Resume(key, &detail);
                Logf(ok ? L"[挂起] 重新聚焦 → 恢复 %ls（%ls）"
                        : L"[挂起] 重新聚焦 → 恢复失败 %ls（%ls）",
                     key.c_str(), detail.c_str());
            }
            s.suspendSince.erase(key);
            continue;
        }

        if (IsLaunchPending(s, key)) {
            // 启动流程还没结束，绝不在这时候挂起；启动完成后再从 0 计宽限。
            s.suspendSince.erase(key);
            continue;
        }

        // Alt+Tab 保护期：用户正在切换器里选择，或目标窗口刚被恢复、
        // 还原动画与紧随其后的前台/顶栏目标事件还没落定。这段时间只允许
        // 恢复，绝不再发起挂起 —— 否则刚恢复的应用会在激活前又被冻住。
        // 保护期结束后的下一次 Reconcile 仍按 kSuspendGraceMs 重新计宽限。
        if (now < s.altTabSuppressUntil) {
            nextRetry = std::min(nextRetry, s.altTabSuppressUntil);
            continue;
        }

        auto sinceIt = s.suspendSince.find(key);
        if (sinceIt == s.suspendSince.end()) {
            sinceIt = s.suspendSince.emplace(key, now).first;
        }
        const ULONGLONG elapsed = now - sinceIt->second;
        if (elapsed < kSuspendGraceMs) {
            nextRetry = std::min(nextRetry, sinceIt->second + kSuspendGraceMs);
            continue;
        }
        appsuspend::SuspendRequest req;
        req.appKey = key;
        req.displayName = item.displayName;
        due.push_back(std::move(req));
        dueNames.push_back(item.displayName);
    }

    // 已经不在 Dock（应用退出/被隐藏）但仍处于挂起状态的 key：立即恢复。
    for (const std::wstring& key : g_suspender.SuspendedKeys()) {
        if (managed.count(key)) continue;
        std::wstring detail;
        g_suspender.Resume(key, &detail);
        Logf(L"[挂起] 离开 Dock → 恢复 %ls（%ls）", key.c_str(),
             detail.c_str());
        s.suspendSince.erase(key);
    }
    for (auto it = s.suspendSince.begin(); it != s.suspendSince.end();) {
        if (managed.count(it->first)) {
            ++it;
        } else {
            it = s.suspendSince.erase(it);
        }
    }

    // 全部 Dock key：用于把「应用 A 拉起的应用 B」排除在 A 的辅助
    // 进程之外（典型：Office 同一安装目录下的 WINWORD → EXCEL）。
    std::vector<std::wstring> allAppKeys;
    allAppKeys.reserve(s.items.size());
    for (const DockItem& item : s.items) allAppKeys.push_back(item.key);

    if (!due.empty()) {
        const auto results = g_suspender.SuspendMany(due, allAppKeys);
        for (size_t i = 0; i < results.size() && i < due.size(); ++i) {
            const auto& r = results[i];
            const std::wstring& key = due[i].appKey;
            const std::wstring& name = dueNames[i];
            switch (r.code) {
                case appsuspend::SuspendCode::Suspended:
                    Logf(L"[挂起] %ls：%ls（%ls）", name.c_str(),
                         r.detail.c_str(), key.c_str());
                    s.suspendLogAt.erase(key);
                    break;
                case appsuspend::SuspendCode::AlreadySuspended:
                    break;
                case appsuspend::SuspendCode::TooYoung:
                    nextRetry = std::min(
                        nextRetry, now + static_cast<ULONGLONG>(
                                                std::max<DWORD>(r.retryAfterMs,
                                                                100)));
                    break;
                case appsuspend::SuspendCode::NoProcesses:
                case appsuspend::SuspendCode::AccessDenied:
                case appsuspend::SuspendCode::VisibleWindow:
                case appsuspend::SuspendCode::Failed:
                    LogSuspendResultThrottled(
                        s, key, L"[挂起] 跳过 %ls：%ls", name, r.detail);
                    break;
            }
        }
    }

    if (nextRetry != UINT64_MAX) {
        ULONGLONG delay = nextRetry > now ? nextRetry - now : 50;
        delay = std::clamp<ULONGLONG>(delay, 50, 1000);
        SetTimer(s.hwnd, kSuspendTimerId, static_cast<UINT>(delay), nullptr);
    }
}

void ToggleSuspend(AppState& s) {
    s.suspendInactive = !s.suspendInactive;
    SaveConfig(s);
    // 开关切换后从头计时：避免关闭前残留的 Alt+Tab 保护期影响下一次开启。
    s.altTabSuppressUntil = 0;
    if (!s.suspendInactive) {
        g_suspender.ResumeAll();
        s.suspendSince.clear();
        s.suspendLogAt.clear();
        Logf(L"[挂起] 后台应用挂起：关闭 → 已恢复全部");
        return;
    }
    Logf(L"[挂起] 后台应用挂起：开启（窗口最小化或无窗口时；焦点离开 "
         L"%llu ms 后暂停全部进程）",
         static_cast<unsigned long long>(kSuspendGraceMs));
    // 开启后不立即切换：Reconcile 会从当前时刻起算宽限期。
    ReconcileAppSuspend(s);
}

// 关闭后清理总开关。与「不暂停此应用」完全独立：后者只影响挂起。
void ToggleResidualCleanup(AppState& s) {
    s.residualCleanup = !s.residualCleanup;
    SaveConfig(s);
    if (!s.residualCleanup) {
        for (auto& kv : s.residualTrackers) {
            if (kv.second.cancel) kv.second.cancel->store(true);
        }
        s.residualTrackers.clear();
        if (s.hwnd) {
            KillTimer(s.hwnd, kResidualTimerId);
            KillTimer(s.hwnd, kResidualStartupTimerId);
        }
        Logf(L"[清理] 关闭后清理：关闭（不会主动结束任何进程）");
        return;
    }
    Logf(L"[清理] 关闭后清理：开启（固定第三方应用；无窗口/无托盘；"
         L"一次性事件驱动，不做轮询重试）");
    SeedResidualStartupSweep(s);
}

// 图标右键菜单「不暂停此应用」：把应用 key 写入/移出豁免集合
// 并持久化。有固定项 key（名称合并条目）时优先记 pinKey —— 与旧版
// SuspendException* 的存法一致，也保证不同运行 key（启动器/主程序）都能
// 命中。勾选时如果该应用正被挂起，立即恢复；取消勾选后交给 Reconcile
// 重新计宽限期。
void ToggleSuspendExclude(AppState& s, const std::wstring& appKey,
                          const std::wstring& pinKey,
                          const std::wstring& displayName) {
    const std::wstring key = appsuspend::NormalizePath(appKey);
    const std::wstring normalizedPin = appsuspend::NormalizePath(pinKey);
    if (key.empty() && normalizedPin.empty()) return;
    const std::wstring storedKey =
        normalizedPin.empty() ? key : normalizedPin;
    const bool excluded = IsSuspendExcluded(s, key, normalizedPin);

    if (excluded) {
        // 关闭豁免：两个 key 都清掉，避免任何一边残留导致开关“关不掉”。
        if (!key.empty()) s.suspendExceptions.erase(key);
        if (!normalizedPin.empty()) s.suspendExceptions.erase(normalizedPin);
        s.suspendSince.erase(key);
        if (!normalizedPin.empty()) s.suspendSince.erase(normalizedPin);
        SaveConfig(s);
        Logf(L"[挂起] 应用级开关：%ls → 恢复自动挂起（%ls）",
             displayName.c_str(), storedKey.c_str());
        ReconcileAppSuspend(s);
        return;
    }

    s.suspendExceptions.insert(storedKey);
    s.suspendSince.erase(key);
    if (!normalizedPin.empty()) s.suspendSince.erase(normalizedPin);
    s.suspendLogAt.erase(key);
    SaveConfig(s);
    if (g_suspender.IsSuspended(key)) {
        std::wstring detail;
        const bool ok = g_suspender.Resume(key, &detail);
        Logf(ok ? L"[挂起] 应用级开关：%ls → 永不挂起，已恢复（%ls）"
                : L"[挂起] 应用级开关：%ls → 永不挂起，恢复失败（%ls）",
             displayName.c_str(), detail.c_str());
    } else {
        Logf(L"[挂起] 应用级开关：%ls → 永不挂起（%ls）",
             displayName.c_str(), storedKey.c_str());
    }
    ReconcileAppSuspend(s);
}

// 在多窗口集合中挑选“主窗口”：面积 + 有标题评分（主窗口最大且带标题），
// 辅助窗（歌词/迷你/弹窗，面积通常 < 400×300）自然落选
HWND PickMainWindow(const std::vector<HWND>& windows) {
    HWND best = nullptr;
    long bestScore = -1;
    for (HWND w : windows) {
        if (!IsWindow(w) || !IsWindowVisible(w) || IsIconic(w) ||
            IsCloaked(w)) {
            continue;
        }
        RECT rc{};
        if (!GetWindowRect(w, &rc)) continue;
        const long area = static_cast<long>(rc.right - rc.left) *
                          static_cast<long>(rc.bottom - rc.top);
        wchar_t title[128] = {};
        GetWindowTextW(w, title, 127);
        const long sc = (title[0] ? 100 : 0) +
                        std::min(area / 10000L, 100L);
        if (sc > bestScore) {
            bestScore = sc;
            best = w;
        }
    }
    return best;
}

// 判断是否是“应用本体”主窗口形态：非工具窗、非托盘消息窗、非幽灵窗，
// 且正常几何 ≥ 400×300。最小化窗口必须用 GetWindowPlacement 的
// rcNormalPosition，因为最小化后 GetWindowRect 只剩 160×26 的任务栏图标矩形，
// 直接按 GetWindowRect 会把多个最小化主窗全部误判成辅助小窗。
bool IsMainShapeWindow(HWND hwnd) {
    if (!IsWindow(hwnd) || IsCloaked(hwnd)) return false;
    if (GetWindow(hwnd, GW_OWNER) != nullptr) return false;  // 阴影/水印等属主窗
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 63);
    if (wcsstr(cls, L"TrayIconMessage") != nullptr) return false;
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((ex & WS_EX_TOOLWINDOW) != 0 && (ex & WS_EX_APPWINDOW) == 0) {
        return false;
    }
    long w = 0;
    long h = 0;
    if (IsIconic(hwnd)) {
        WINDOWPLACEMENT wp{};
        wp.length = sizeof(wp);
        if (!GetWindowPlacement(hwnd, &wp)) return false;
        w = wp.rcNormalPosition.right - wp.rcNormalPosition.left;
        h = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
    } else {
        RECT rc{};
        if (!GetWindowRect(hwnd, &rc)) return false;
        w = rc.right - rc.left;
        h = rc.bottom - rc.top;
    }
    return w > 0 && h > 0 && w * h >= kMainWindowMinArea;
}

// 点击 Dock 图标时把某应用的“整组主窗口”带到最前（target 为焦点窗口）。
//
// 为什么必须整组处理：SetForegroundWindow 只把 target 自己（连同属主链上的
// 阴影/水印窗）提到最前，同进程的其它顶级窗口 Z 序原地不动。钉钉这类
// “主窗 + 图片/文档查看窗”的应用于是出现：点击 Dock 图标后一个窗口升到
// Edge 之上，另一个仍留在 Edge 之下。用户语义（与 macOS Dock 一致）是
// 点击图标 = 该应用的全部窗口一起上前。
//
// 两处顺序都不能颠倒（实测结论，见 probe_insert_below.ps1）：
//   1) 必须先激活 target 再动其它窗口。窗口管理器只允许把窗口抬到
//      “当前前台窗口”之上：Edge 在前台时，Dock 作为后台进程怎么
//      SetWindowPos(HWND_TOP) 都只能排到 Edge 之下（对 target 也无效，
//      这正是旧实现“另一个窗口留在 Edge 下”的直接原因）；而先把 target
//      激活成前台，它的同进程窗口才允许继续往上排。
//   2) 其它窗口必须“插到 target 正下方”而不是 HWND_TOP：实测 HWND_TOP 会
//      把它们顶到前台窗口（target）之上，导致 target 失去最上层视觉位置；
//      以 target 作 hwndInsertAfter 则整组窗口连成一片：target 在最上，
//      其余主窗紧随其下，全部压在原前台应用（Edge 等）之上。
// 逆序插入（windows 按 Z 序上→下收集）以保留应用内部原有的前后次序。
//
// SWP_ASYNCWINDOWPOS：把重排请求投递给目标线程而不是同步等待
// WM_WINDOWPOSCHANGING 处理完 —— 目标应用忙/未响应时不会卡住 Dock 的
// UI 线程（低层鼠标钩子就跑在这个线程上）。SWP_NOACTIVATE 不夺焦点。
void BringAppWindowGroupToFront(const std::vector<HWND>& windows, HWND target) {
    if (!target || !IsWindow(target)) return;

    // 第一步：激活 target（内部已含 ALT 注入，能拿到设置前台的权限）
    ForceForegroundWindow(target);

    // 第二步：其余主窗逐个插到 target 正下方
    const UINT flags =
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS;
    for (auto it = windows.rbegin(); it != windows.rend(); ++it) {
        HWND w = *it;
        if (!w || w == target) continue;
        if (!IsWindow(w) || !IsWindowVisible(w) || IsIconic(w) ||
            IsCloaked(w)) {
            continue;  // 隐藏/最小化/在别的虚拟桌面：抬起无意义
        }
        SetWindowPos(w, target, 0, 0, 0, 0, flags);
    }
}

void LaunchItem(AppState& s, size_t idx) {
    if (idx >= s.items.size()) return;
    DockItem& item = s.items[idx];
    if (s.serviceGuardEnabled && ServiceGuardInstalled()) {
        RequestServiceGuard(s, L"restore", item.key, item.pinKey);
        s.serviceGuardDisabledApps.erase(item.key);
    }
    // 用 ShellExecuteEx 而不是 ShellExecute：拿到目标进程句柄后立刻加入
    // 该应用的 Job 沙箱，保证目标从第一个子进程起（包括落在 %TEMP%、
    // 更新目录里的 helper）都在 Job 里。拿不到句柄（URL/DDE/UWP 等）
    // 时退回原来的行为，后续仍可在挂起时按快照追加。
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    sei.hwnd = s.hwnd;
    sei.lpVerb = L"open";
    sei.lpFile = item.launchPath.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei)) {
        Logf(L"启动失败(%lu)：%ls", GetLastError(),
             item.launchPath.c_str());
        return;
    }
    // 只有真正可挂起的 exe 应用才入 Job：目录/未解析的 .lnk/UWP 的
    // ShellExecuteEx 句柄可能指向 explorer 或别的宿主，绝不能把宿主
    // 追加进应用 Job（Job 关联不可撤销）。
    if (sei.hProcess) {
        if (IsSuspendAppItem(item)) {
            std::wstring jobDetail;
            if (g_suspender.AdoptProcess(item.key, sei.hProcess,
                                         &jobDetail)) {
                Logf(L"[挂起] 启动后加入 Job：%ls（%ls）",
                     item.displayName.c_str(), jobDetail.c_str());
            }
        }
        CloseHandle(sei.hProcess);
    }
    Logf(L"启动请求：%ls → %ls", item.displayName.c_str(),
         item.launchPath.c_str());
    // 启动新应用会抢走前台：让顶栏按"跟随当前前台"规则重读一次，
    // 新应用的窗口成为前台后由前台事件自然接管。
    NotifyTopBarFocus(nullptr);
    s.pendingLaunches.push_back(PendingLaunch{item.key, GetTickCount64()});
    s.needsRedraw = true;
    SetFrameCadence(s, true);  // 空闲已停帧：启动弹跳动画需要帧驱动
}

// 按 exe 镜像路径（归一化小写 key）匹配该应用的全部存活 pid。
// key 若为“UI 宿主应用”（如 steam.exe），其辅助进程（steamwebhelper.exe）
// 的 pid 一并返回 —— 关闭/终止必须覆盖承载真实主窗口的辅助进程，
// 否则杀掉宿主后辅助进程残留、窗口仍挂在屏幕上。
std::vector<DWORD> FindPidsByKey(const std::wstring& key) {
    std::vector<DWORD> pids;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return pids;

    // 一次快照同时收集 pid→镜像路径 与 pid→父pid（宿主归并沿链用）
    struct ProcInfo {
        std::wstring img;
        DWORD parent = 0;
    };
    std::unordered_map<DWORD, ProcInfo> procs;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            ProcInfo info;
            info.parent = pe.th32ParentProcessID;
            HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,
                                      FALSE, pe.th32ProcessID);
            if (proc) {
                wchar_t img[MAX_PATH] = {};
                DWORD sz = MAX_PATH;
                if (QueryFullProcessImageNameW(proc, 0, img, &sz) && sz > 0) {
                    info.img = NormalizePath(img);
                }
                CloseHandle(proc);
            }
            if (!info.img.empty()) procs[pe.th32ProcessID] = std::move(info);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    const std::wstring keyBase = ToLower(PathBasename(key));
    for (const auto& kv : procs) {
        const DWORD pid = kv.first;
        const ProcInfo& info = kv.second;
        if (info.img == key) {
            pids.push_back(pid);
            continue;
        }
        // 辅助进程：基名命中映射 helper 且父链可达宿主 key 才算同应用
        const UiHostMapping* hostMap =
            FindUiHostMapping(ToLower(PathBasename(info.img)));
        if (!hostMap || keyBase != hostMap->appBase) continue;
        DWORD cur = pid;
        for (int depth = 0; depth < 8; ++depth) {
            auto it = procs.find(cur);
            if (it == procs.end() || it->second.parent == 0) break;
            cur = it->second.parent;
            auto pit = procs.find(cur);
            if (pit != procs.end() && pit->second.img == key) {
                pids.push_back(pid);
                break;
            }
        }
    }
    return pids;
}

// 关闭应用：给其全部窗口发 WM_CLOSE 优雅退出，等待约 1.5s；仍存活则按
// 归因结果终止（显式关闭路径：托盘驻留也会被强制退出，见下方第 4 步）。
// 特殊：explorer.exe 是系统 shell（桌面/任务栏/托盘宿主）——“关闭应用”
// 只能关闭其用户意义上的窗口（文件管理器 CabinetWClass），绝不终止进程，
// 否则会把整个资源管理器杀掉（桌面/任务栏全部重建）。
void CloseAppByKey(const std::wstring& key, const std::wstring& pinKey,
                   const std::wstring& displayName,
                   const std::vector<appsuspend::ProcessRef>& jobMembers,
                   const std::vector<std::wstring>& allAppKeys,
                   bool trayMarked) {
    std::vector<DWORD> pids = FindPidsByKey(key);
    if (pids.empty()) {
        Logf(L"关闭 %ls：未在运行", displayName.c_str());
        return;
    }

    const std::wstring baseLower = ToLower(PathBasename(key));
    const bool isShellHost = baseLower == L"explorer.exe";  // 系统 shell 宿主
    const bool isInfra = IsInfraBaseline(baseLower);        // 其余基础设施进程

    // 1. 给进程的“主窗口形态”窗口发 WM_CLOSE（可见或隐藏但几何完整、
    //    面积 ≥ 400×300 —— 多窗口应用的歌词/迷你/弹窗/0×0 消息窗不再被
    //    轰炸；隐藏的大几何主窗仍优雅关闭）；shell 宿主只关文件管理器窗口
    for (DWORD pid : pids) {
        HANDLE tsnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (tsnap == INVALID_HANDLE_VALUE) break;
        THREADENTRY32 te{};
        te.dwSize = sizeof(te);
        const LPARAM onlyFileExplorer = isShellHost ? 1 : 0;
        if (Thread32First(tsnap, &te)) {
            do {
                if (te.th32OwnerProcessID != pid) continue;
                EnumThreadWindows(
                    te.th32ThreadID,
                    [](HWND hwnd, LPARAM lp) -> BOOL {
                        if (lp && !IsFileExplorerWindow(hwnd)) {
                            return TRUE;  // 系统窗口不关（任务栏等）
                        }
                        if (IsCloaked(hwnd)) return TRUE;  // UWP 幽灵窗
                        RECT rc{};
                        if (!GetWindowRect(hwnd, &rc)) return TRUE;
                        const long area =
                            static_cast<long>(rc.right - rc.left) *
                            static_cast<long>(rc.bottom - rc.top);
                        if (area < kMainWindowMinArea) {
                            return TRUE;  // 辅助窗（歌词/迷你/弹窗/消息窗）
                        }
                        PostMessageW(hwnd, WM_CLOSE, 0, 0);
                        return TRUE;
                    },
                    onlyFileExplorer);
            } while (Thread32Next(tsnap, &te));
        }
        CloseHandle(tsnap);
    }
    Logf(L"关闭 %ls（已发 WM_CLOSE，等待退出…）", displayName.c_str());

    if (isShellHost || isInfra) {
        // 系统进程绝不等待退出、绝不强杀：窗口已发关闭（文件管理器会自行
        // 关闭），进程（explorer）必须继续驻留
        Logf(L"关闭 %ls：系统进程，不终止（仅关闭文件管理器窗口）",
             displayName.c_str());
        return;
    }

    // 2+3+4. 后台等待退出，超时后走统一的残留清理器（一次完成，不轮询重试），
    //    被托盘边界挡下且进程仍存活时再强制退出一次。
    //    同步等待会让中键后的 Dock 冻结约 1.5s（窗口不重绘、不响应鼠标），
    //    所以放到后台线程。
    std::thread(
        [key, pinKey, displayName, jobMembers, allAppKeys, trayMarked]() {
            // 2. 有界等待优雅退出（最多 1.5s）。注意不能因为同 exe 已
            //    退出就提前 return：主进程退出后不同 exe 的 helper 仍可能
            //    在跑，必须继续走归因清理。
            for (int i = 0; i < 15; ++i) Sleep(100);
            // 3. 统一清理：同 exe + Job 成员 + 跨目录 helper + 服务后代；
            //    有托盘/窗口时清理器会放弃，保留托盘驻留。
            appcleanup::CleanupRequest request;
            request.appKey = key;
            request.pinKey = pinKey;
            request.displayName = displayName;
            request.jobMembers = jobMembers;
            request.allAppKeys = allAppKeys;
            request.trayMarked = trayMarked;
            appcleanup::CleanupOptions options;
            options.stopServices = true;
            options.minProcessAgeMs = 3000;
            const appcleanup::CleanupResult result =
                appcleanup::CleanupOnce(request, options, ResidualTrayProbe);
            Logf(L"关闭 %ls：清理结果=%d 匹配=%zu 终止=%zu 拒绝=%zu "
                 L"服务停=%zu 服务拒=%zu %ls",
                 displayName.c_str(), static_cast<int>(result.verdict),
                 result.matched, result.terminated, result.denied,
                 result.servicesStopped, result.servicesDenied,
                 result.detail.c_str());

            // 4. 关闭超时强制退出：WM_CLOSE 已经给了应用 1.5s。用户点的是
            //    「关闭应用」，语义就是退出——不管它以托盘驻留、还是仍开着一张
            //    正在使用的窗口（含"确认退出"对话框）赖着不退。这里再执行一次
            //    强制清理：跳过托盘边界（空 TrayProbe）并跳过窗口边界
            //    （ignoreUserWindows），把该应用的可归因进程一次性终止。
            //    注意：这是「显式关闭」路径专属；自动残骸清理（5s 宽限、启动
            //    sweep）仍严格保留窗口/托盘硬边界。
            const bool timedOut =
                result.verdict == appcleanup::CleanupVerdict::AbortedTray ||
                result.verdict == appcleanup::CleanupVerdict::AbortedOpenWindow ||
                result.verdict == appcleanup::CleanupVerdict::AbortedLaunching;
            if (timedOut && !FindPidsByKey(key).empty()) {
                const wchar_t* why =
                    result.verdict == appcleanup::CleanupVerdict::AbortedTray
                        ? L"托盘驻留"
                        : (result.verdict ==
                                   appcleanup::CleanupVerdict::AbortedOpenWindow
                               ? L"仍有窗口"
                               : L"启动中");
                appcleanup::CleanupOptions forcedOptions = options;
                forcedOptions.minProcessAgeMs = 0;  // 超时后不再按启动年龄延后
                forcedOptions.ignoreUserWindows = true;  // 强杀正在使用的窗口
                const appcleanup::CleanupResult forced =
                    appcleanup::CleanupOnce(request, forcedOptions, {});
                Logf(L"关闭 %ls：超时未退出（%ls），强制退出（结果=%d "
                     L"匹配=%zu 终止=%zu 拒绝=%zu 服务停=%zu 服务拒=%zu）%ls",
                     displayName.c_str(), why,
                     static_cast<int>(forced.verdict), forced.matched,
                     forced.terminated, forced.denied,
                     forced.servicesStopped, forced.servicesDenied,
                     forced.detail.c_str());
            }
        })
        .detach();
}

// 中键关闭入口：先标记“关闭中”并立即重绘（运行圆点立刻消失），
// 再执行实际关闭；窗口内与低层钩子共用同一路径，行为一致。
// 非常驻（未固定）图标本来就是临时运行项，关闭后不等窗口销毁/进程退出
// 的下一次刷新，直接从 Dock 移除并立即重排重绘。
void RequestCloseByIndex(AppState& s, size_t idx) {
    if (idx >= s.items.size()) return;
    DockItem& item = s.items[idx];
    const std::wstring key = item.key;
    const std::wstring pinKey = item.pinKey;
    const std::wstring displayName = item.displayName;
    const bool pinned = item.pinned;
    const bool trayMarked = item.trayMarked;
    std::vector<appsuspend::ProcessRef> jobMembers =
        g_suspender.JobMemberRefs(key);
    std::vector<std::wstring> allAppKeys;
    allAppKeys.reserve(s.items.size());
    for (const DockItem& it : s.items) allAppKeys.push_back(it.key);

    // 应用被用户显式关闭：取消排队中的清理，避免与本次关闭路径并发。
    // 关闭路径自己会执行一次 CleanupOnce；标记 done 防止 RefreshItems
    // 在看到同一迁移时再排一次。
    CancelResidualForApp(s, key);
    {
        ResidualTracker& t = s.residualTrackers[key];
        t.done = true;
        t.waiting = false;
        t.running = false;
    }

    // 被挂起的进程不会处理 WM_CLOSE；先恢复再走优雅关闭，失败也没关系，
    // 后面的超时 TerminateProcess 对内核对过创建时间，仍能安全终止。
    EnsureAppResumedForInteraction(s, key);

    // 关闭期间（WM_CLOSE + 1.5s 等待 + 必要时强制退出）不再允许挂起：
    // 重新冻结会让应用收不到/处理不了 WM_CLOSE，也会冻住“确认退出”对话框。
    s.closingSince[key] = GetTickCount64();

    if (!pinned) {
        // 先移除临时图标，再发送关闭请求：UI 立刻收拢，不阻塞在窗口枚举上。
        // 所有非固定项（包括托盘驻留）都插入 closingKeys 进行“关闭中”抑制：
        // 即使应用关闭很慢、窗口或托盘进程还未退出，下一次刷新也不能把
        // 图标重新加回；否则会出现“短暂消失又出现，直到真正关闭才消失”。
        s.closingKeys.insert(key);
        Logf(L"关闭并移除临时图标：%ls", displayName.c_str());
        s.items.erase(s.items.begin() + static_cast<long>(idx));
        if (s.hoverIndex != static_cast<size_t>(-1)) {
            if (s.hoverIndex > idx) {
                --s.hoverIndex;
            } else if (s.hoverIndex == idx) {
                s.hoverIndex = static_cast<size_t>(-1);
            }
        }
        EnsureWindowSize(s);
        s.needsRedraw = true;
        UpdateLayoutOneFrame(s);
        DrawAndPresent(s);
    } else {
        s.closingKeys.insert(key);
        s.needsRedraw = true;
        DrawAndPresent(s);
    }

    CloseAppByKey(key, pinKey, displayName, jobMembers, allAppKeys,
                  trayMarked);
}

// ============ 托盘图标触发（Win11 XAML 托盘）============
// 参考桌面 TrayList 项目重构：Win11 任务栏托盘图标是 XAML 元素（无 HWND、
// 无 ToolbarWindow32），但 UIA 树暴露其元素且支持 Invoke /
// LegacyIAccessible.DoDefaultAction / 坐标点击 —— 等价于点击托盘图标，让应用
// 自己恢复主窗口。这是"仅托盘驻留"应用（微信主窗被销毁等场景）唯一可靠的
// 打开方式。
//
// 与旧实现的关键差异：
//   1. 不再只按 ClassName 含 "SystemTray." 过滤，而是沿用 TrayList 的
//      Windows.UI.Composition.DesktopWindowContentBridge / TrayNotifyWnd
//      全量 UIA 枚举（Button/ListItem/Image），避免 XAML 类名变化导致找不到。
//   2. 优先用 RuntimeId 精确定位后 UIA Invoke，失败再用图标包围盒中心
//      SendInput 坐标点击（TrayList click.cpp 同款）。
//   3. 覆盖溢出区（隐藏托盘）图标，OpenOverflow 后按显示名匹配点击。
//   4. 根据实测，TrayList 在任务栏被 Dock 隐藏时仍能正常打开托盘图标；
//      因此不再临时 ShowTaskbar，避免任务栏闪烁和触发期间工作区来回切换。
//
// 为什么必须走这条路（而不是 ShowWindow 强显）：
// 微信 4.0（Weixin.exe，Qt 5.15 自绘无边框）主窗口的输入管线只有在应用
// 自身 show()/activateWindow() 时才会挂载。外部 ShowWindow 只翻转
// WS_VISIBLE 位：窗口渲染正常（消息还在刷新、未读角标还在跳），但点击 /
// 键盘全部无响应 —— “看得见点不动”的影子窗口，且微信随后还会检测到
// 外部篡改而销毁重建窗口。唯一可靠的恢复入口就是它自己的托盘图标处理器。

// 前置声明：TrayIconMatchesApp 等辅助函数会使用（定义在下方）。
bool TrayElementNameMatches(const std::wstring& hint,
                            const std::wstring& name);

namespace {
using Microsoft::WRL::ComPtr;

constexpr wchar_t kShellTrayWndCls[] = L"Shell_TrayWnd";
constexpr wchar_t kTrayNotifyWndCls[] = L"TrayNotifyWnd";
constexpr wchar_t kDesktopContentBridgeCls[] =
    L"Windows.UI.Composition.DesktopWindowContentBridge";
constexpr wchar_t kOverflowXamlIslandCls[] =
    L"TopLevelWindowForOverflowXamlIsland";
constexpr wchar_t kNotifyIconOverflowCls[] = L"NotifyIconOverflowWindow";
constexpr wchar_t kToolbarWindow32Cls[] = L"ToolbarWindow32";
constexpr wchar_t kSysPagerCls[] = L"SysPager";

struct DockTrayIconInfo {
    int index = 0;
    std::wstring name;
    std::wstring tooltip;
    std::wstring processName;
    std::wstring executablePath;
    DWORD processId = 0;
    std::wstring automationId;
    std::wstring runtimeId;
    RECT bounds{};
    bool hasValidBounds = false;

    std::wstring DisplayName() const {
        if (!tooltip.empty()) return tooltip;
        if (!name.empty()) return name;
        if (!processName.empty()) return processName;
        return L"未知图标 #" + std::to_wstring(index + 1);
    }
};

// 递归收集托盘区域的 XAML DesktopWindowContentBridge 桥窗口。
// 这些桥窗口是 Win11 XAML 化托盘的 UIA 宿主，TrayList 正是从这里枚举。
// 前置声明：下面的溢出弹窗可用性判断会用到（定义在本段之后）。
std::vector<ComPtr<IUIAutomationElement>> UiaFindAll(
    IUIAutomation* uia, ComPtr<IUIAutomationElement>& root, TreeScope scope);

void FindBridgeWindowsRecursive(HWND parent, std::vector<HWND>& out) {
    if (!parent) return;
    HWND child = nullptr;
    while (true) {
        child = FindWindowExW(parent, child, nullptr, nullptr);
        if (!child) break;
        wchar_t cls[256] = {};
        GetClassNameW(child, cls, 255);
        if (_wcsicmp(cls, kDesktopContentBridgeCls) == 0) {
            out.push_back(child);
        }
        FindBridgeWindowsRecursive(child, out);
    }
}

std::vector<HWND> CollectTrayBridgeWindows() {
    std::vector<HWND> bridges;
    HWND hTray = FindWindowW(kShellTrayWndCls, nullptr);
    if (hTray) FindBridgeWindowsRecursive(hTray, bridges);
    HWND hNotify = hTray ? FindWindowExW(hTray, nullptr, kTrayNotifyWndCls,
                                         nullptr)
                         : nullptr;
    if (hNotify) FindBridgeWindowsRecursive(hNotify, bridges);
    std::sort(bridges.begin(), bridges.end());
    bridges.erase(std::unique(bridges.begin(), bridges.end()), bridges.end());
    return bridges;
}

// 溢出弹窗宿主下的 XAML 内容桥：原实现只认 FindWindowExW 的**直接子窗口**，
// 一旦 shell 把桥嵌到下一层（不同 Win11 版本/装配阶段会变）就整段枚举落空，
// 且失败路径没有日志，表现成「点了没反应、日志也没有」。这里改成递归查找。
HWND FindContentBridgeRecursive(HWND parent) {
    if (!parent) return nullptr;
    HWND child = nullptr;
    while (true) {
        child = FindWindowExW(parent, child, nullptr, nullptr);
        if (!child) break;
        wchar_t cls[256] = {};
        GetClassNameW(child, cls, 255);
        if (_wcsicmp(cls, kDesktopContentBridgeCls) == 0) return child;
        if (HWND deeper = FindContentBridgeRecursive(child)) return deeper;
    }
    return nullptr;
}

// 溢出弹窗是否真的「开着且装着图标列表」。
// 注意：不能只看 TopLevelWindowForOverflowXamlIsland 是否存在 —— 任务栏的其它
// XAML 浮出层（音量/网络快捷设置等）用的就是同一个 island 宿主窗口，窗口在但
// 内容不是溢出列表。旧实现据此提前 return true，于是枚举不到任何图标、静默失败。
bool OverflowFlyoutUsable(IUIAutomation* uia, HWND* outIsland = nullptr) {
    HWND hOuter = FindWindowW(kOverflowXamlIslandCls, nullptr);
    if (outIsland) *outIsland = hOuter;
    if (!hOuter || !IsWindowVisible(hOuter)) return false;
    HWND inner = FindContentBridgeRecursive(hOuter);
    if (!inner) return false;
    if (!uia) return false;
    ComPtr<IUIAutomationElement> root;
    IUIAutomationElement* rawRoot = nullptr;
    if (FAILED(uia->ElementFromHandle(inner, &rawRoot)) || !rawRoot) return false;
    root.Attach(rawRoot);
    return !UiaFindAll(uia, root, TreeScope_Children).empty();
}

// 临时把任务栏显示出来（幂等：同一轮触发内只显示一次）。
// 见 g_taskbarShowUntil 注释：不显示任务栏，溢出弹窗装配不出来。
void BeginTrayTaskbarShow() {
    const ULONGLONG now = GetTickCount64();
    if (now < g_taskbarShowUntil.load(std::memory_order_relaxed)) return;
    g_taskbarShowUntil.store(now + kTrayTaskbarShowMs,
                             std::memory_order_relaxed);
    HWND tray = FindWindowW(kShellTrayWndCls, nullptr);
    if (tray) ShowWindowAsync(tray, SW_SHOWNOACTIVATE);
    for (HWND sec = FindWindowExW(nullptr, nullptr, L"Shell_SecondaryTrayWnd",
                                  nullptr);
         sec; sec = FindWindowExW(nullptr, sec, L"Shell_SecondaryTrayWnd",
                                  nullptr)) {
        ShowWindowAsync(sec, SW_SHOWNOACTIVATE);
    }
}

// 一轮托盘触发结束：关掉溢出弹窗、还回「任务栏隐藏」，交主线程自愈工作区。
void EndTrayTaskbarShow() {
    g_taskbarShowUntil.store(0, std::memory_order_relaxed);
    HWND hOuter = FindWindowW(kOverflowXamlIslandCls, nullptr);
    if (hOuter && IsWindowVisible(hOuter)) {
        ShowWindowAsync(hOuter, SW_HIDE);
    }
    HWND tray = FindWindowW(kShellTrayWndCls, nullptr);
    if (tray && IsWindowVisible(tray)) ShowWindowAsync(tray, SW_HIDE);
    for (HWND sec = FindWindowExW(nullptr, nullptr, L"Shell_SecondaryTrayWnd",
                                  nullptr);
         sec; sec = FindWindowExW(nullptr, sec, L"Shell_SecondaryTrayWnd",
                                  nullptr)) {
        if (IsWindowVisible(sec)) ShowWindowAsync(sec, SW_HIDE);
    }
}

std::wstring UiaElementName(ComPtr<IUIAutomationElement>& el) {
    BSTR b = nullptr;
    std::wstring out;
    if (SUCCEEDED(el->get_CurrentName(&b)) && b) {
        out = b;
        SysFreeString(b);
    }
    return out;
}

std::wstring UiaElementAutomationId(ComPtr<IUIAutomationElement>& el) {
    BSTR b = nullptr;
    std::wstring out;
    if (SUCCEEDED(el->get_CurrentAutomationId(&b)) && b) {
        out = b;
        SysFreeString(b);
    }
    return out;
}

std::wstring UiaElementRuntimeId(ComPtr<IUIAutomationElement>& el) {
    SAFEARRAY* psa = nullptr;
    if (FAILED(el->GetRuntimeId(&psa)) || !psa) return L"";
    std::wstring out;
    int* data = nullptr;
    LONG lb = 0, ub = 0;
    SafeArrayGetLBound(psa, 1, &lb);
    SafeArrayGetUBound(psa, 1, &ub);
    if (SUCCEEDED(SafeArrayAccessData(psa,
                                      reinterpret_cast<void**>(&data)))) {
        for (LONG i = lb; i <= ub; ++i) {
            if (!out.empty()) out += L",";
            out += std::to_wstring(data[i]);
        }
        SafeArrayUnaccessData(psa);
    }
    SafeArrayDestroy(psa);
    return out;
}

bool UiaElementBounds(ComPtr<IUIAutomationElement>& el, RECT& rc) {
    rc = {};
    if (FAILED(el->get_CurrentBoundingRectangle(&rc))) return false;
    return rc.right - rc.left > 0 && rc.bottom - rc.top > 0;
}

int UiaElementControlType(ComPtr<IUIAutomationElement>& el) {
    CONTROLTYPEID t = 0;
    el->get_CurrentControlType(&t);
    return static_cast<int>(t);
}

DWORD UiaElementProcessId(ComPtr<IUIAutomationElement>& el) {
    int pid = 0;
    el->get_CurrentProcessId(&pid);
    return static_cast<DWORD>(pid);
}

std::wstring UiaLegacyDescription(ComPtr<IUIAutomationElement>& el) {
    IUnknown* raw = nullptr;
    if (FAILED(el->GetCurrentPattern(UIA_LegacyIAccessiblePatternId,
                                     &raw)) ||
        !raw) {
        return L"";
    }
    ComPtr<IUnknown> unk;
    unk.Attach(raw);
    ComPtr<IUIAutomationLegacyIAccessiblePattern> p;
    if (FAILED(unk.As(&p)) || !p) return L"";

    BSTR b = nullptr;
    if (SUCCEEDED(p->get_CurrentDescription(&b)) && b) {
        std::wstring out(b);
        SysFreeString(b);
        if (!out.empty()) return out;
    }
    b = nullptr;
    if (SUCCEEDED(p->get_CurrentName(&b)) && b) {
        std::wstring out(b);
        SysFreeString(b);
        return out;
    }
    return L"";
}

std::vector<ComPtr<IUIAutomationElement>> UiaFindAll(
    IUIAutomation* uia, ComPtr<IUIAutomationElement>& root, TreeScope scope) {
    std::vector<ComPtr<IUIAutomationElement>> out;
    if (!uia || !root) return out;
    IUIAutomationCondition* rawCond = nullptr;
    if (FAILED(uia->CreateTrueCondition(&rawCond)) || !rawCond) return out;
    ComPtr<IUIAutomationCondition> cond;
    cond.Attach(rawCond);
    IUIAutomationElementArray* rawArr = nullptr;
    if (FAILED(root->FindAll(scope, cond.Get(), &rawArr)) || !rawArr) {
        return out;
    }
    ComPtr<IUIAutomationElementArray> arr;
    arr.Attach(rawArr);
    int n = 0;
    arr->get_Length(&n);
    for (int i = 0; i < n; ++i) {
        IUIAutomationElement* rawEl = nullptr;
        if (SUCCEEDED(arr->GetElement(i, &rawEl)) && rawEl) {
            ComPtr<IUIAutomationElement> e;
            e.Attach(rawEl);
            out.push_back(e);
        }
    }
    return out;
}

bool InvokeTrayElement(ComPtr<IUIAutomationElement>& el) {
    // 左键点击语义：InvokePattern 优先，失败退 LegacyIAccessible.DoDefaultAction。
    IUnknown* rawInv = nullptr;
    if (SUCCEEDED(el->GetCurrentPattern(UIA_InvokePatternId, &rawInv)) &&
        rawInv) {
        ComPtr<IUnknown> unk;
        unk.Attach(rawInv);
        ComPtr<IUIAutomationInvokePattern> p;
        if (SUCCEEDED(unk.As(&p)) && p && SUCCEEDED(p->Invoke())) {
            return true;
        }
    }
    IUnknown* rawLeg = nullptr;
    if (SUCCEEDED(el->GetCurrentPattern(UIA_LegacyIAccessiblePatternId,
                                        &rawLeg)) &&
        rawLeg) {
        ComPtr<IUnknown> unk;
        unk.Attach(rawLeg);
        ComPtr<IUIAutomationLegacyIAccessiblePattern> p;
        if (SUCCEEDED(unk.As(&p)) && p && SUCCEEDED(p->DoDefaultAction())) {
            return true;
        }
    }
    return false;
}

// TrayList click.cpp 同款：绝对坐标 + 虚拟桌面映射的 SendInput 点击。
bool SendTrayClickAt(int screenX, int screenY) {
    int vscreenW = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vscreenH = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    int vscreenL = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vscreenT = GetSystemMetrics(SM_YVIRTUALSCREEN);
    if (vscreenW <= 0) vscreenW = GetSystemMetrics(SM_CXSCREEN);
    if (vscreenH <= 0) vscreenH = GetSystemMetrics(SM_CYSCREEN);

    int absX = static_cast<int>(
        (static_cast<LONG_PTR>(screenX - vscreenL) * 65536L) / vscreenW);
    int absY = static_cast<int>(
        (static_cast<LONG_PTR>(screenY - vscreenT) * 65536L) / vscreenH);
    const DWORD absFlag =
        MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    INPUT inputs[2]{};
    inputs[0].type = INPUT_MOUSE;
    inputs[0].mi.dx = absX;
    inputs[0].mi.dy = absY;
    inputs[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN | absFlag;
    inputs[1].type = INPUT_MOUSE;
    inputs[1].mi.dx = absX;
    inputs[1].mi.dy = absY;
    inputs[1].mi.dwFlags = MOUSEEVENTF_LEFTUP | absFlag;
    UINT sent = SendInput(2, inputs, sizeof(INPUT));
    return sent == 2;
}

// 按 RuntimeId 在桥窗口树中重新定位并触发（防止枚举时保存的元素句柄失效）。
bool ClickTrayByRuntimeId(IUIAutomation* uia, const std::wstring& runtimeId) {
    if (!uia || runtimeId.empty()) return false;
    auto bridges = CollectTrayBridgeWindows();
    for (HWND hb : bridges) {
        ComPtr<IUIAutomationElement> root;
        IUIAutomationElement* rawRoot = nullptr;
        if (FAILED(uia->ElementFromHandle(hb, &rawRoot)) || !rawRoot) continue;
        root.Attach(rawRoot);
        auto desc = UiaFindAll(uia, root, TreeScope_Descendants);
        for (auto& child : desc) {
            if (UiaElementRuntimeId(child) == runtimeId) {
                if (InvokeTrayElement(child)) return true;
            }
        }
    }
    // 桥窗口不足时回退：直接遍历 TrayNotifyWnd / Shell_TrayWnd 的 UIA 子树。
    HWND hTray = FindWindowW(kShellTrayWndCls, nullptr);
    HWND hNotify = hTray ? FindWindowExW(hTray, nullptr, kTrayNotifyWndCls,
                                         nullptr)
                         : nullptr;
    HWND roots[] = {hTray, hNotify};
    for (HWND h : roots) {
        if (!h) continue;
        ComPtr<IUIAutomationElement> root;
        IUIAutomationElement* rawRoot = nullptr;
        if (FAILED(uia->ElementFromHandle(h, &rawRoot)) || !rawRoot) continue;
        root.Attach(rawRoot);
        auto desc = UiaFindAll(uia, root, TreeScope_Descendants);
        for (auto& child : desc) {
            if (UiaElementRuntimeId(child) == runtimeId) {
                if (InvokeTrayElement(child)) return true;
            }
        }
    }
    return false;
}

bool ExtractTrayIconInfo(IUIAutomation* uia,
                         ComPtr<IUIAutomationElement>& el, int index,
                         DockTrayIconInfo& out) {
    if (!uia || !el) return false;
    out = DockTrayIconInfo{};
    out.index = index;
    out.name = UiaElementName(el);
    out.automationId = UiaElementAutomationId(el);
    out.runtimeId = UiaElementRuntimeId(el);
    std::wstring desc = UiaLegacyDescription(el);
    if (!desc.empty()) {
        out.tooltip = desc;
    } else {
        out.tooltip = out.name;
    }
    RECT rc{};
    if (UiaElementBounds(el, rc)) {
        out.bounds = rc;
        out.hasValidBounds = true;
    }
    out.processId = UiaElementProcessId(el);
    if (out.processId != 0) {
        out.executablePath = ImagePathOfPid(out.processId);
        if (!out.executablePath.empty()) {
            out.processName = PathBasename(out.executablePath);
        }
    }
    return true;
}

bool ContainsCaseInsensitive(const std::wstring& hay,
                             const std::wstring& needle) {
    if (needle.empty()) return true;
    const std::wstring h = ToLower(hay);
    const std::wstring n = ToLower(needle);
    return h.find(n) != std::wstring::npos;
}

// 托盘图标元素匹配：进程信息 → exe 路径 → 显示名/工具提示，逐级兜底。
bool TrayIconMatchesApp(const DockTrayIconInfo& icon,
                        const std::wstring& nameHint,
                        const std::wstring& appKey,
                        const std::vector<DWORD>& pids) {
    if (icon.processId != 0 && !pids.empty()) {
        for (DWORD p : pids) {
            if (icon.processId == p) return true;
        }
    }

    const std::wstring keyNorm = NormalizePath(appKey);
    const std::wstring keyBase = ToLower(PathBasename(appKey));
    const std::wstring keyBaseNoExt = ToLower(StripExtension(keyBase));

    if (!icon.executablePath.empty()) {
        const std::wstring iconNorm = NormalizePath(icon.executablePath);
        if (iconNorm == keyNorm) return true;
        const std::wstring iconBase =
            ToLower(PathBasename(icon.executablePath));
        const std::wstring iconBaseNoExt =
            ToLower(StripExtension(iconBase));
        if (keyBase == iconBase || keyBaseNoExt == iconBaseNoExt) return true;
    }
    if (!icon.processName.empty()) {
        const std::wstring pn = ToLower(icon.processName);
        const std::wstring pnNoExt = ToLower(StripExtension(pn));
        if (keyBase == pn || keyBaseNoExt == pn ||
            keyBase == pn + L".exe" || keyBaseNoExt == pnNoExt) {
            return true;
        }
    }

    if (!nameHint.empty()) {
        if (TrayElementNameMatches(nameHint, icon.name) ||
            TrayElementNameMatches(nameHint, icon.tooltip) ||
            TrayElementNameMatches(nameHint, icon.DisplayName())) {
            return true;
        }
        // 有些托盘图标的 Name/Tooltip 是英文进程名，Dock 条目显示中文名，
        // 用 exe 基名再碰一次（微信/钉钉等常见场景已由 TrayElementNameMatches 覆盖）。
        if (!keyBaseNoExt.empty() &&
            (TrayElementNameMatches(keyBaseNoExt, icon.name) ||
             TrayElementNameMatches(keyBaseNoExt, icon.tooltip) ||
             TrayElementNameMatches(keyBaseNoExt, icon.DisplayName()))) {
            return true;
        }
        if (ContainsCaseInsensitive(icon.DisplayName(), nameHint)) return true;
    }

    // 兜底：注册表里该 exe 的托盘 Tooltip（应用自己设的名字，与 Dock 条目名
    // 常常完全不同 —— hotspot 条目名是 FileDescription、Tooltip 是
    // "hotspot — 左键显示 · 右键菜单"）。见 RegisteredTrayTooltipForExe。
    const std::wstring regTip = RegisteredTrayTooltipForExe(appKey);
    if (!regTip.empty()) {
        if (TrayElementNameMatches(regTip, icon.name) ||
            TrayElementNameMatches(regTip, icon.tooltip) ||
            TrayElementNameMatches(regTip, icon.DisplayName())) {
            return true;
        }
    }
    return false;
}

// 可见区枚举 + 点击：遍历桥窗口（不足时直接 TrayNotifyWnd），
// 过滤 Button/ListItem/Image，命中后用 RuntimeId / 坐标点击。
bool ClickTrayInVisible(IUIAutomation* uia, const std::wstring& nameHint,
                        const std::wstring& appKey,
                        const std::vector<DWORD>& pids) {
    if (!uia) return false;
    HWND hTray = FindWindowW(kShellTrayWndCls, nullptr);
    if (!hTray) return false;
    HWND hNotify =
        FindWindowExW(hTray, nullptr, kTrayNotifyWndCls, nullptr);
    if (!hNotify) return false;

    RECT trayArea{};
    GetWindowRect(hNotify, &trayArea);
    auto bridges = CollectTrayBridgeWindows();
    std::unordered_set<std::wstring> seen;
    int index = 0;

    auto tryRoot = [&](ComPtr<IUIAutomationElement>& root) {
        auto desc = UiaFindAll(uia, root, TreeScope_Descendants);
        for (auto& child : desc) {
            const int ct = UiaElementControlType(child);
            if (ct != UIA_ButtonControlTypeId &&
                ct != UIA_ListItemControlTypeId &&
                ct != UIA_ImageControlTypeId) {
                continue;
            }
            RECT br{};
            const bool hasValid = UiaElementBounds(child, br);
            if (hasValid) {
                const bool inH = br.left >= trayArea.left - 8 &&
                                 br.right <= trayArea.right + 8;
                const bool inV = br.top >= trayArea.top - 8 &&
                                 br.bottom <= trayArea.bottom + 8;
                if (!inH || !inV) continue;
            }
            DockTrayIconInfo info;
            if (!ExtractTrayIconInfo(uia, child, index, info)) continue;

            const std::wstring display = info.DisplayName();
            // 跳过溢出展开按钮（左侧 ^ / “隐藏”等）
            bool overflowToggle =
                (hasValid && br.left < trayArea.left) ||
                ContainsCaseInsensitive(info.name, L"隐藏") ||
                ContainsCaseInsensitive(info.name, L"hidden") ||
                ContainsCaseInsensitive(info.automationId, L"overflow");
            if (overflowToggle) continue;
            if (info.name.empty() && info.automationId.empty()) continue;

            const std::wstring dedupKey = !info.runtimeId.empty()
                                              ? info.runtimeId
                                              : display;
            if (!seen.insert(dedupKey).second) continue;
            ++index;

            if (!TrayIconMatchesApp(info, nameHint, appKey, pids)) continue;

            // 优先 RuntimeId 精确定位触发（TrayList 同款），失败坐标点击。
            if (!info.runtimeId.empty() &&
                ClickTrayByRuntimeId(uia, info.runtimeId)) {
                return true;
            }
            if (info.hasValidBounds &&
                info.bounds.right > info.bounds.left &&
                info.bounds.bottom > info.bounds.top) {
                const int cx = (info.bounds.left + info.bounds.right) / 2;
                const int cy = (info.bounds.top + info.bounds.bottom) / 2;
                if (SendTrayClickAt(cx, cy)) return true;
            }
        }
        return false;
    };

    for (HWND hb : bridges) {
        ComPtr<IUIAutomationElement> root;
        IUIAutomationElement* rawRoot = nullptr;
        if (FAILED(uia->ElementFromHandle(hb, &rawRoot)) || !rawRoot) continue;
        root.Attach(rawRoot);
        if (tryRoot(root)) return true;
    }

    // 桥窗口不足时，直接遍历 TrayNotifyWnd 子树。
    if (bridges.empty()) {
        ComPtr<IUIAutomationElement> notifyRoot;
        IUIAutomationElement* rawRoot = nullptr;
        if (SUCCEEDED(uia->ElementFromHandle(hNotify, &rawRoot)) && rawRoot) {
            notifyRoot.Attach(rawRoot);
            if (tryRoot(notifyRoot)) return true;
        }
        ComPtr<IUIAutomationElement> trayRoot;
        rawRoot = nullptr;
        if (SUCCEEDED(uia->ElementFromHandle(hTray, &rawRoot)) && rawRoot) {
            trayRoot.Attach(rawRoot);
            if (tryRoot(trayRoot)) return true;
        }
    }
    return false;
}

// 溢出窗（「隐藏的图标」弹窗）没有真正打开时把它打开。
//
// 点一次「显示隐藏的图标」，等溢出弹窗真的出现（不改任务栏可见性）。
// 返回 true 表示弹窗已可见且装着图标列表。
//
// 实测（本机 Win11 24H2）：任务栏被 Dock SW_HIDE 时，对「显示隐藏的图标」按钮
// UIA Invoke 同样有效 —— 弹窗 Island 窗口会在 ~300ms 内可见（任务栏保持隐藏），
// 其内容桥的图标子项也能枚举/Invoke。所以这里**不需要**先把任务栏显示出来。
bool TryOpenOverflowFlyout(IUIAutomation* uia, HWND hTray) {
    if (OverflowFlyoutUsable(uia)) return true;
    for (int attempt = 0; attempt < 2; ++attempt) {
        // 每轮都重新找桥窗口：任务栏 XAML 可能刚被 shell 重建/卸载
        std::vector<HWND> roots;
        if (HWND hBridge = FindContentBridgeRecursive(hTray)) {
            roots.push_back(hBridge);  // 任务栏隐藏时往往只有这棵树有内容
        }
        roots.push_back(hTray);
        for (HWND hRoot : roots) {
            ComPtr<IUIAutomationElement> root;
            IUIAutomationElement* rawRoot = nullptr;
            if (FAILED(uia->ElementFromHandle(hRoot, &rawRoot)) || !rawRoot) {
                continue;
            }
            root.Attach(rawRoot);
            for (auto& el : UiaFindAll(uia, root, TreeScope_Descendants)) {
                // 必须限定 Button：同名「显示隐藏的图标」还有一个 ToolTip 元素，
                // 它的矩形是按钮上方的气泡，对它 Invoke 什么都不会发生。
                if (UiaElementControlType(el) != UIA_ButtonControlTypeId) {
                    continue;
                }
                const std::wstring name = UiaElementName(el);
                if (name.empty()) continue;
                if (name.find(L"隐藏的图标") == std::wstring::npos &&
                    !ContainsCaseInsensitive(name, L"hidden icon")) {
                    continue;
                }
                // 1) UIA Invoke（TrayList 首选）；
                // 2) 400ms 没反应再按 TrayList click.cpp 坐标点击兜底
                //    （任务栏可见时才有意义；隐藏时坐标上是别的东西）。
                InvokeTrayElement(el);
                for (int i = 0; i < 8; ++i) {
                    Sleep(50);
                    if (OverflowFlyoutUsable(uia)) return true;
                }
                RECT rc{};
                if (UiaElementBounds(el, rc)) {
                    SendTrayClickAt((rc.left + rc.right) / 2,
                                    (rc.top + rc.bottom) / 2);
                    for (int i = 0; i < 20; ++i) {  // ≤1s
                        Sleep(50);
                        if (OverflowFlyoutUsable(uia)) return true;
                    }
                }
            }
        }
        Sleep(150);
    }
    return false;
}

// 溢出弹窗（「隐藏的图标」）没有真正打开时把它打开。
//
// 这是「点 Dock 图标打不开托盘驻留应用」的现场之一：
// 没被“提升”到可见区（NotifyIconSettings 里 IsPromoted 为空）的第三方托盘图标
// 只存在于这个 XAML 浮出层里，而它的唯一入口就是任务栏上的「显示隐藏的图标」
// 按钮。判定标准必须是「窗口可见 + 内容桥里有图标子项」（OverflowFlyoutUsable）：
// TopLevelWindowForOverflowXamlIsland 是任务栏 XAML 浮出层的**共用宿主**
// （音量/网络快捷设置也用它），窗口存在 ≠ 溢出列表开着 —— 原实现只看窗口是否存在，
// 于是「什么都没点、日志也没有」地静默失败。
bool EnsureOverflowIslandWindow(IUIAutomation* uia) {
    if (!uia) return false;
    if (OverflowFlyoutUsable(uia)) return true;

    HWND hTray = FindWindowW(kShellTrayWndCls, nullptr);
    if (!hTray) {
        Logf(L"托盘触发：找不到 Shell_TrayWnd，无法打开溢出弹窗");
        return false;
    }

    // 正常路径：任务栏保持隐藏（Invoke 对隐藏的任务栏同样有效）
    if (TryOpenOverflowFlyout(uia, hTray)) {
        Logf(L"托盘触发：溢出弹窗已打开");
        return true;
    }

    // 兜底：任务栏 XAML 宿主可能已被 shell 卸载（隐藏状态下它的 UIA 子树会变空，
    // 见 g_taskbarShowUntil 注释）。临时显示任务栏让它重新渲染，再试一次。
    Logf(L"托盘触发：溢出弹窗未打开，临时显示任务栏重试");
    BeginTrayTaskbarShow();
    const bool ok = TryOpenOverflowFlyout(uia, hTray);
    Logf(ok ? L"托盘触发：溢出弹窗已打开（临时显示任务栏）"
            : L"托盘触发：溢出弹窗打不开（临时显示任务栏后仍无图标列表）");
    if (!ok) EndTrayTaskbarShow();  // 失败也要还回「任务栏隐藏」
    return ok;
}

// 溢出区（隐藏托盘）：先确保溢出弹窗真的开着，再按名称/进程匹配点击图标。
bool ClickTrayInOverflow(IUIAutomation* uia, const std::wstring& nameHint,
                         const std::wstring& appKey,
                         const std::vector<DWORD>& pids) {
    if (!uia) return false;
    // 先记下弹窗原来是否可见：本轮是我们打开的，收尾要还原（旧实现把
    // Ensure 之后的可见性当“原来就可见”，于是弹窗会留在屏幕上不关）
    HWND hOuterBefore = FindWindowW(kOverflowXamlIslandCls, nullptr);
    const bool wasVisibleBefore =
        hOuterBefore && IsWindowVisible(hOuterBefore) != FALSE;
    EnsureOverflowIslandWindow(uia);
    HWND hOuter = FindWindowW(kOverflowXamlIslandCls, nullptr);
    if (hOuter) {
        // 递归找内容桥：不同装配阶段内容桥可能嵌到 island 的下一层，只认直接
        // 子窗口会让整段枚举静默落空
        HWND hInner = FindContentBridgeRecursive(hOuter);
        const bool wasVisible = IsWindowVisible(hOuter) != FALSE;
        if (!wasVisible) {
            ShowWindowAsync(hOuter, SW_SHOWNOACTIVATE);
            Sleep(400);  // TrayList click.cpp 同款：溢出 XAML 装配需要等待
        }
        if (hInner) {
            ComPtr<IUIAutomationElement> inner;
            IUIAutomationElement* rawInner = nullptr;
            if (SUCCEEDED(uia->ElementFromHandle(hInner, &rawInner)) &&
                rawInner) {
                inner.Attach(rawInner);
                // 先按直接子项枚举（TrayList 同款，图标就是桥的一级子项），
                // 空则放宽到后代，避免中间多包一层时漏掉
                auto children = UiaFindAll(uia, inner, TreeScope_Children);
                if (children.empty()) {
                    children = UiaFindAll(uia, inner, TreeScope_Descendants);
                }
                int idx = 0;
                std::wstring roster;
                for (auto& child : children) {
                    DockTrayIconInfo info;
                    if (!ExtractTrayIconInfo(uia, child, idx++, info)) continue;
                    // 失败排查用清单（只在没命中时落盘一行，防刷屏）
                    if (!roster.empty()) roster += L"; ";
                    roster += info.DisplayName();
                    if (!TrayIconMatchesApp(info, nameHint, appKey, pids)) {
                        continue;
                    }
                    if (InvokeTrayElement(child)) {
                        if (!wasVisibleBefore) {
                            ShowWindowAsync(hOuter, SW_HIDE);
                        }
                        return true;
                    }
                    if (info.hasValidBounds &&
                        info.bounds.right > info.bounds.left &&
                        info.bounds.bottom > info.bounds.top) {
                        const int cx =
                            (info.bounds.left + info.bounds.right) / 2;
                        const int cy =
                            (info.bounds.top + info.bounds.bottom) / 2;
                        if (SendTrayClickAt(cx, cy)) {
                            if (!wasVisibleBefore) {
                                ShowWindowAsync(hOuter, SW_HIDE);
                            }
                            return true;
                        }
                    }
                }
                // 弹窗开着但没匹配到：把清单记下来（旧实现这里是静默 return，
                // 排查「点了没反应、日志也没有」时完全瞎）
                if (!roster.empty()) {
                    Logf(L"托盘触发：溢出弹窗内未匹配到 %ls（共 %d 个：%ls）",
                         nameHint.c_str(), idx, roster.c_str());
                }
            }
        } else {
            Logf(L"托盘触发：溢出弹窗内找不到内容桥（结构变化？）");
        }
        // 本轮是我们打开的弹窗 → 收尾关掉；用户本来就开着就不动它
        if (!wasVisibleBefore) ShowWindowAsync(hOuter, SW_HIDE);
    }

    // 传统 Win10 溢出窗口回退。
    HWND hLegacy = FindWindowW(kNotifyIconOverflowCls, nullptr);
    if (hLegacy) {
        HWND hToolbar = FindWindowExW(hLegacy, nullptr,
                                      kToolbarWindow32Cls, nullptr);
        if (!hToolbar) {
            HWND hPager = FindWindowExW(hLegacy, nullptr, kSysPagerCls,
                                        nullptr);
            if (hPager) {
                hToolbar = FindWindowExW(hPager, nullptr,
                                         kToolbarWindow32Cls, nullptr);
            }
        }
        if (hToolbar) {
            ComPtr<IUIAutomationElement> tb;
            IUIAutomationElement* rawTb = nullptr;
            if (SUCCEEDED(uia->ElementFromHandle(hToolbar, &rawTb)) &&
                rawTb) {
                tb.Attach(rawTb);
                auto children = UiaFindAll(uia, tb, TreeScope_Children);
                int idx = 0;
                for (auto& child : children) {
                    DockTrayIconInfo info;
                    if (!ExtractTrayIconInfo(uia, child, idx++, info)) continue;
                    if (!TrayIconMatchesApp(info, nameHint, appKey, pids)) {
                        continue;
                    }
                    if (InvokeTrayElement(child)) return true;
                    if (info.hasValidBounds &&
                        info.bounds.right > info.bounds.left &&
                        info.bounds.bottom > info.bounds.top) {
                        const int cx =
                            (info.bounds.left + info.bounds.right) / 2;
                        const int cy =
                            (info.bounds.top + info.bounds.bottom) / 2;
                        if (SendTrayClickAt(cx, cy)) return true;
                    }
                }
            }
        }
    }
    return false;
}

// 直接 UIA 树遍历：最后手段，按尺寸（8~80 × 8~56）与托盘范围过滤。
bool ClickTrayInDirectUIA(IUIAutomation* uia, const std::wstring& nameHint,
                          const std::wstring& appKey,
                          const std::vector<DWORD>& pids) {
    if (!uia) return false;
    HWND hTray = FindWindowW(kShellTrayWndCls, nullptr);
    HWND hNotify = hTray ? FindWindowExW(hTray, nullptr, kTrayNotifyWndCls,
                                         nullptr)
                         : nullptr;
    if (!hTray || !hNotify) return false;
    RECT trayArea{};
    GetWindowRect(hNotify, &trayArea);

    std::function<bool(ComPtr<IUIAutomationElement>&, int)> walk =
        [&](ComPtr<IUIAutomationElement>& el, int depth) -> bool {
        if (depth > 20 || !el) return false;
        const int ct = UiaElementControlType(el);
        if (ct == UIA_ButtonControlTypeId ||
            ct == UIA_ListItemControlTypeId ||
            ct == UIA_ImageControlTypeId) {
            RECT br{};
            if (UiaElementBounds(el, br)) {
                const int w = br.right - br.left;
                const int h = br.bottom - br.top;
                const bool inTray =
                    br.left >= trayArea.left - 8 &&
                    br.right <= trayArea.right + 8 &&
                    br.top >= trayArea.top - 8 &&
                    br.bottom <= trayArea.bottom + 8;
                if (inTray && w >= 8 && w <= 80 && h >= 8 && h <= 56) {
                    DockTrayIconInfo info;
                    if (ExtractTrayIconInfo(uia, el, 0, info) &&
                        TrayIconMatchesApp(info, nameHint, appKey, pids)) {
                        if (InvokeTrayElement(el)) return true;
                        if (info.hasValidBounds &&
                            info.bounds.right > info.bounds.left &&
                            info.bounds.bottom > info.bounds.top) {
                            const int cx =
                                (info.bounds.left + info.bounds.right) / 2;
                            const int cy =
                                (info.bounds.top + info.bounds.bottom) / 2;
                            if (SendTrayClickAt(cx, cy)) return true;
                        }
                    }
                }
            }
        }
        auto children = UiaFindAll(uia, el, TreeScope_Children);
        for (auto& c : children) {
            if (walk(c, depth + 1)) return true;
        }
        return false;
    };

    ComPtr<IUIAutomationElement> trayRoot;
    IUIAutomationElement* rawRoot = nullptr;
    if (SUCCEEDED(uia->ElementFromHandle(hTray, &rawRoot)) && rawRoot) {
        trayRoot.Attach(rawRoot);
        if (walk(trayRoot, 0)) return true;
    }
    ComPtr<IUIAutomationElement> notifyRoot;
    rawRoot = nullptr;
    if (SUCCEEDED(uia->ElementFromHandle(hNotify, &rawRoot)) && rawRoot) {
        notifyRoot.Attach(rawRoot);
        if (walk(notifyRoot, 0)) return true;
    }
    return false;
}

// 参照 TrayList ClickIcon 的主入口：可见 → 溢出 → 直接 UIA 遍历。
bool ClickTrayIconForApp(IUIAutomation* uia, const std::wstring& nameHint,
                         const std::wstring& appKey,
                         const std::vector<DWORD>& pids) {
    if (!uia) return false;
    if (ClickTrayInVisible(uia, nameHint, appKey, pids)) return true;
    if (ClickTrayInOverflow(uia, nameHint, appKey, pids)) return true;
    if (ClickTrayInDirectUIA(uia, nameHint, appKey, pids)) return true;
    return false;
}

}  // namespace

// 托盘图标元素匹配：主判据 = 元素 ProcessId ∈ 目标应用 pid；
// 兜底判据 = 元素 Name（工具提示）与显示名互相包含（含微信中文名别名）
bool TrayElementNameMatches(const std::wstring& hint,
                            const std::wstring& name) {
    if (hint.empty() || name.empty()) return false;
    const std::wstring lowerHint = ToLower(hint);
    const std::wstring lowerName = ToLower(name);
    if (lowerName.find(lowerHint) != std::wstring::npos) return true;
    if (lowerHint.find(lowerName) != std::wstring::npos) return true;

    // 常见托盘应用的中文名 ↔ exe 名变体映射（参考 TrayList 的 kNameExeHints）。
    // 用于 Dock 条目显示名是中文、UIA 图标名是英文（或反之）时仍能匹配。
    struct NameExeAlias {
        const wchar_t* display;
        const wchar_t* exe;
    };
    static const NameExeAlias kAliases[] = {
        {L"微信", L"weixin"}, {L"微信", L"wechat"},
        {L"wechat", L"微信"}, {L"weixin", L"微信"},
        {L"钉钉", L"dingtalk"}, {L"dingtalk", L"钉钉"},
        {L"企业微信", L"wxwork"}, {L"wxwork", L"企业微信"},
        {L"腾讯会议", L"wemeetapp"}, {L"wemeetapp", L"腾讯会议"},
        {L"飞书", L"feishu"}, {L"feishu", L"飞书"},
        {L"网易云", L"cloudmusic"}, {L"cloudmusic", L"网易云"},
        {L"qq", L"qq"},
        {L"迅雷", L"thunder"}, {L"thunder", L"迅雷"},
        {L"百度网盘", L"baidunetdisk"}, {L"baidunetdisk", L"百度网盘"},
        {L"向日葵", L"sunloginclient"}, {L"sunloginclient", L"向日葵"},
        {L"teamviewer", L"teamviewer"},
        {L"steam", L"steam"},
        {L"discord", L"discord"},
        {L"telegram", L"telegram"},
        {L"onedrive", L"onedrive"},
        {L"obsidian", L"obsidian"},
        {L"everything", L"everything"},
    };
    for (const auto& a : kAliases) {
        const std::wstring da = ToLower(a.display);
        const std::wstring ea = ToLower(a.exe);
        if ((lowerHint.find(da) != std::wstring::npos &&
             lowerName.find(ea) != std::wstring::npos) ||
            (lowerHint.find(ea) != std::wstring::npos &&
             lowerName.find(da) != std::wstring::npos)) {
            return true;
        }
    }
    return false;
}

// 托盘图标触发（异步）：后台 STA 线程按 TrayList 方式枚举/触发 →
// 完成后通知主线程（kMsgTriggerDone）。溢出区图标必须先临时显示任务栏
// （见 g_taskbarShowUntil 注释），本轮结束后立刻还回隐藏态。
bool g_skipTrayTriggerOnce = false;  // 触发失败后的二次回退：直接评分强显

void TrayIconTriggerAsync(AppState& s, const std::wstring& nameHint,
                          const std::vector<DWORD>& pids, size_t itemIdx) {
    if (pids.empty() || itemIdx >= s.items.size()) return;
    const std::wstring appKey = s.items[itemIdx].key;

    std::thread([nameHint, appKey, pids, itemIdx]() {
        bool ok = false;
        IUIAutomation* uia = nullptr;
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE) {
            if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation, nullptr,
                                           CLSCTX_INPROC_SERVER,
                                           IID_PPV_ARGS(&uia))) &&
                uia) {
                const ULONGLONG until =
                    GetTickCount64() + kTrayTriggerWindowMs;
                while (!ok && GetTickCount64() < until) {
                    ok = ClickTrayIconForApp(uia, nameHint, appKey, pids);
                    if (!ok) {
                        // XAML 托盘 UIA 树（尤其 explorer 重启后）有装配延迟，
                        // 短暂重试；任务栏的临时显示由 BeginTrayTaskbarShow
                        // 幂等维持，这里不用管。
                        Sleep(200);
                    }
                }
                uia->Release();
            }
            if (SUCCEEDED(hr)) CoUninitialize();
        }
        // 无论成败都要收尾：关掉溢出弹窗 + 重新隐藏任务栏
        // （工作区由主线程 kMsgTriggerDone 里的 EnsureTaskbarHidden 自愈）
        EndTrayTaskbarShow();
        Logf(ok ? L"托盘图标触发成功：%ls（等待应用自行恢复）"
                : L"托盘图标触发失败：%ls",
             nameHint.c_str());
        PostMessageW(g_dockHwnd.load(), kMsgTriggerDone, ok ? 1 : 0,
                     static_cast<LPARAM>(itemIdx));
    }).detach();
}

// ============================== 关闭后清理 ==============================
// 事件驱动：RefreshItems 只在「打开 → 可见关闭」迁移时登记一次性宽限；
// 到点后由单个 worker 执行一次 CleanupOnce。没有周期扫描、没有重试循环。
// 反复重启的进程由 app_cleanup 停止源头/瞬时 Job 一次处理，失败即 Blocked。

std::mutex g_residualMutex;
std::condition_variable g_residualCv;
std::deque<appcleanup::CleanupResult> g_residualOutcomes;
std::deque<std::wstring> g_residualOutcomeKeys;
std::deque<std::wstring> g_residualOutcomeNames;
bool g_residualStop = false;
HWND g_residualNotifyHwnd = nullptr;
std::thread g_residualThread;

struct ResidualJob {
    uint64_t generation = 0;
    std::wstring key;
    std::wstring displayName;
    appcleanup::CleanupRequest request;
    appcleanup::CleanupOptions options;
};

std::deque<ResidualJob> g_residualJobs;

const wchar_t* ResidualVerdictName(appcleanup::CleanupVerdict v) {
    switch (v) {
        case appcleanup::CleanupVerdict::Cleaned: return L"已清理";
        case appcleanup::CleanupVerdict::NoProcesses: return L"无进程";
        case appcleanup::CleanupVerdict::DryRun: return L"dry-run";
        case appcleanup::CleanupVerdict::AbortedOpenWindow: return L"有窗口";
        case appcleanup::CleanupVerdict::AbortedTray: return L"有托盘";
        case appcleanup::CleanupVerdict::AbortedLaunching: return L"启动中";
        case appcleanup::CleanupVerdict::AbortedDesktop: return L"非Default桌面";
        case appcleanup::CleanupVerdict::AbortedCancelled: return L"已取消";
        case appcleanup::CleanupVerdict::NeedsElevation: return L"需要管理员";
        case appcleanup::CleanupVerdict::BlockedCritical: return L"关键进程";
        case appcleanup::CleanupVerdict::Failed: return L"失败";
    }
    return L"未知";
}

bool ResidualTrayProbe(const appcleanup::CleanupRequest& request,
                       const std::vector<DWORD>& pids) {
    // 注意：request.trayMarked 只是「注册表登记 + 同路径进程存活」，不是
    // 存活托盘图标。不能直接 return true，否则旧注册表项 + 残留进程会把
    // 清理永久挡住。UIA 枚举成功时以 UIA 为准；UIA 不可用才回退。
    const std::wstring key =
        request.appKey.empty() ? request.pinKey : request.appKey;
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comOk = SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE;
    if (comOk) {
        IUIAutomation* uia = nullptr;
        bool sawRoot = false;
        bool found = false;
        if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation, nullptr,
                                       CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&uia))) &&
            uia) {
            auto inspectRoot = [&](HWND rootHwnd) {
                if (!rootHwnd || found) return;
                ComPtr<IUIAutomationElement> root;
                IUIAutomationElement* raw = nullptr;
                if (FAILED(uia->ElementFromHandle(rootHwnd, &raw)) || !raw) {
                    return;
                }
                sawRoot = true;
                root.Attach(raw);
                auto elements = UiaFindAll(uia, root, TreeScope_Descendants);
                for (auto& el : elements) {
                    const int ct = UiaElementControlType(el);
                    if (ct != UIA_ButtonControlTypeId &&
                        ct != UIA_ListItemControlTypeId &&
                        ct != UIA_ImageControlTypeId) {
                        continue;
                    }
                    DockTrayIconInfo info;
                    if (!ExtractTrayIconInfo(uia, el, 0, info)) continue;
                    if (TrayIconMatchesApp(info, request.displayName, key,
                                           pids)) {
                        found = true;
                        return;
                    }
                }
            };
            for (HWND bridge : CollectTrayBridgeWindows()) {
                inspectRoot(bridge);
                if (found) break;
            }
            HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
            if (!found) {
                inspectRoot(tray);
            }
            if (!found && tray) {
                inspectRoot(FindWindowExW(tray, nullptr, L"TrayNotifyWnd",
                                          nullptr));
            }
            uia->Release();
        }
        if (SUCCEEDED(hr)) CoUninitialize();
        if (found) return true;
        if (sawRoot) return false;  // UIA 正常枚举过：没有匹配图标
    }

    // UIA 不可用时的保守兜底：注册表按同 basename 匹配，且必须仍有
    // 用户会话进程；只有服务进程时不算托盘（夸克/钉钉的旧目录路径也能命中）。
    if (request.trayMarked) return true;
    if (pids.empty()) return false;
    const std::wstring keyBase = ToLower(PathBasename(key));
    if (keyBase.empty()) return false;
    for (const std::wstring& raw : ReadRegisteredTrayRawPaths()) {
        const std::wstring path =
            NormalizePath(ExpandKnownFolderPrefix(raw));
        if (path.empty()) continue;
        if (path == NormalizePath(request.appKey) ||
            path == NormalizePath(request.pinKey) ||
            ToLower(PathBasename(path)) == keyBase) {
            return true;
        }
    }
    return false;
}

void StartResidualWorker(HWND hwnd) {
    if (g_residualThread.joinable()) {
        g_residualNotifyHwnd = hwnd;
        return;
    }
    g_residualNotifyHwnd = hwnd;
    g_residualStop = false;
    g_residualThread = std::thread([] {
        for (;;) {
            ResidualJob job;
            {
                std::unique_lock<std::mutex> lock(g_residualMutex);
                g_residualCv.wait(lock, [] {
                    return g_residualStop || !g_residualJobs.empty();
                });
                if (g_residualStop && g_residualJobs.empty()) return;
                job = std::move(g_residualJobs.front());
                g_residualJobs.pop_front();
            }
            appcleanup::CleanupResult result =
                appcleanup::CleanupOnce(job.request, job.options,
                                        ResidualTrayProbe);
            {
                std::lock_guard<std::mutex> lock(g_residualMutex);
                g_residualOutcomes.push_back(std::move(result));
                g_residualOutcomeKeys.push_back(job.key);
                g_residualOutcomeNames.push_back(job.displayName);
            }
            PostMessageW(g_residualNotifyHwnd, kMsgResidualDone, 0, 0);
        }
    });
}

void StopResidualWorker() {
    {
        std::lock_guard<std::mutex> lock(g_residualMutex);
        g_residualStop = true;
        g_residualJobs.clear();
    }
    g_residualCv.notify_all();
    if (g_residualThread.joinable()) g_residualThread.join();
}

void ArmResidualTimer(AppState& s) {
    if (!s.hwnd) return;
    const ULONGLONG now = GetTickCount64();
    ULONGLONG earliest = UINT64_MAX;
    for (const auto& kv : s.residualTrackers) {
        const ResidualTracker& t = kv.second;
        if (!t.waiting || t.running || t.done || t.blocked) continue;
        const ULONGLONG due = t.closedSince + kResidualGraceMs;
        earliest = std::min(earliest, due);
    }
    if (earliest == UINT64_MAX) {
        KillTimer(s.hwnd, kResidualTimerId);
        return;
    }
    const ULONGLONG delay =
        std::clamp<ULONGLONG>(earliest > now ? earliest - now : 50, 50, 5000);
    SetTimer(s.hwnd, kResidualTimerId, static_cast<UINT>(delay), nullptr);
}

bool IsResidualThirdParty(const DockItem& item) {
    if (!item.pinned) return false;
    if (!IsSuspendAppItem(item)) return false;
    const std::wstring lower = ToLower(item.key);
    // Microsoft 系（Edge/Office/VS Code/Terminal 等）不算第三方；
    // IsSystemComponentPath 只认 "\microsoft\"，这里把 "Microsoft Office"
    // 这类带空格的目录也一并挡掉。
    if (lower.find(L"\\microsoft") != std::wstring::npos) return false;
    if (IsSystemComponentPath(item.key)) return false;
    if (lower.find(L"\\windowsapps\\") != std::wstring::npos) return false;
    return true;
}

void MaybeScheduleResidualForItem(AppState& s, const DockItem& item,
                                  bool afterOpen) {
    if (!s.residualCleanup || !s.hwnd || !IsResidualThirdParty(item)) return;
    if (item.hasWindow || item.trayMarked) return;
    if (s.closingKeys.count(item.key) != 0) return;  // 关闭动作正在处理
    if (IsLaunchPending(s, item.key)) return;
    const ULONGLONG now = GetTickCount64();
    if (s.residualStartupAt != 0 && now < s.residualStartupAt) return;
    auto& tracker = s.residualTrackers[item.key];
    if (tracker.waiting || tracker.running || tracker.done || tracker.blocked) {
        return;
    }
    tracker.closedSince = now;
    tracker.waiting = true;
    tracker.afterOpen = afterOpen;
    tracker.detail.clear();
    if (!tracker.cancel) {
        tracker.cancel = std::make_shared<std::atomic<bool>>(false);
    } else {
        tracker.cancel->store(false);
    }
    Logf(L"[清理] 安排 %ls：可见关闭，5s 后一次性清理",
         item.displayName.c_str());
    ArmResidualTimer(s);
}

void CancelResidualForApp(AppState& s, const std::wstring& key) {
    auto it = s.residualTrackers.find(key);
    if (it != s.residualTrackers.end()) {
        if (it->second.cancel) it->second.cancel->store(true);
        s.residualTrackers.erase(it);
        ArmResidualTimer(s);
    }
}

void SeedResidualStartupSweep(AppState& s) {
    s.residualStartupAt = 0;
    if (!s.residualCleanup) return;
    for (const DockItem& item : s.items) {
        if (item.hasWindow || item.trayMarked) continue;
        MaybeScheduleResidualForItem(s, item);
    }
}

void ReconcileResidualDue(AppState& s) {
    if (!s.residualCleanup) {
        s.residualTrackers.clear();
        return;
    }
    const ULONGLONG now = GetTickCount64();
    std::vector<std::wstring> eraseKeys;
    for (auto& kv : s.residualTrackers) {
        ResidualTracker& t = kv.second;
        if (!t.waiting || t.running || t.done || t.blocked) continue;
        if (now < t.closedSince + kResidualGraceMs) continue;
        const size_t idx = FindItemByKey(s, kv.first);
        if (idx == static_cast<size_t>(-1)) {
            eraseKeys.push_back(kv.first);
            continue;
        }
        const DockItem& item = s.items[idx];
        if (item.hasWindow || item.trayMarked ||
            !IsResidualThirdParty(item) || IsLaunchPending(s, item.key)) {
            eraseKeys.push_back(kv.first);
            continue;
        }
        if (!IsInteractiveDesktopAvailable()) {
            // 安全桌面期间不顺延多次；等下一个事件/重新打开。
            t.closedSince = now;
            continue;
        }
        const std::wstring focusKey =
            AppIdentityKeyForWindow(QueryTopBarTargetHwnd());
        const std::wstring foregroundKey =
            AppIdentityKeyForWindow(GetForegroundWindow());
        if ((!focusKey.empty() && focusKey == item.key) ||
            (!foregroundKey.empty() && foregroundKey == item.key)) {
            eraseKeys.push_back(kv.first);
            continue;
        }

        ResidualJob job;
        job.generation = s.residualGeneration;
        job.key = item.key;
        job.displayName = item.displayName;
        job.request.appKey = item.key;
        job.request.pinKey = item.pinKey;
        job.request.displayName = item.displayName;
        job.request.trayMarked = item.trayMarked;
        job.request.jobMembers = g_suspender.JobMemberRefs(item.key);
        for (const DockItem& other : s.items) {
            job.request.allAppKeys.push_back(other.key);
        }
        job.options.dryRun = false;
        job.options.stopServices = true;
        // 从「有窗口/托盘」迁移过来的关闭：残留 helper 可能刚由主进程
        // 拉起，放宽进程年龄；启动 sweep 仍保留 15s 保护。
        job.options.minProcessAgeMs =
            t.afterOpen ? 0 : kResidualMinProcessAgeMs;
        job.options.cancel = t.cancel;
        t.waiting = false;
        t.running = true;
        Logf(L"[清理] 执行 %ls：无窗口/无托盘，提交一次性清理",
             item.displayName.c_str());
        {
            std::lock_guard<std::mutex> lock(g_residualMutex);
            g_residualJobs.push_back(std::move(job));
        }
        g_residualCv.notify_one();
    }
    for (const std::wstring& key : eraseKeys) {
        CancelResidualForApp(s, key);
    }
    ArmResidualTimer(s);
}

void DrainResidualResults(AppState& s) {
    std::deque<appcleanup::CleanupResult> results;
    std::deque<std::wstring> keys;
    std::deque<std::wstring> names;
    {
        std::lock_guard<std::mutex> lock(g_residualMutex);
        results.swap(g_residualOutcomes);
        keys.swap(g_residualOutcomeKeys);
        names.swap(g_residualOutcomeNames);
    }
    while (!results.empty()) {
        appcleanup::CleanupResult result = std::move(results.front());
        results.pop_front();
        const std::wstring key = keys.front();
        const std::wstring name = names.front();
        keys.pop_front();
        names.pop_front();
        auto it = s.residualTrackers.find(key);
        if (it == s.residualTrackers.end()) continue;
        ResidualTracker& t = it->second;
        t.running = false;
        t.waiting = false;
        t.detail = result.detail;
        const bool blocked =
            result.verdict == appcleanup::CleanupVerdict::NeedsElevation ||
            result.verdict == appcleanup::CleanupVerdict::BlockedCritical ||
            result.verdict == appcleanup::CleanupVerdict::Failed;
        t.blocked = blocked;
        t.done = true;
        Logf(L"[清理] %ls：%ls（匹配 %zu / 终止 %zu / 拒绝 %zu / 服务停 %zu "
             L"/ 服务拒 %zu）%ls%ls",
             name.c_str(), ResidualVerdictName(result.verdict),
             result.matched, result.terminated, result.denied,
             result.servicesStopped, result.servicesDenied,
             result.detail.empty() ? L"" : L"：",
             result.detail.c_str());
        if (result.needsElevation) {
            Logf(L"[清理] %ls：存在需要管理员权限的服务/进程，未静默放过",
                 name.c_str());
        }
        // 服务守护：清理结束后把该应用的私有服务停止并临时禁用，
        // 防止 SCM/失败恢复再拉起后台进程。启动应用时再恢复。
        const bool closedState =
            result.verdict == appcleanup::CleanupVerdict::Cleaned ||
            result.verdict == appcleanup::CleanupVerdict::NoProcesses ||
            result.verdict == appcleanup::CleanupVerdict::NeedsElevation;
        if (closedState && s.serviceGuardEnabled && ServiceGuardInstalled()) {
            const size_t idx = FindItemByKey(s, key);
            if (idx != static_cast<size_t>(-1)) {
                const DockItem& item = s.items[idx];
                if (item.pinned && !item.hasWindow && !item.trayMarked &&
                    IsResidualThirdParty(item)) {
                    RequestServiceGuard(s, L"disable", item.key,
                                        item.pinKey);
                    s.serviceGuardDisabledApps.insert(item.key);
                }
            }
        }
    }
    ArmResidualTimer(s);
}

// ============================== 应用服务守护 ==============================
// 关闭后由计划任务 broker 停止并临时禁用应用私有服务；应用重新打开时
// 恢复原启动类型并视情况 StartService。Dock 只负责写 request + 触发
// 已安装的任务，不直接持有管理员权限。

std::wstring EnvPath(const wchar_t* name) {
    wchar_t buf[32768] = {};
    const DWORD n = GetEnvironmentVariableW(name, buf, 32760);
    return (n > 0 && n < 32760) ? std::wstring(buf) : std::wstring();
}

std::wstring ServiceGuardDataDir() {
    return EnvPath(L"ProgramData") +
           L"\\DesktopSuite\\ServiceGuard";
}

std::wstring ServiceGuardLocalDir() {
    return EnvPath(L"LOCALAPPDATA") +
           L"\\DesktopSuite\\ServiceGuard";
}

bool ServiceGuardInstalled() {
    const std::wstring marker =
        ServiceGuardLocalDir() + L"\\installed.flag";
    const std::wstring exe =
        EnvPath(L"ProgramFiles") +
        L"\\DesktopSuite\\MyWigetsServiceGuard.exe";
    return GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES &&
           GetFileAttributesW(exe.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring ServiceGuardHelperPath() {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::wstring dir = PathDir(exe);
    const std::wstring direct = dir + L"\\MyWigetsServiceGuard.exe";
    if (GetFileAttributesW(direct.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return direct;
    }
    const std::wstring repo = dir + L"\\clock\\bin\\MyWigetsServiceGuard.exe";
    if (GetFileAttributesW(repo.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return repo;
    }
    return L"";
}

void RequestServiceGuard(AppState& s, const std::wstring& action,
                         const std::wstring& appKey,
                         const std::wstring& pinKey) {
    if (!ServiceGuardInstalled()) return;
    if (!s.serviceGuardEnabled && action != L"restore-all") return;
    if (action != L"restore-all" && appKey.empty()) return;
    const std::wstring dir = ServiceGuardLocalDir();
    CreateDirectoryW((EnvPath(L"LOCALAPPDATA") + L"\\DesktopSuite").c_str(),
                     nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring path = dir + L"\\request.txt";
    FILE* f = _wfsopen(path.c_str(), L"w, ccs=UTF-8", _SH_DENYNO);
    if (!f) {
        Logf(L"[服务守护] 写请求失败：%ls", path.c_str());
        return;
    }
    fwprintf(f, L"action=%ls\r\napp=%ls\r\npin=%ls\r\n", action.c_str(),
             appKey.c_str(), pinKey.c_str());
    fclose(f);

    wchar_t sys[MAX_PATH] = {};
    GetSystemDirectoryW(sys, MAX_PATH);
    const std::wstring exe = std::wstring(sys) + L"\\schtasks.exe";
    const std::wstring cmd = L"\"" + exe +
                             L"\" /run /tn \"DesktopSuite\\ServiceGuardBroker\"";
    {
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(), const_cast<LPWSTR>(cmd.c_str()),
                            nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                            nullptr, nullptr, &si, &pi)) {
            DeleteFileW(path.c_str());
            Logf(L"[服务守护] 触发任务失败：%lu", GetLastError());
            return;
        }
        CloseHandle(pi.hThread);
        // schtasks /run 实测 200~300 ms（最坏 3 s 超时）。这一步原来会阻塞
        // Dock UI 线程：应用关闭那一刻既卡界面，又拉出一段功耗尖峰。
        // 请求文件已经落盘，等待与失败清理完全可以在后台线程完成。
        std::thread([process = pi.hProcess, path]() {
            const DWORD wait = WaitForSingleObject(process, 3000);
            DWORD code = 1;
            GetExitCodeProcess(process, &code);
            CloseHandle(process);
            if (wait == WAIT_TIMEOUT || code != 0) {
                // 任务没装/被禁用：不要留一个会在下次登录被 broker 执行的
                // 半截请求。
                DeleteFileW(path.c_str());
                Logf(L"[服务守护] 触发任务失败 code=%lu", code);
            }
        }).detach();
    }
    Logf(L"[服务守护] 请求 %ls：%ls", action.c_str(), appKey.c_str());
}

void EnsureServiceGuardRestoredForApp(AppState& s, const std::wstring& key,
                                      const std::wstring& pinKey) {
    if (!s.serviceGuardEnabled) return;
    auto it = s.serviceGuardDisabledApps.find(key);
    if (it == s.serviceGuardDisabledApps.end()) return;
    RequestServiceGuard(s, L"restore", key, pinKey);
    s.serviceGuardDisabledApps.erase(it);
}

bool RunGuardHelper(AppState& s, const std::wstring& parameter) {
    const std::wstring helper = ServiceGuardHelperPath();
    if (helper.empty()) {
        Logf(L"[服务守护] 找不到 MyWigetsServiceGuard.exe");
        return false;
    }
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.hwnd = s.hwnd;
    sei.lpVerb = L"runas";
    sei.lpFile = helper.c_str();
    sei.lpParameters = parameter.c_str();
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) {
        Logf(L"[服务守护] 提权启动失败：%lu", GetLastError());
        return false;
    }
    if (sei.hProcess) {
        WaitForSingleObject(sei.hProcess, 30000);
        DWORD code = 1;
        GetExitCodeProcess(sei.hProcess, &code);
        CloseHandle(sei.hProcess);
        if (code != 0) {
            Logf(L"[服务守护] 助手退出码=%lu", code);
            return false;
        }
    }
    return true;
}

void ToggleServiceGuard(AppState& s) {
    if (!ServiceGuardInstalled()) {
        if (RunGuardHelper(s, L"--install")) {
            s.serviceGuardEnabled = true;
            s.residualCleanup = true;
            SaveConfig(s);
            SeedResidualStartupSweep(s);
            Logf(L"[服务守护] 已安装并开启（同时启用关闭后清理）");
        }
        return;
    }
    s.serviceGuardEnabled = !s.serviceGuardEnabled;
    if (s.serviceGuardEnabled) s.residualCleanup = true;
    SaveConfig(s);
    if (!s.serviceGuardEnabled) {
        RequestServiceGuard(s, L"restore-all", L"", L"");
        s.serviceGuardDisabledApps.clear();
        Logf(L"[服务守护] 已关闭，恢复全部被禁用服务");
    } else {
        SeedResidualStartupSweep(s);
        Logf(L"[服务守护] 已开启（同时启用关闭后清理）");
    }
}

void ManageServiceGuard(AppState& s) {
    if (ServiceGuardInstalled()) {
        if (RunGuardHelper(s, L"--uninstall")) {
            s.serviceGuardEnabled = false;
            s.serviceGuardDisabledApps.clear();
            SaveConfig(s);
            Logf(L"[服务守护] 已卸载");
        }
    } else if (RunGuardHelper(s, L"--install")) {
        s.serviceGuardEnabled = true;
        s.residualCleanup = true;
        SaveConfig(s);
        SeedResidualStartupSweep(s);
        Logf(L"[服务守护] 已安装并开启（同时启用关闭后清理）");
    }
}

// Dock 已收集窗口里没有可打开的“主窗口形态”时（全隐藏/纯托盘/仅剩辅助小窗），
// 在这里通过进程线程枚举补找隐藏窗口并打开全部；仍区分托盘图标驻留：
// 纯托盘场景（微信等 Qt 自绘主窗完全隐藏）不能外部 ShowWindow —— 那会得到
// “看得见点不动”的影子窗口，必须继续走托盘图标触发，由应用自己恢复。
void WakeTrayOnlyApp(AppState& s, size_t idx) {
    DockItem& item = s.items[idx];
    if (!EnsureAppResumedForInteraction(s, item.key)) {
        Logf(L"托盘唤起已取消：%ls 仍处于挂起状态且恢复失败",
             item.displayName.c_str());
        return;
    }

    // 找该应用的全部存活 pid（按 exe 镜像路径匹配 key）
    std::vector<DWORD> pids = FindPidsByKey(item.key);

    // 托盘驻留应用：没有未最小化窗口时（点击主路径见 ToggleFocusOrLaunch
    // 的 iconClick 分支）统一走 TrayList 方式 —— 点击 Dock 图标 = 点击系统
    // 托盘图标，由应用自己的托盘处理器决定显示/隐藏可交互主窗口。绝不能
    // 走外部 ShowWindow —— 微信等 Qt 自绘应用会得到“看得见点不动”的影子窗口。
    if (item.trayMarked && !pids.empty() && !g_skipTrayTriggerOnce) {
        TrayIconTriggerAsync(s, item.displayName, pids, idx);
        // 托盘触发是异步的（窗口由应用自己的托盘处理器恢复）：
        // 没有可预知的窗口句柄，让顶栏按"跟随当前前台"规则重读一次
        NotifyTopBarFocus(nullptr);
        return;
    }

    // 收集该应用全部“有界面”窗口。钉钉等进程动辄几十个隐藏窗口
    // （消息窗/阴影窗/工具窗），必须按“像不像主窗口”过滤，
    // 不能取枚举到的第一个 —— 那往往是 0×0 的消息窗，唤起了也没效果。
    struct Candidate {
        HWND hwnd = nullptr;
        bool visible = false;
        bool tool = false;    // WS_EX_TOOLWINDOW 且非 APPWINDOW
        bool hasTitle = false;
        long area = 0;        // 像素面积
    };
    std::vector<Candidate> cands;

    for (DWORD pid : pids) {
        HANDLE tsnap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (tsnap == INVALID_HANDLE_VALUE) break;
        THREADENTRY32 te{};
        te.dwSize = sizeof(te);
        if (Thread32First(tsnap, &te)) {
            do {
                if (te.th32OwnerProcessID != pid) continue;
                EnumThreadWindows(
                    te.th32ThreadID,
                    [](HWND hwnd, LPARAM lp) -> BOOL {
                        auto* out =
                            reinterpret_cast<std::vector<Candidate>*>(lp);
                        wchar_t cls[40] = {};
                        GetClassNameW(hwnd, cls, 39);
                        if (wcsstr(cls, L"Ghost") ||
                            wcsstr(cls, L"Island")) {
                            return TRUE;  // UWP 幽灵窗
                        }
                        // 托盘回调消息窗（微信 WxTrayIconMessageWindow 等）
                        // 尺寸往往比主窗口还大却只是消息接收器，必须排除
                        if (wcsstr(cls, L"TrayIconMessage")) return TRUE;
                        if (IsShellSystemClass(hwnd)) return TRUE;
                        RECT rc{};
                        if (!GetWindowRect(hwnd, &rc)) return TRUE;
                        const long w = rc.right - rc.left;
                        const long h = rc.bottom - rc.top;
                        if (w <= 0 || h <= 0) return TRUE;  // 无界面消息窗
                        const LONG_PTR ex =
                            GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
                        Candidate c;
                        c.hwnd = hwnd;
                        c.visible = IsWindowVisible(hwnd) != FALSE;
                        c.tool = (ex & WS_EX_TOOLWINDOW) != 0 &&
                                 (ex & WS_EX_APPWINDOW) == 0;
                        wchar_t title[128] = {};
                        GetWindowTextW(hwnd, title, 127);
                        c.hasTitle = title[0] != L'\0';
                        c.area = w * h;
                        out->push_back(c);
                        return TRUE;
                    },
                    reinterpret_cast<LPARAM>(&cands));
            } while (Thread32Next(tsnap, &te));
        }
        CloseHandle(tsnap);
    }

    // 先筛出“主窗口形态”的窗口：这就是要打开的全部窗口集合。
    std::vector<HWND> mains;
    for (const Candidate& c : cands) {
        if (c.tool) continue;
        if (IsMainShapeWindow(c.hwnd)) mains.push_back(c.hwnd);
    }

    // 没有任何主窗口形态（纯后台/消息窗/极小辅助窗）：回退旧版评分唤起，
    // 避免遗漏个别特殊情况。
    if (mains.empty()) {
        auto ScoreOf = [](const Candidate& c) -> long {
            long sc = 0;
            if (!c.tool) sc += 1000;
            if (c.hasTitle) sc += 100;
            if (c.visible) sc += 10;
            sc += std::min(c.area / 10000L, 100L);
            return sc;
        };
        HWND best = nullptr;
        long bestScore = -1;
        for (const Candidate& c : cands) {
            const long sc = ScoreOf(c);
            if (sc > bestScore) {
                bestScore = sc;
                best = c.hwnd;
            }
        }
        if (best) {
            // 托盘驻留应用不区分 Qt/非 Qt：统一走托盘图标触发，
            // 由应用自己的托盘处理器打开窗口；绝不直接 ShowWindow/SC_RESTORE。
            if (item.trayMarked && !pids.empty()) {
                if (!g_skipTrayTriggerOnce) {
                    TrayIconTriggerAsync(s, item.displayName, pids, idx);
                    NotifyTopBarFocus(nullptr);  // 异步托盘触发：让顶栏重读当前前台
                } else {
                    Logf(L"托盘触发失败：%ls 不再外部显示窗口（避免影子窗口）",
                         item.displayName.c_str());
                }
                return;
            }
            if (IsIconic(best)) {
                DWORD_PTR dummy = 0;
                SendMessageTimeoutW(best, WM_SYSCOMMAND, SC_RESTORE, 0,
                                    SMTO_ABORTIFHUNG | SMTO_BLOCK, 500,
                                    &dummy);
                ForceForegroundWindow(best);
                NotifyTopBarFocus(best);
                Logf(L"恢复任务栏窗口：%ls", item.displayName.c_str());
                return;
            }
            if (!IsWindowVisible(best)) {
                ShowWindow(best, SW_SHOW);
                ForceForegroundWindow(best);
                NotifyTopBarFocus(best);
                Logf(L"唤起托盘应用主窗口：%ls", item.displayName.c_str());
                return;
            }
        }
        if (!pids.empty() && item.trayMarked) {
            Logf(L"托盘应用无可唤起窗口（纯后台驻留）：%ls",
                 item.displayName.c_str());
            return;
        }
        // 非托盘条目：pids 里可能只是应用退出后残留的辅助进程
        // （网易云音乐主进程退出后只剩 --type=renderer），不能据此认为
        // 应用仍在运行，点击必须重新启动。
        LaunchItem(s, idx);
        return;
    }

    // 托盘驻留应用（无论窗口是否 Qt、是否隐藏/可见）：不做任何外部窗口操作。
    // 到这里只可能是托盘触发已经失败后的回退路径；直接放弃，避免影子窗口。
    if (item.trayMarked && !pids.empty()) {
        Logf(L"托盘触发失败：%ls 不再外部显示窗口（避免影子窗口）",
             item.displayName.c_str());
        return;
    }

    // 打开全部主窗口：最小化的走 SC_RESTORE（任务栏语义），
    // 完全隐藏的非托盘窗口直接显示。
    int restored = 0;
    for (HWND w : mains) {
        if (!IsWindow(w) || IsCloaked(w)) continue;
        if (IsIconic(w)) {
            DWORD_PTR dummy = 0;
            SendMessageTimeoutW(w, WM_SYSCOMMAND, SC_RESTORE, 0,
                                SMTO_ABORTIFHUNG | SMTO_BLOCK, 500,
                                &dummy);
            ++restored;
        } else if (!IsWindowVisible(w)) {
            ShowWindow(w, SW_SHOW);
            ++restored;
        }
    }

    // 选一个主窗口做焦点窗口（不抢的话用户可能以为没反应），并把该应用
    // 的全部主窗口整组带到最前：只调 ForceForegroundWindow 是不够的，
    // 它只抬 target 自己，钉钉的另一个主窗仍会留在 Edge 之下。
    HWND target = PickMainWindow(mains);
    if (!target) {
        for (HWND w : mains) {
            if (IsWindow(w) && IsWindowVisible(w) && !IsIconic(w)) {
                target = w;
                break;
            }
        }
    }
    if (!target && !mains.empty()) target = mains.front();
    if (target) {
        BringAppWindowGroupToFront(mains, target);
        NotifyTopBarFocus(target);
        Logf(L"打开全部窗口：%ls（共 %zu 个，恢复 %d 个）",
             item.displayName.c_str(), mains.size(), restored);
    } else {
        Logf(L"打开全部窗口：%ls（共 %zu 个，无法聚焦）",
             item.displayName.c_str(), mains.size());
    }
}

// 用 Dock 已经在维护的 item.windows 直接打开应用全部窗口：恢复最小化/隐藏的
// 主窗口，再把整组带到最前。**不重新枚举进程/线程窗口**。
//
// 为什么单拎出来：WakeTrayOnlyApp 会对每个 pid 建 TH32CS_SNAPTHREAD 快照并
// 遍历其全部线程窗口，Chromium 系（Edge 十几个进程、上千个线程）实测要
// 700ms+；而这里只做几次 IsWindow/ShowWindow，个位数毫秒。滑动切换的每一次
// 落定都走这条快路径，与"点图标"同速。
//
// 返回 false = item.windows 里没有"主窗口形态"的窗口（全隐藏/纯托盘/只剩辅助
// 小窗），调用方再交给 WakeTrayOnlyApp 做隐藏窗口枚举/托盘触发/启动兜底。
bool OpenKnownWindowsOfItem(AppState& s, size_t idx) {
    if (idx >= s.items.size()) return false;
    DockItem& item = s.items[idx];
    std::vector<HWND> mains;
    for (HWND w : item.windows) {
        if (IsWindow(w) && IsMainShapeWindow(w)) mains.push_back(w);
    }
    if (mains.empty()) return false;

    int restored = 0;
    for (HWND w : mains) {
        if (!IsWindow(w) || IsCloaked(w)) continue;
        if (IsIconic(w)) {
            DWORD_PTR dummy = 0;
            SendMessageTimeoutW(w, WM_SYSCOMMAND, SC_RESTORE, 0,
                                SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &dummy);
            ++restored;
        } else if (!IsWindowVisible(w)) {
            ShowWindow(w, SW_SHOW);
            ++restored;
        }
    }

    // 把该应用的全部主窗口整组带到最前（内部先激活 target，再把其余主窗插到
    // target 下方）。只 SetForegroundWindow 的话同进程的其它主窗 Z 序不动 ——
    // 钉钉会出现“一个窗口在 Edge 之上、另一个还在 Edge 之下”。
    HWND target = PickMainWindow(mains);
    if (!target) {
        for (HWND w : mains) {
            if (IsWindow(w) && IsWindowVisible(w) && !IsIconic(w)) {
                target = w;
                break;
            }
        }
    }
    if (!target && !mains.empty()) target = mains.front();
    if (target) {
        BringAppWindowGroupToFront(mains, target);
        NotifyTopBarFocus(target);
    }
    Logf(L"打开全部窗口：%ls（共 %zu 个，恢复 %d 个）", item.displayName.c_str(),
         mains.size(), restored);
    return true;
}

void ToggleFocusOrLaunch(AppState& s, size_t idx, bool iconClick) {
    SetFrameCadence(s, true);  // 空闲已停帧：点击反馈（圆点/悬停态）需要帧
    if (idx >= s.items.size()) return;
    DockItem& item = s.items[idx];

    // 点击被挂起的应用 = 用户要切过去：先恢复，否则随后的
    // SendMessageTimeout(SC_RESTORE)/SetForegroundWindow 都会打空，
    // 托盘触发也会因为应用处理不了消息而落空。
    if (!EnsureAppResumedForInteraction(s, item.key)) {
        Logf(L"切换已取消：%ls 仍处于挂起状态且恢复失败",
             item.displayName.c_str());
        return;
    }

    // 点击 Dock 图标：托盘图标驻留应用按“有没有打开的窗口”分两种语义 ——
    //   1) 存在未最小化的打开窗口：最小化全部打开的窗口（任务栏切换语义）；
    //   2) 一个未最小化窗口都没有（全部最小化/隐藏、纯托盘驻留）：
    //      等价于点击它的系统托盘图标，由应用自己的托盘处理器决定如何
    //      恢复/显示窗口（微信/钉钉等左键托盘 = 切换主窗）。
    // 关键：第 1 种语义只在“它已经是当前聚焦应用”时成立。旧实现只要
    // 有可见窗口就最小化，导致 Edge 在前台时点钉钉图标会把钉钉窗口收走，
    // 而不是聚焦它。这里与普通应用共用 AppOwnsForeground（顶栏目标 +
    // 系统前台）判断：不是聚焦应用就落到下面的聚焦路径。
    // 托盘应用在第二种情况下绝不由 Dock 代做 SC_RESTORE / SW_SHOW：
    // 外部窗口操作会与应用内部状态不同步（应用仍认为窗口是隐藏的），
    // 也会绕过托盘单击的应用自定义行为（切换/呼出面板等）。
    if (iconClick && item.trayMarked) {
        if (AppOwnsForeground(item)) {
            bool minimizedAny = false;
            for (HWND w : item.windows) {
                if (!IsWindow(w) || !IsWindowVisible(w) || IsIconic(w)) continue;
                if (IsCloaked(w)) continue;
                ShowWindow(w, SW_MINIMIZE);
                minimizedAny = true;
            }
            if (minimizedAny) {
                Logf(L"最小化：%ls", item.displayName.c_str());
                s.needsRedraw = true;
                return;
            }
        }
        // 不是当前聚焦应用（或已没有可最小化的窗口）：继续走下面的
        // 聚焦路径 —— 主窗口可见时整组带到前台，全部隐藏时走托盘触发。
        // 不再在这里直接 return，否则“点后台托盘应用图标 = 聚焦”永远失效。
    }

    // 应用已在前台：点击 = 最小化该应用全部可见窗口（保留原有切换语义）。
    // 已聚焦的托盘应用在上方就已返回；未聚焦的托盘应用与普通应用一样，
    // 走到这里时 AppOwnsForeground 为假，继续走下面的聚焦路径。
    if (AppOwnsForeground(item)) {
        bool minimizedAny = false;
        for (HWND w : item.windows) {
            if (IsWindow(w) && IsWindowVisible(w) && !IsIconic(w)) {
                ShowWindow(w, SW_MINIMIZE);
                minimizedAny = true;
            }
        }
        if (minimizedAny) {
            Logf(L"最小化：%ls", item.displayName.c_str());
            s.needsRedraw = true;
            return;
        }
        // 应用窗口已经全部最小化/隐藏（例如点击后正处于“桌面无其他窗口”的
        // 隐藏态）：此时不应返回空操作，继续走下方恢复路径，让再次点击
        // Dock 图标能把隐藏/最小化的窗口重新打开。
    }

    // 显式窗口操作（右键菜单「打开全部窗口 / 最小化所有窗口」与未聚焦
    // 应用/托盘应用的点图标聚焦）：item.windows 只含可见顶层窗口
    // （EnumAppWindowProc 过滤），隐藏的 Qt 自绘主窗（“看得见点不动”的
    // 影子窗口风险）不在集合内；完全没有可操作窗口时仍交给
    // WakeTrayOnlyApp 做托盘触发/启动兜底。

    // 优先用 Dock 已收集的顶层窗口（item.windows 已包含 UWP 的
    // ApplicationFrameWindow 等真实应用窗口），一次性恢复全部“主窗口形态”
    // 的窗口并整组带到最前；没有再交给 WakeTrayOnlyApp 兜底。
    if (OpenKnownWindowsOfItem(s, idx)) {
        s.needsRedraw = true;
        return;
    }

    // item.windows 里没有可打开的主窗口形态（全隐藏/纯托盘/仅剩辅助小窗）：
    // 交给 WakeTrayOnlyApp 做隐藏窗口评分/托盘图标触发/启动。
    WakeTrayOnlyApp(s, idx);
    s.needsRedraw = true;
}

// ===== 触控板双指左右滑动：在「当前有窗口/托盘驻留」的应用之间切换 =====
//
// 交互（用户口径）：
//   光标碰到 Dock 栏 → 双指左右滑动 → Dock 自己的白色选中圈（独立光标）沿
//   图标逐个移动 → 手指离开（滚轮事件静默 kSwipeCommitIdleMs）→ 打开选中
//   应用的全部窗口。
//
// 关键：这是**独立光标**，鼠标指针一动不动。早期实现用 SetCursorPos 拖动
// 物理鼠标来"指示"选中项，用户明确否掉了：物理光标有自己的归属（用户手上
// 的鼠标/触控板），Dock 不该抢。选中态完全由 s.swipeIndex + 白色圆角边框
// 表达，绘制见 DrawFrame 的「滑动选中圈」。
//
// 事件来源两条互补路径（与点击同一套兜底思路）：
//   1. 低层鼠标钩子拦截 WM_MOUSEHWHEEL → 投递 kMsgDockSwipe：Dock 是
//      WS_EX_NOACTIVATE 分层窗，贴底空隙/下缘触发条上靠钩子保证收得到；
//   2. 钩子缺失时窗口自身收到的 WM_MOUSEHWHEEL。
//   钩子在时原滚轮消息已被吞掉，两条路径不会重复处理。
//
// 为什么不用 WM_GESTURE：双指平移在 Precision Touchpad 上由系统直接翻译成
// 水平滚轮（WM_MOUSEHWHEEL），传统触控板 Elan/Synaptics 驱动同样如此；
// WM_GESTURE 只覆盖单指/触摸屏的旧式手势，反而收不到双指滑动。

// 「当前存在窗口的应用」：有顶层窗口（含最小化），或托盘驻留（窗口可能被
// 应用自己藏起来，但确实在运行）。只有固定图标、进程没起来的条目不参与
// 切换 —— 滑动选择器只列“已经在跑”的应用，与用户口径一致。
bool SwipeCandidate(const DockItem& it) {
    return !it.key.empty() && (it.hasWindow || it.trayMarked);
}

// 候选集合按 Dock 里的显示顺序（固定区在前，运行区在后），滑动时首尾相接。
std::vector<size_t> SwipeCandidates(const AppState& s) {
    std::vector<size_t> out;
    out.reserve(s.items.size());
    for (size_t i = 0; i < s.items.size(); ++i) {
        if (SwipeCandidate(s.items[i])) out.push_back(i);
    }
    return out;
}

// 首格落点基准：当前悬停项（悬停项不是候选时取它右侧最近的候选）；没有悬停
// 则取离光标最近的一个。之后一律以 swipeIndex 为基准推进，不受悬停漂移影响。
int SwipeAnchorPos(const AppState& s, const std::vector<size_t>& cand) {
    if (s.hoverIndex != static_cast<size_t>(-1)) {
        for (size_t i = 0; i < cand.size(); ++i) {
            if (cand[i] == s.hoverIndex) return static_cast<int>(i);
        }
        for (size_t i = 0; i < cand.size(); ++i) {
            if (cand[i] > s.hoverIndex) return static_cast<int>(i);
        }
        return static_cast<int>(cand.size()) - 1;
    }
    int best = 0;
    float bestDist = 1e9f;
    for (size_t i = 0; i < cand.size(); ++i) {
        const size_t idx = cand[i];
        if (idx >= s.geoms.size()) continue;
        const float d = std::fabs(s.geoms[idx].cx - s.mouseX);
        if (d < bestDist) {
            bestDist = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

// 走一格：dir = +1 向右，-1 向左（候选集合首尾相接）。
// 只改选中下标 —— 物理鼠标不动，选中态由绘制层的白色选中圈表达。
bool SwipeStep(AppState& s, int dir) {
    const std::vector<size_t> cand = SwipeCandidates(s);
    if (cand.size() < 2) return false;
    const int n = static_cast<int>(cand.size());
    int pos = -1;
    for (int i = 0; i < n; ++i) {
        if (cand[static_cast<size_t>(i)] == s.swipeIndex) {
            pos = i;
            break;
        }
    }
    if (pos < 0) pos = SwipeAnchorPos(s, cand);
    pos = ((pos + dir) % n + n) % n;
    s.swipeIndex = cand[static_cast<size_t>(pos)];
    s.needsRedraw = true;
    return true;
}

// 落定：手指抬起（滚轮静默到期）→ 打开选中应用的全部窗口。
// 用 WakeTrayOnlyApp 而不是 ToggleFocusOrLaunch：选择器松手就是「切到这个
// 应用」，不能带上「再点一次最小化」的点击切换语义。
void CommitSwipe(AppState& s) {
    if (!s.swipeActive) return;
    const size_t idx = s.swipeIndex;
    s.swipeActive = false;
    s.swipeIndex = static_cast<size_t>(-1);
    s.swipeAccum = 0;
    s.swipeDropSince = 0;
    s.ptpDiagUntil = GetTickCount64() + 4000;  // 诊断：抬手后 4s 的上报
    KillTimer(s.hwnd, kSwipeTimerId);
    KillTimer(s.hwnd, kSwipeDropTimerId);
    if (idx >= s.items.size() || !SwipeCandidate(s.items[idx])) return;

    // 静默期间光标已被移出 Dock（用户中途放弃/抬手后移开）：不打开任何窗口
    POINT cp{};
    GetCursorPos(&cp);
    if (!s.mouseOverDock && !OnDockPointer(s, cp)) {
        Logf(L"[滑动切换] 取消：光标已离开 Dock（%ls）",
             s.items[idx].displayName.c_str());
        return;
    }

    Logf(L"[滑动切换] 松手选中：%ls → 打开全部窗口",
         s.items[idx].displayName.c_str());
    // 快路径优先：只用 Dock 已收集的 item.windows（个位数毫秒）；Edge 这类
    // 多进程应用在 WakeTrayOnlyApp 的线程窗口枚举里要 700ms+，用户观感就是
    // "切 Edge 明显比点图标慢"。只有没有主窗口形态时才回到那条慢路径。
    const ULONGLONG t0 = GetTickCount64();
    if (EnsureAppResumedForInteraction(s, s.items[idx].key)) {
        if (!OpenKnownWindowsOfItem(s, idx)) {
            WakeTrayOnlyApp(s, idx);
        }
        Logf(L"[滑动切换] 切换耗时 %llums（%ls）",
             static_cast<unsigned long long>(GetTickCount64() - t0),
             s.items[idx].displayName.c_str());
    } else {
        Logf(L"[滑动切换] 取消：%ls 仍处于挂起状态且恢复失败",
             s.items[idx].displayName.c_str());
    }
    s.needsRedraw = true;
    SetFrameCadence(s, true);
}

// 放弃选取（点击/菜单/全屏让位/光标离开 Dock 等其它交互抢先时调用）：
// 不打开任何窗口。
void CancelSwipe(AppState& s) {
    if (!s.swipeActive) return;
    s.swipeActive = false;
    s.swipeIndex = static_cast<size_t>(-1);
    s.swipeAccum = 0;
    s.swipeSawContact = false;
    s.swipeDropSince = 0;
    KillTimer(s.hwnd, kSwipeTimerId);
    KillTimer(s.hwnd, kSwipeDropTimerId);
    Logf(L"[滑动切换] 取消选取（未打开任何窗口）");
    s.needsRedraw = true;
    SetFrameCadence(s, true);  // 选中圈要擦掉
}

// 水平滚轮处理（钩子 kMsgDockSwipe 与窗口 WM_MOUSEHWHEEL 共用）。
// delta 正负由触控板驱动 + 「自然滚动」设置决定，方向反了就设注册表
// Dock\SwipeInvert=1（见 s.swipeInvert）。
void HandleSwipeWheel(AppState& s, int delta) {
    if (delta == 0) return;
    // 拖拽重排/左键按住中不抢：那套手势有自己的光标语义
    if (s.dragPhase != DockDragPhase::None || s.leftBtnDown) return;
    if (s.fullscreenActive || s.menuOpen) return;

    POINT cp{};
    GetCursorPos(&cp);
    // 「鼠标触碰到 Dock 栏」才接管（毛玻璃本体 ∪ 下缘触发条，与悬停同口径）；
    // 滑动进行中后续事件一律继续处理（光标正被带着走，仍在区内）。
    const bool onDock = s.swipeActive || s.mouseOverDock ||
                        s.mouseInside || OnDockPointer(s, cp);
    if (!onDock) return;
    // 收起态不接管：图标还在屏幕外，选中项会让光标飞到看不见的位置
    if (!s.swipeActive && s.collapseOffset > 1.0f) return;
    if (SwipeCandidates(s).size() < 2) return;

    // 自然滚动下双指右滑给负 delta，取反后「手指往右 = 选中项往右」
    const int dirSign = s.swipeInvert ? 1 : -1;
    s.swipeAccum += dirSign * delta;
    int steps = 0;
    int sign = 0;
    while (s.swipeAccum >= kSwipeStepDelta && steps < kSwipeMaxStepsPerEvent) {
        s.swipeAccum -= kSwipeStepDelta;
        ++steps;
        sign = 1;
    }
    while (s.swipeAccum <= -kSwipeStepDelta && steps < kSwipeMaxStepsPerEvent) {
        s.swipeAccum += kSwipeStepDelta;
        ++steps;
        sign = -1;
    }
    if (steps > 0) {
        // 跨过多个阈值只按最后方向推进（避免一次事件里来回抵消后跳错方向）
        for (int i = 0; i < steps; ++i) {
            if (!SwipeStep(s, sign)) return;
        }
        if (!s.swipeActive) {
            s.swipeActive = true;
            // 本次选取开始时手指一定在板上（滚动事件就是它产生的）；但若
            // 接触上报还没到，就用最近一次已知的接触数作为初始判断。
            s.swipeSawContact = s.ptpContacts > 0;
            s.swipeSilentLogged = false;
            s.ptpDiagLines = 0;  // 每次选取一份独立的上报记录（诊断用）
            // 接触数基准：两指手势从 >=2 开始；起点就报 1 的设备也留出下降空间
            s.swipeMaxContacts = s.ptpContacts > 0 ? s.ptpContacts : 1;
            s.swipeDropSince = 0;
            // 抬手基准：起手时手指一定在板上（滚动事件就是它产生的），先用
            // 当前采样值垫底，避免第一帧到达之前抬手时基准还是 0。
            s.swipeTipsSeen = s.ptpTips > 0 ? s.ptpTips : 0;
            KillTimer(s.hwnd, kSwipeDropTimerId);
            Logf(L"[滑动切换] 开始：delta=%d 方向=%d 候选=%zu 项 接触=%d",
                 delta, sign, SwipeCandidates(s).size(), s.ptpContacts);
        }
        SetFrameCadence(s, true);  // 空闲已停帧：选中圈要重绘
    } else if (!s.swipeActive) {
        return;  // 还没走满一格、也没在选取中：无事可做
    }
    // 兜底：拿不到触摸板接触状态时，静默 s.swipeCommitMs 才落定。
    // 有接触上报时这个定时器到点也不会落定，只记一条日志（见 WM_TIMER）。
    s.ptpDiagUntil = GetTickCount64() + 4000;  // 诊断窗口：抬手帧记录
    KillTimer(s.hwnd, kSwipeTimerId);
    SetTimer(s.hwnd, kSwipeTimerId,
             static_cast<UINT>(s.swipeCommitMs), nullptr);
}

// ===== 触控板接触状态（RawInput HID）：给「抬手」一个真正的依据 =====
//
// 为什么需要它：双指滑动结束时系统不发任何"手势结束"消息。之前用「多久没有
// 滚轮事件」当抬手，两个方向都判错 —— 手指停在板上（事件偶尔静默）会被当成
// 抬手，而手指按着不动（事件一直静默）又会一直不落定。用户的要求是
// 「离开触摸板才确认，不抬手永远不确认」，这必须知道接触状态本身。
//
// Precision Touchpad 的 HID 报告里就有 Contact Count（usage page 0x0D /
// usage 0x54，本机 ASUS ASCP1200 是 report ID 0x54、4 bit、在顶层集合）。
// 用 RawInput 的 RIDEV_INPUTSINK 订阅 usage 0x0D/0x05，Dock 这种永不获得
// 焦点的分层窗也能在后台收到报告：接触数 > 0 = 手指按着，报告变成 0 = 抬手。
// 只有"0"才落定；不抬手无论等多久都不落定。
//
// 没有 PTP（外接鼠标/触摸屏/订阅失败）时退回静默兜底（kSwipeCommitIdleMs），
// 功能不至于彻底失效。
struct PtpContactInput {
    HANDLE device = nullptr;             // 已缓存的 PTP 设备（RawInput hDevice）
    PHIDP_PREPARSED_DATA preparsed = nullptr;
    bool subscribed = false;             // RegisterRawInputDevices 成功
    bool sawReport = false;              // 收到过能解析出 Contact Count 的报告
};
PtpContactInput g_ptp;

// 订阅触摸板的 HID 输入报告（后台接收）。失败不致命：退回静默兜底。
bool SubscribePtpContactInput(HWND hwnd) {
    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x0D;  // Digitizer
    rid.usUsage = 0x05;      // Touch Pad
    // INPUTSINK：没有焦点也要收（Dock 是 WS_EX_NOACTIVATE，永不激活）
    rid.dwFlags = RIDEV_INPUTSINK;
    rid.hwndTarget = hwnd;
    g_ptp.subscribed = RegisterRawInputDevices(&rid, 1, sizeof(rid)) != FALSE;
    Logf(L"[滑动切换] 触摸板接触上报订阅：%ls（RegisterRawInputDevices err=%lu）",
         g_ptp.subscribed ? L"OK" : L"FAIL", GetLastError());
    return g_ptp.subscribed;
}

// 按设备缓存 preparsed data（RIDI_PREPARSEDDATA 由调用方分配缓冲）
PHIDP_PREPARSED_DATA PreparsedForDevice(HANDLE dev) {
    if (!dev) return nullptr;
    if (g_ptp.device == dev) return g_ptp.preparsed;
    UINT bytes = 0;
    if (GetRawInputDeviceInfoW(dev, RIDI_PREPARSEDDATA, nullptr, &bytes) != 0 ||
        bytes == 0) {
        return nullptr;
    }
    auto* pp = static_cast<PHIDP_PREPARSED_DATA>(std::malloc(bytes));
    if (!pp) return nullptr;
    if (GetRawInputDeviceInfoW(dev, RIDI_PREPARSEDDATA, pp, &bytes) != bytes) {
        std::free(pp);
        return nullptr;
    }
    HIDP_CAPS caps{};
    if (HidP_GetCaps(pp, &caps) != HIDP_STATUS_SUCCESS || caps.UsagePage != 0x0D ||
        caps.Usage != 0x05) {
        std::free(pp);  // 不是触摸板（触摸屏等）→ 不接管
        return nullptr;
    }
    if (g_ptp.preparsed) std::free(g_ptp.preparsed);
    g_ptp.device = dev;
    g_ptp.preparsed = pp;
    return pp;
}

// 数"有多少根手指真的落在板上"：PTP 每根手指一个 Link Collection，集合里
// 有 Tip Switch（button usage 0x42）——手指一抬起它立刻清零，比 Contact
// Count 准（本机 Contact Count 在抬手后仍停在 1）。返回 -1 = 这台设备没有
// 按钮类字段可用。
int CountTipSwitches(PHIDP_PREPARSED_DATA pp, const BYTE* report, UINT len) {
    int down = 0;
    bool anyCap = false;
    USAGE usages[16];
    for (USHORT link = 1; link <= 12; ++link) {
        ULONG count = 16;  // HidP_GetUsages 的 UsageLength 是 ULONG
        const NTSTATUS st = HidP_GetButtons(
            HidP_Input, 0x0D, link, usages, &count, pp,
            const_cast<PCHAR>(reinterpret_cast<const char*>(report)), len);
        if (st != HIDP_STATUS_SUCCESS) continue;
        anyCap = true;
        for (ULONG i = 0; i < count; ++i) {
            if (usages[i] == 0x42) ++down;  // Tip Switch：手指落下
        }
    }
    return anyCap ? down : -1;
}

// 一次接触采样：contacts = Contact Count，tips = 落在板上的手指数
// （Tip Switch 断言数；-1 = 该设备没有按钮字段）。判定顺序：
//   1. tips == 0 且本次选取期间见过手指落下 → 抬手（最准，立即落定）
//   2. contacts == 0 → 抬手（标准 PTP 的归零帧）
//   3. tips 不可用 → 退回"接触数自峰值下降并稳定 kSwipeDropConfirmMs"
void OnPtpContactSample(AppState& s, int contacts, int tips) {
    const int prevContacts = s.ptpContacts;
    const int prevTips = s.ptpTips;
    s.ptpContacts = contacts;
    s.ptpTips = tips;
    if (contacts > 0) s.swipeSawContact = true;
    if (tips > 0) s.swipeTipsSeen = std::max(s.swipeTipsSeen, tips);
    if (contacts != prevContacts || tips != prevTips) {
        Logf(L"[滑动切换] 采样：接触数 %d → %d，手指 %d → %d", prevContacts,
             contacts, prevTips, tips);
    }
    if (!s.swipeActive) return;

    // 1) Tip Switch 全部抬起 = 手指离开触摸板（唯一不靠猜的抬手信号）
    if (tips == 0 && s.swipeTipsSeen > 0) {
        Logf(L"[滑动切换] 手指全部抬起（Tip Switch 0，峰值 %d 指）→ 落定",
             s.swipeTipsSeen);
        CommitSwipe(s);
        return;
    }
    // 2) 接触数归零
    if (contacts == 0) {
        Logf(L"[滑动切换] 手指离开触摸板（接触 0）→ 落定");
        CommitSwipe(s);
        return;
    }
    // 3) 没有 Tip Switch 字段才退回接触数下降（见 kSwipeDropConfirmMs 注释）
    if (s.swipeTipsSeen > 0) return;
    // 出现更高的接触数：峰值上移，撤销进行中的"下降"
    if (contacts > s.swipeMaxContacts) {
        s.swipeMaxContacts = contacts;
        s.swipeDropSince = 0;
        KillTimer(s.hwnd, kSwipeDropTimerId);
        return;
    }
    // 低于峰值：可能是抬手，也可能只是驱动抖动（实测滑动中会 2→1→2）。
    // 第一次看到时起算，确认窗口内没回到峰值才落定。
    if (contacts < s.swipeMaxContacts) {
        if (s.swipeDropSince == 0) {
            s.swipeDropSince = GetTickCount64();
            KillTimer(s.hwnd, kSwipeDropTimerId);
            SetTimer(s.hwnd, kSwipeDropTimerId,
                     static_cast<UINT>(kSwipeDropConfirmMs), nullptr);
        }
        return;
    }
    // 回到峰值：撤销下降（刚才只是抖动）
    if (s.swipeDropSince != 0) {
        s.swipeDropSince = 0;
        KillTimer(s.hwnd, kSwipeDropTimerId);
        Logf(L"[滑动切换] 接触数回到峰值 %d → 撤销下降（抖动，不落定）",
             s.swipeMaxContacts);
    }
}

// WM_INPUT：从 RAWHID 里取 Contact Count（只认触摸板设备）
void HandlePtpRawInput(AppState& s, LPARAM lParam) {
    if (!g_ptp.subscribed) return;
    const HRAWINPUT raw = reinterpret_cast<HRAWINPUT>(lParam);
    UINT size = 0;
    // 注意：pData=NULL 的这次调用成功时返回值就是 0（只回填大小），不能用
    // 返回值判断失败 —— 只认 size；真正的校验在第二次调用的 got==size。
    GetRawInputData(raw, RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER));
    if (size == 0 || size > 256) return;  // 触摸板报告 43 字节，超长的忽略
    BYTE buf[256];
    const UINT got =
        GetRawInputData(raw, RID_INPUT, buf, &size, sizeof(RAWINPUTHEADER));
    if (got == 0 || got != size) return;
    auto* ri = reinterpret_cast<RAWINPUT*>(buf);
    if (ri->header.dwType != RIM_TYPEHID) return;
    const RAWHID& hid = ri->data.hid;
    if (hid.dwSizeHid == 0 || hid.dwCount == 0) return;
    PHIDP_PREPARSED_DATA pp = PreparsedForDevice(ri->header.hDevice);
    if (!pp) return;
    for (DWORD k = 0; k < hid.dwCount; ++k) {
        // bRawData 是 const BYTE*：HidP 的 Report 参数要可写指针，但函数不会
        // 修改报告内容，这里只做去 const。
        BYTE* report = const_cast<BYTE*>(hid.bRawData) +
                       static_cast<size_t>(k) * hid.dwSizeHid;
        ULONG contacts = 0;
        // linkCollection=0：Contact Count 在顶层集合（见 probe_ptp_hid 输出）
        const NTSTATUS st =
            HidP_GetUsageValue(HidP_Input, 0x0D, 0, 0x54, &contacts, pp,
                               reinterpret_cast<PCHAR>(report),
                               hid.dwSizeHid);

        // 诊断：滑动选取期间把每帧上报记一行 —— 抬手到底有没有 Contact
        // Count=0 那一帧，只能靠这份记录回答（本机实测从不报 0，抬手只到 1）。
        // 限频 100ms、每次选取最多 80 行，避免刷爆日志。
        const ULONGLONG now = GetTickCount64();
        if ((s.swipeActive || now < s.ptpDiagUntil) && s.ptpDiagLines < 80 &&
            now - s.ptpDiagLastLog >= 100) {
            s.ptpDiagLastLog = now;
            ++s.ptpDiagLines;
            Logf(L"[接触] id=0x%02X size=%u parse=%ls contact=%ld "
                 L"bytes=%02X %02X %02X %02X %02X %02X",
                 report[0], hid.dwSizeHid,
                 st == HIDP_STATUS_SUCCESS ? L"ok" : L"FAIL",
                 st == HIDP_STATUS_SUCCESS ? static_cast<long>(contacts) : -1L,
                 report[0], report[1], report[2], report[3], report[4],
                 report[5]);
        }

        if (st != HIDP_STATUS_SUCCESS) continue;
        g_ptp.sawReport = true;
        // Tip Switch 落在板上 = 手指真的按着；抬起即清零（抬手的最准信号）
        OnPtpContactSample(s, static_cast<int>(contacts),
                           CountTipSwitches(pp, report, hid.dwSizeHid));
    }
}

void CloseAllWindowsOf(DockItem& item) {
    int sent = 0;
    for (HWND w : item.windows) {
        if (IsWindow(w)) {
            PostMessageW(w, WM_CLOSE, 0, 0);
            ++sent;
        }
    }
    Logf(L"关闭 %ls 的 %d 个窗口", item.displayName.c_str(), sent);
}

void TogglePinByKey(AppState& s, const DockItem& item) {
    // 已固定：按解析 key 反查删除（兼容 lnk 固定来源）。
    // 名称合并条目 key 是运行 exe，要用 pinKey 反查固定项的启动器 key，
    // 否则会把运行 exe 当成“未固定”再插一条，导致取消固定失败/重复固定。
    const std::wstring want = PinLookupKeyFor(item);
    size_t removeAt = SIZE_MAX;
    for (size_t i = 0; i < s.pins.size(); ++i) {
        PinDescriptor d = DescribePin(s.pins[i]);
        if (d.key == want) {
            removeAt = i;
            break;
        }
    }
    if (removeAt != SIZE_MAX) {
        s.pins.erase(s.pins.begin() + static_cast<long>(removeAt));
        Logf(L"取消固定：%ls", item.displayName.c_str());
    } else {
        s.pins.push_back(item.launchPath);
        Logf(L"固定：%ls（%ls）", item.displayName.c_str(),
             item.launchPath.c_str());
    }
    ClearPinCache();
    SaveConfig(s);
    RefreshItems(s);
    EnsureWindowSize(s);
    s.needsRedraw = true;
}

void HideTrayItem(AppState& s, const DockItem& item) {
    HiddenAppEntry entry;
    entry.key = NormalizePath(item.key);
    entry.name = TrimText(item.displayName.empty() ? DisplayNameForKey(entry.key)
                                                   : item.displayName);
    // 名称里的制表符/换行会破坏一行一条的配置文件格式
    for (auto& ch : entry.name) {
        if (ch == L'\t' || ch == L'\r' || ch == L'\n') ch = L' ';
    }
    entry.nameLower = ToLower(entry.name);
    bool duplicate = entry.name.empty() && entry.key.empty();
    for (const auto& existing : s.hiddenApps) {
        if ((!entry.key.empty() && existing.key == entry.key) ||
            (!entry.nameLower.empty() &&
             existing.nameLower == entry.nameLower)) {
            duplicate = true;
            break;
        }
    }
    if (!duplicate) s.hiddenApps.push_back(std::move(entry));
    if (!duplicate && !WriteHiddenAppsConfig(s)) {
        Logf(L"隐藏应用清单写入失败（隐藏仅本次运行生效）：%ls",
             s.hiddenConfigPath.c_str());
    }
    Logf(L"隐藏托盘项：%ls（清单文件 %ls）", item.displayName.c_str(),
         s.hiddenConfigPath.c_str());
    RefreshItems(s);
    EnsureWindowSize(s);
    s.needsRedraw = true;
}

// 固定一个应用（资源管理器拖入 WM_DROPFILES / 启动台拖入 WM_COPYDATA）：
// 校验 .exe/.lnk、解析描述、去重、入库 + 保存 + 刷新布局。
// 返回 true = 已新增固定。
bool PinPathIfNew(AppState& s, const std::wstring& path) {
    const std::wstring lower = ToLower(path);
    const bool acceptable =
        lower.size() > 4 &&
        (lower.rfind(L".exe") == lower.size() - 4 ||
         lower.rfind(L".lnk") == lower.size() - 4);
    if (!acceptable) return false;
    const PinDescriptor d = DescribePin(path);
    for (const auto& existing : s.pins) {
        if (DescribePin(existing).key == d.key) {
            Logf(L"固定请求重复：%ls", path.c_str());
            return false;  // 已固定
        }
    }
    if (s.pins.size() >= 120) {
        Logf(L"固定失败（上限 120）：%ls", path.c_str());
        return false;
    }
    s.pins.push_back(path);
    ClearPinCache();
    SaveConfig(s);
    RefreshItems(s);
    EnsureWindowSize(s);
    RepositionDock(s, true);
    Logf(L"固定：%ls", path.c_str());
    return true;
}

// ============================== 固定区拖拽重排 ==============================
// 启动台/资源管理器拖入 Dock 固定之后，固定区图标支持按住拖动换位：
//   按压（Pressed）→ 超过 kDragThreshold 进入拖拽（Dragging）→
//   布局行内剔除被拖槽、在插入位留空位槽并绘制落位幽灵 →
//   松手后按插入位重排 s.pins 并立即持久化；未超过阈值 = 普通点击。
// 只允许拖动固定区（pinned）图标；运行区图标点击保持原有“按下即触发”。
// 低层钩子只做按钮态采集（kMsgDockDrag 移动/松手信令），全部状态在 UI 线程。

void ApplyDockReorder(AppState& s);  // 按插入位重排 pins + 持久化（定义在下方）
void ResetDockDrag(AppState& s);     // 收尾清理（定义在下方）

size_t FindItemByKey(AppState& s, const std::wstring& key) {
    for (size_t i = 0; i < s.items.size(); ++i) {
        if (s.items[i].key == key) return i;
    }
    return static_cast<size_t>(-1);
}

// 按压：记录按下槽位/坐标，进入 Pressed 态（松手未拖动 = 正常点击）。
// 注意状态以 dragKey 为准而非下标 —— 拖拽期间后台 poll 可能重建 items。
void BeginDockPress(AppState& s, size_t idx, POINT pt) {
    if (idx >= s.items.size()) return;
    // 按下点转屏幕坐标：悬停放大会让窗口展宽/居中（winX 漂移），客户坐标
    // 增量会被放大 —— 屏幕坐标与窗口几何无关，阈值判定才稳定。
    POINT sp = pt;
    ClientToScreen(s.hwnd, &sp);
    s.dragPhase = DockDragPhase::Pressed;
    s.dragPressIdx = static_cast<int>(idx);
    s.dragKey = s.items[idx].key;
    s.dragPressPt = sp;
    s.dragInsertPos = -1;
    s.dragGhostRect = RectF();
}

// 拖拽推进：Pressed → 超过阈值进入 Dragging；Dragging 持续踢帧，
// 插入位/幽灵槽由每帧布局按物理光标自愈（见 UpdateLayoutOneFrame）。
void ProcessDockDragMove(AppState& s) {
    if (s.dragPhase == DockDragPhase::None) return;
    if (s.dragPhase == DockDragPhase::Pressed) {
        POINT cp{};
        GetCursorPos(&cp);
        const float dx = static_cast<float>(cp.x - s.dragPressPt.x);
        const float dy = static_cast<float>(cp.y - s.dragPressPt.y);
        const float thr = kDragThreshold * s.scale;
        if (dx * dx + dy * dy < thr * thr) return;  // 未达阈值：仍是点击预备
        s.dragPhase = DockDragPhase::Dragging;
        Logf(L"固定区重排：开始拖动 %ls", s.dragKey.c_str());
    }
    s.needsRedraw = true;
    SetFrameCadence(s, true);  // Dragging 期间帧驱动持续运行（见 FrameTick）
}

// 固定项反查 key：正常条目 key 就是固定项解析 key；「按名称并入运行组」的
// 条目 key 是运行组 exe（dingtalk.exe），必须回落到 pinKey（启动器 key），
// 否则它在 s.pins 里查无此键 —— 表现为图标能显示但拖不动 / 无法取消固定。
std::wstring PinLookupKeyFor(const DockItem& item) {
    return item.pinKey.empty() ? item.key : item.pinKey;
}

// 可见固定槽 → s.pins 下标映射：按行序（items 的前 pinCount 个）收集，
// 保证 shown[k] = 行内第 k 个固定条目对应的 pins 下标。
// 名称合并后的条目按 pinKey 反查（见 PinLookupKeyFor），因此同样可重排。
std::vector<size_t> ShownPinIndexList(AppState& s) {
    std::vector<size_t> out;
    for (size_t i = 0; i < s.pinCount && i < s.items.size(); ++i) {
        const std::wstring want = PinLookupKeyFor(s.items[i]);
        for (size_t p = 0; p < s.pins.size(); ++p) {
            if (DescribePin(s.pins[p]).key == want) {
                out.push_back(p);
                break;
            }
        }
    }
    return out;
}

// 松手收尾：拖拽 → 重排并持久化（松手点在 Dock 窗口外 = 取消）；
// 未拖动（Pressed）→ 按原语义执行点击（切换/打开/最小化）。
void ProcessDockDragUp(AppState& s, POINT client) {
    if (s.dragPhase == DockDragPhase::None) return;
    if (s.dragPhase == DockDragPhase::Dragging) {
        const bool inWin = client.y >= 0 && client.y <= s.winH + 2 &&
                           client.x >= 0 && client.x <= s.winW + 2;
        if (inWin) {
            ApplyDockReorder(s);
        } else {
            Logf(L"固定区重排：拖出 Dock 后松手，取消 %ls", s.dragKey.c_str());
        }
    } else {
        // 未超过阈值：普通点击（固定区点击从“按下即触发”延迟到松手，
        // 语义不变；期间 poll 可能重建 items，按 key 反查最新下标）
        const size_t idx = FindItemByKey(s, s.dragKey);
        if (idx != static_cast<size_t>(-1)) {
            ToggleFocusOrLaunch(s, idx, true);
        }
    }
    ResetDockDrag(s);
}

void ResetDockDrag(AppState& s) {
    s.dragPhase = DockDragPhase::None;
    s.dragKey.clear();
    s.dragPressIdx = -1;
    s.dragPressPt = POINT{};
    s.dragCursorX = 0.f;
    s.dragInsertPos = -1;
    s.dragGhostRect = RectF();
    s.needsRedraw = true;
    SetFrameCadence(s, true);
    // 拖拽/点击期间离开事件被抑制（kMsgHookMouse 的“拖拽中不收起”分支）；
    // 收尾时按光标当前位置补判定 —— 人已不在 Dock 则正常收起。
    // 不区分 Dragging/Pressed：普通点击（未超阈值）同样可能在 Dock 外
    // 松手，其离开事件被吞后此前无人补触发（仅对 Dragging 补判定），
    // 造成“点亮应用后 Dock 停留展开、直到下次进/出 Dock 才收起”的滞留
    // （监视器记录为“离开事件丢失”）。一律按当前光标补判定即可覆盖两态。
    POINT cp{};
    GetCursorPos(&cp);
    if (!PointInDockOrStrip(cp)) {
        Logf(L"拖动/点击收尾：光标=(%d,%d) 已不在 Dock，补收起", cp.x, cp.y);
        s.hideRequested = true;
        s.wasOnDock = false;
    }
}

// 按插入位重排 s.pins：s.dragInsertPos 为“删除被拖项后”的可见固定槽序号
// （0..可见固定槽数；等于槽数 = 追加到固定区末尾）。
// 同步重排 orderMap：RefreshItems 按 ordinal 稳定排序，固定区必须随新序走。
void ApplyDockReorder(AppState& s) {
    if (s.dragKey.empty()) return;
    // 被拖条目若是「名称并入运行组」的（key = 运行 exe），按 pinKey 反查固定项；
    // 否则运行 key 在 s.pins 里找不到，拖拽会被当成边缘情况放弃（钉钉拖不动）。
    std::wstring lookupKey = s.dragKey;
    const size_t dragIdx = FindItemByKey(s, s.dragKey);
    if (dragIdx != static_cast<size_t>(-1)) {
        lookupKey = PinLookupKeyFor(s.items[dragIdx]);
    }
    size_t src = static_cast<size_t>(-1);
    for (size_t p = 0; p < s.pins.size(); ++p) {
        if (DescribePin(s.pins[p]).key == lookupKey) {
            src = p;
            break;
        }
    }
    if (src == static_cast<size_t>(-1)) {
        Logf(L"固定区重排：未找到对应固定项（名称合并等边缘情况），放弃 %ls",
             s.dragKey.c_str());
        return;
    }
    const std::vector<size_t> shown = ShownPinIndexList(s);
    int srcSlot = -1;
    for (size_t j = 0; j < shown.size(); ++j) {
        if (shown[j] == src) {
            srcSlot = static_cast<int>(j);
            break;
        }
    }
    if (srcSlot < 0) return;  // 防御：拖拽源必在可见固定槽内（否则上方已放弃）
    int destSlot = s.dragInsertPos;
    if (destSlot < 0) destSlot = srcSlot;
    if (destSlot == srcSlot) return;  // 原位放下：顺序无变化

    // 关键映射：destSlot 是“删除被拖项后”的可见槽序号，而 shown 按含被拖项的
    // 行序收集（被拖项自己占一个行槽）。目标在被拖项右侧时直接取
    // shown[destSlot] 会整体前移一位 —— 即“向右拖动总落在释放位前一位”的根因。
    int rowOrd = destSlot;
    if (destSlot >= srcSlot) ++rowOrd;  // 被拖项占据的行槽：向右目标 +1 还原

    // 目标锚点（删除 src 后的 pins 下标）：插入到行内第 rowOrd 个固定项之前；
    // rowOrd 超出可见固定槽数时追加到末尾。
    size_t insertAt = s.pins.size() - 1;
    if (rowOrd >= 0 && rowOrd < static_cast<int>(shown.size())) {
        size_t anchor = shown[static_cast<size_t>(rowOrd)];
        if (anchor > src) --anchor;  // 先删 src，锚点下标整体前移一位
        insertAt = anchor;
    }

    const std::wstring moved = s.pins[src];
    s.pins.erase(s.pins.begin() + static_cast<long>(src));
    s.pins.insert(s.pins.begin() + static_cast<long>(insertAt), moved);

    // orderMap 重编：固定区按键位序（与运行区序号可重叠——排序时固定区优先，
    // 但运行组内部相对序不受影响）
    for (size_t j = 0; j < s.pins.size(); ++j) {
        const std::wstring dk = DescribePin(s.pins[j]).key;
        if (!dk.empty()) s.orderMap[dk] = j;
    }
    SaveConfig(s);
    RefreshItems(s);
    EnsureWindowSize(s);
    RepositionDock(s, true);
    Logf(L"固定区重排：%ls → 槽位 %d（共 %zu 项）", s.dragKey.c_str(),
         destSlot, s.pins.size());
}

// ============================== 右键菜单 ==============================

void ResetMenuEntries(AppState& s) {
    s.menuCount = 0;
    for (int i = 0; i < 512; ++i) s.menu[i] = MenuEntry{};
}

int PushMenuEntry(AppState& s, ItemAction action, size_t itemIdx,
                  HWND window) {
    if (s.menuCount >= 512) return kMenuBaseId;
    s.menu[s.menuCount] = MenuEntry{action, itemIdx, window};
    return kMenuBaseId + s.menuCount++;
}

std::wstring WindowTitleForMenu(HWND hwnd) {
    wchar_t buf[128] = {};
    GetWindowTextW(hwnd, buf, 127);
    std::wstring t(buf);
    if (t.size() > 42) t = t.substr(0, 41) + L"…";
    return t.empty() ? L"(无标题窗口)" : t;
}

void ShowItemContextMenu(AppState& s, size_t idx) {
    if (s.menuOpen) return;  // 防止菜单未关闭时重复右键造成嵌套模态循环/卡死
    DockItem& item = s.items[idx];
    // 菜单是模态的（内部还会派发定时器/刷新消息），菜单返回后 s.items 可能
    // 已经重建。应用级开关按 key 快照执行，避免菜单返回后误操作别的条目。
    const std::wstring suspendKey = item.key;
    const std::wstring suspendPinKey = item.pinKey;
    const std::wstring suspendName = item.displayName;
    const bool suspendSupported = IsSuspendAppItem(item);
    const bool suspendExcluded =
        IsSuspendExcluded(s, suspendKey, suspendPinKey);
    // 菜单要读取窗口标题/枚举窗口；被挂起的进程不处理窗口消息，先恢复，
    // 否则右键菜单可能在 GetWindowText 上卡住。恢复失败也继续出菜单。
    EnsureAppResumedForInteraction(s, suspendKey);
    ResetMenuEntries(s);
    HMENU menu = CreatePopupMenu();

    // 窗口操作
    if (item.hasWindow) {
        const bool focused = AppOwnsForeground(item);
        const int actId =
            PushMenuEntry(s, ItemAction::ToggleFocus, idx, nullptr);
        AppendMenuW(menu, MF_STRING, actId,
                    focused ? L"最小化所有窗口" : L"打开全部窗口");
        if (item.windows.size() > 1) {
            HMENU wins = CreatePopupMenu();
            for (HWND w : item.windows) {
                if (!IsWindow(w)) continue;
                const int wid =
                    PushMenuEntry(s, ItemAction::SwitchToWindow, idx, w);
                AppendMenuW(wins, MF_STRING, wid,
                            WindowTitleForMenu(w).c_str());
            }
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(wins),
                        L"切换到窗口");
        }
        const int closeId =
            PushMenuEntry(s, ItemAction::CloseAllWindows, idx, nullptr);
        AppendMenuW(menu, MF_STRING, closeId, L"关闭应用");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    } else if (!item.pinned && !item.trayMarked) {
        // 无窗口、非托盘（理论少见）：直接给出启动入口
        const int runId = PushMenuEntry(s, ItemAction::Launch, idx, nullptr);
        AppendMenuW(menu, MF_STRING, runId, L"打开");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    } else if (!item.hasWindow && item.trayMarked) {
        // 纯托盘驻留：进程级关闭
        const int closeId =
            PushMenuEntry(s, ItemAction::CloseAllWindows, idx, nullptr);
        AppendMenuW(menu, MF_STRING, closeId, L"关闭应用");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }

    // 固定 / 取消固定
    {
        const int pinId = PushMenuEntry(s, ItemAction::TogglePin, idx, nullptr);
        AppendMenuW(menu, MF_STRING, pinId,
                    item.pinned ? L"从 Dock 取消固定" : L"固定到 Dock");
    }

    // 仅托盘驻留项提供隐藏入口
    if (item.trayMarked && !item.pinned) {
        const int hidId =
            PushMenuEntry(s, ItemAction::HideTrayItem, idx, nullptr);
        AppendMenuW(menu, MF_STRING, hidId, L"从 Dock 隐藏此后台程序");
    }

    // 应用级挂起开关：勾选 = 该应用永不自动挂起（如果当前正被挂起，
    // 立即恢复）；取消勾选 = 重新允许“窗口全部最小化/无窗口时挂起”。
    // 系统/套件进程本来就不会被挂起，不显示这个容易误解的开关。
    if (suspendSupported) {
        AppendMenuW(menu,
                    MF_STRING | (suspendExcluded ? MF_CHECKED : MF_UNCHECKED),
                    kMenuToggleSuspendExclude,
                    L"不暂停此应用（仅影响挂起；关闭后仍会清理）");
    }
    if (ServiceGuardInstalled() && IsResidualThirdParty(item)) {
        AppendMenuW(menu, MF_STRING, kMenuRepairServiceStart,
                    L"修复此应用的服务启动类型（需要管理员）");
    }

    // 打开文件位置（固定项有意义：定位到 lnk/exe）
    if (GetFileAttributesW(item.launchPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        const int showId =
            PushMenuEntry(s, ItemAction::ShowInExplorer, idx, nullptr);
        AppendMenuW(menu, MF_STRING, showId, L"打开文件位置");
    }

    // 统一追加空白处右键的全局菜单项：无论点在哪个图标上，都能看到
    // 自动收起开关和退出入口。
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu,
                MF_STRING | (s.autoCollapse ? MF_CHECKED : MF_UNCHECKED),
                kMenuToggleAutoCollapse,
                L"自动收起（光标离开收到底部，触碰下缘展开）");
    AppendMenuW(menu,
                MF_STRING | (s.suspendInactive ? MF_CHECKED : MF_UNCHECKED),
                kMenuToggleSuspend,
                L"后台应用挂起（窗口最小化或无窗口时暂停全部进程，切回恢复）");
    AppendMenuW(menu,
                MF_STRING | (s.residualCleanup ? MF_CHECKED : MF_UNCHECKED),
                kMenuToggleResidualCleanup,
                L"关闭后清理残留进程（固定第三方应用；无窗口且无托盘）");
    AppendMenuW(menu,
                MF_STRING | (s.serviceGuardEnabled ? MF_CHECKED : MF_UNCHECKED),
                kMenuToggleServiceGuard,
                ServiceGuardInstalled()
                    ? L"应用服务守护（关闭后禁用应用私有服务，启动时恢复）"
                    : L"应用服务守护（未安装，点击安装并开启）");
    AppendMenuW(menu, MF_STRING, kMenuManageServiceGuard,
                ServiceGuardInstalled() ? L"卸载应用服务守护"
                                        : L"安装应用服务守护（需要管理员）");
    if (ServiceGuardInstalled()) {
        AppendMenuW(menu, MF_STRING, kMenuRepairServiceGuard,
                    L"修复应用服务守护（重新创建任务）");
    }
    AppendMenuW(menu,
                MF_STRING | (g_logEnabled.load(std::memory_order_relaxed)
                                 ? MF_CHECKED
                                 : MF_UNCHECKED),
                kMenuToggleLog, L"运行日志（记录展开收起诊断）");
    AppendMenuW(menu, MF_STRING, kMenuEditHiddenApps,
                L"编辑隐藏应用清单（删掉名称即可恢复显示）…");
    AppendMenuW(menu,
                MF_STRING | (s.keepTopEnabled ? MF_CHECKED : MF_UNCHECKED),
                kMenuToggleKeepTop, L"保持顶栏");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"退出桌面 Dock");

    POINT pt{};
    GetCursorPos(&pt);
    ForceForegroundWindow(s.hwnd);  // 不能只 SetForegroundWindow：NOACTIVATE 窗口易被前台锁拦截，菜单可能不来
    s.menuOpen = true;  // 菜单期间保持展开（避免光标移至菜单即被收起）
    const int cmd = TrackPopupMenu(menu,
                                   TPM_RETURNCMD | TPM_RIGHTBUTTON |
                                       TPM_NONOTIFY | TPM_LEFTALIGN |
                                       TPM_BOTTOMALIGN,
                                   pt.x, pt.y, 0, s.hwnd, nullptr);
    s.menuOpen = false;
    PostMessageW(s.hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);

    // 全局菜单项（与空白处右键一致）
    if (cmd == kMenuToggleAutoCollapse) {
        s.autoCollapse = !s.autoCollapse;
        if (!s.autoCollapse) s.hideRequested = false;  // 关闭即展开
        SaveConfig(s);
        Logf(s.autoCollapse ? L"自动收起：开启" : L"自动收起：关闭");
        // 顶栏联动即时生效：关闭自动收起 → 顶栏恢复默认桌面层；开启 → 按当前态同步
        SyncTopBarDockState(s, true);
        // 「保持顶栏」模式：自动收起开关决定 Dock 高度带是否预留
        // （常驻可见时让出，收在屏幕外时不让），切换即重算工作区
        UpdateKeepTopWorkArea(s, /*refitMaximized=*/true);
        return;
    }
    if (cmd == kMenuToggleKeepTop) {
        Logf(L"右键菜单：选中「保持顶栏」（当前%s）", s.keepTopEnabled ? L"开启" : L"关闭");
        ToggleKeepTopFromMenu(s);
        return;
    }
    if (cmd == kMenuToggleSuspend) {
        ToggleSuspend(s);
        return;
    }
    if (cmd == kMenuToggleResidualCleanup) {
        ToggleResidualCleanup(s);
        return;
    }
    if (cmd == kMenuToggleServiceGuard) {
        ToggleServiceGuard(s);
        return;
    }
    if (cmd == kMenuManageServiceGuard) {
        ManageServiceGuard(s);
        return;
    }
    if (cmd == kMenuRepairServiceGuard) {
        if (RunGuardHelper(s, L"--install")) {
            s.serviceGuardEnabled = true;
            s.residualCleanup = true;
            SaveConfig(s);
            SeedResidualStartupSweep(s);
            Logf(L"[服务守护] 任务已重建（电池/空闲限制已关闭）");
        }
        return;
    }
    if (cmd == kMenuRepairServiceStart) {
        std::wstring params =
            L"--install --repair-auto \"" + item.key + L"\"";
        if (!item.pinKey.empty()) {
            params += L" --pin \"" + item.pinKey + L"\"";
        }
        if (RunGuardHelper(s, params)) {
            s.serviceGuardEnabled = true;
            s.residualCleanup = true;
            SaveConfig(s);
            Logf(L"[服务守护] 已修复 %ls 的服务启动类型",
                 item.displayName.c_str());
        }
        return;
    }
    if (cmd == kMenuToggleSuspendExclude) {
        ToggleSuspendExclude(s, suspendKey, suspendPinKey, suspendName);
        return;
    }
    if (cmd == kMenuToggleLog) {
        ToggleLogEnabled();
        return;
    }
    if (cmd == kMenuEditHiddenApps) {
        OpenHiddenAppsConfig(s);
        return;
    }
    if (cmd == kMenuExit) {
        Logf(L"用户请求退出");
        DestroyWindow(s.hwnd);
        return;
    }

    if (cmd < kMenuBaseId || cmd - kMenuBaseId >= s.menuCount) return;
    const MenuEntry& e = s.menu[cmd - kMenuBaseId];
    switch (e.action) {
        case ItemAction::ToggleFocus:
            // 菜单是显式窗口操作（“打开全部窗口/最小化所有窗口”），
            // 不套用图标点击的“永远等价于托盘图标”规则。
            ToggleFocusOrLaunch(s, e.itemIndex, false);
            break;
        case ItemAction::SwitchToWindow:
            if (e.window && IsWindow(e.window)) {
                if (e.itemIndex < s.items.size()) {
                    EnsureAppResumedForInteraction(
                        s, s.items[e.itemIndex].key);
                }
                if (IsIconic(e.window)) {
                    // 任务栏语义恢复（等同点击任务栏按钮）
                    DWORD_PTR dummy = 0;
                    SendMessageTimeoutW(e.window, WM_SYSCOMMAND, SC_RESTORE,
                                        0, SMTO_ABORTIFHUNG | SMTO_BLOCK,
                                        500, &dummy);
                }
                ForceForegroundWindow(e.window);
                NotifyTopBarFocus(e.window);
            }
            break;
        case ItemAction::Launch:
            LaunchItem(s, e.itemIndex);
            break;
        case ItemAction::CloseAllWindows:
            RequestCloseByIndex(s, e.itemIndex);
            break;
        case ItemAction::TogglePin:
            TogglePinByKey(s, s.items[e.itemIndex]);
            break;
        case ItemAction::HideTrayItem:
            HideTrayItem(s, s.items[e.itemIndex]);
            break;
        case ItemAction::ShowInExplorer: {
            std::wstring params =
                L"/select,\"" + s.items[e.itemIndex].launchPath + L"\"";
            ShellExecuteW(s.hwnd, L"open", L"explorer.exe", params.c_str(),
                          nullptr, SW_SHOWNORMAL);
            break;
        }
        default:
            break;
    }
    // 空闲已停帧：菜单动作（固定/隐藏/关闭/自动收起切换）可能改变
    // 布局或收起态，踢一帧完成重绘与后续动画
    SetFrameCadence(s, true);
}

void ShowBlankContextMenu(AppState& s) {
    if (s.menuOpen) return;  // 防止菜单未关闭时重复右键造成嵌套模态循环/卡死
    ResetMenuEntries(s);
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu,
                MF_STRING | (s.autoCollapse ? MF_CHECKED : MF_UNCHECKED),
                kMenuToggleAutoCollapse,
                L"自动收起（光标离开收到底部，触碰下缘展开）");
    AppendMenuW(menu,
                MF_STRING | (s.suspendInactive ? MF_CHECKED : MF_UNCHECKED),
                kMenuToggleSuspend,
                L"后台应用挂起（窗口最小化或无窗口时暂停全部进程，切回恢复）");
    AppendMenuW(menu,
                MF_STRING | (s.residualCleanup ? MF_CHECKED : MF_UNCHECKED),
                kMenuToggleResidualCleanup,
                L"关闭后清理残留进程（固定第三方应用；无窗口且无托盘）");
    AppendMenuW(menu,
                MF_STRING | (s.serviceGuardEnabled ? MF_CHECKED : MF_UNCHECKED),
                kMenuToggleServiceGuard,
                ServiceGuardInstalled()
                    ? L"应用服务守护（关闭后禁用应用私有服务，启动时恢复）"
                    : L"应用服务守护（未安装，点击安装并开启）");
    AppendMenuW(menu, MF_STRING, kMenuManageServiceGuard,
                ServiceGuardInstalled() ? L"卸载应用服务守护"
                                        : L"安装应用服务守护（需要管理员）");
    if (ServiceGuardInstalled()) {
        AppendMenuW(menu, MF_STRING, kMenuRepairServiceGuard,
                    L"修复应用服务守护（重新创建任务）");
    }
    AppendMenuW(menu,
                MF_STRING | (g_logEnabled.load(std::memory_order_relaxed)
                                 ? MF_CHECKED
                                 : MF_UNCHECKED),
                kMenuToggleLog, L"运行日志（记录展开收起诊断）");
    AppendMenuW(menu, MF_STRING, kMenuEditHiddenApps,
                L"编辑隐藏应用清单（删掉名称即可恢复显示）…");
    AppendMenuW(menu,
                MF_STRING | (s.keepTopEnabled ? MF_CHECKED : MF_UNCHECKED),
                kMenuToggleKeepTop, L"保持顶栏");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"退出桌面 Dock");

    POINT pt{};
    GetCursorPos(&pt);
    ForceForegroundWindow(s.hwnd);  // 同 ShowItemContextMenu：确保菜单能拿到前台
    s.menuOpen = true;  // 菜单期间保持展开
    const int cmd = TrackPopupMenu(menu,
                                   TPM_RETURNCMD | TPM_RIGHTBUTTON |
                                       TPM_NONOTIFY | TPM_LEFTALIGN,
                                   pt.x, pt.y, 0, s.hwnd, nullptr);
    s.menuOpen = false;
    PostMessageW(s.hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (cmd == kMenuToggleAutoCollapse) {
        s.autoCollapse = !s.autoCollapse;
        if (!s.autoCollapse) s.hideRequested = false;  // 关闭即展开
        SaveConfig(s);
        Logf(s.autoCollapse ? L"自动收起：开启" : L"自动收起：关闭");
        // 顶栏联动即时生效：关闭自动收起 → 顶栏恢复默认桌面层；开启 → 按当前态同步
        SyncTopBarDockState(s, true);
        // 「保持顶栏」模式：自动收起开关决定 Dock 高度带是否预留
        // （常驻可见时让出，收在屏幕外时不让），切换即重算工作区
        UpdateKeepTopWorkArea(s, /*refitMaximized=*/true);
    } else if (cmd == kMenuToggleKeepTop) {
        Logf(L"空白区右键菜单：选中「保持顶栏」（当前%s）",
             s.keepTopEnabled ? L"开启" : L"关闭");
        ToggleKeepTopFromMenu(s);
    } else if (cmd == kMenuToggleSuspend) {
        ToggleSuspend(s);
    } else if (cmd == kMenuToggleResidualCleanup) {
        ToggleResidualCleanup(s);
    } else if (cmd == kMenuToggleServiceGuard) {
        ToggleServiceGuard(s);
    } else if (cmd == kMenuManageServiceGuard) {
        ManageServiceGuard(s);
    } else if (cmd == kMenuRepairServiceGuard) {
        if (RunGuardHelper(s, L"--install")) {
            s.serviceGuardEnabled = true;
            s.residualCleanup = true;
            SaveConfig(s);
            SeedResidualStartupSweep(s);
            Logf(L"[服务守护] 任务已重建（电池/空闲限制已关闭）");
        }
    } else if (cmd == kMenuToggleLog) {
        ToggleLogEnabled();
    } else if (cmd == kMenuEditHiddenApps) {
        OpenHiddenAppsConfig(s);
    } else if (cmd == kMenuExit) {
        Logf(L"用户请求退出");
        DestroyWindow(s.hwnd);
    }
    // 空闲已停帧：菜单关闭/自动收起切换后的展开-收起动画需要帧驱动
    SetFrameCadence(s, true);
}

// ============================== 「保持顶栏」模式开关 ==============================
// 开关持久化在同一注册表键（keep_top.h），Dock 与顶栏读同一份值。
// Dock 侧生效动作只有两件：重算工作区（唯一写入者）、把模式投递给顶栏。
// refitMaximized：模式切换由用户显式触发，需要把已最大化的窗口一并重排；
// 轮询/查询路径传 false，避免无谓地把人家的窗口 restore/maximize 一遍。
void ApplyKeepTopEnabled(AppState& s, bool enabled, bool refitMaximized) {
    if (!s.hwnd) return;
    if (enabled == s.keepTopEnabled) {
        // 状态没变也要对齐工作区（Dock 高度带/顶栏高度可能已变）
        UpdateKeepTopWorkArea(s, refitMaximized);
        return;
    }
    s.keepTopEnabled = enabled;
    Logf(L"[保持顶栏] 模式%s（顶栏高度=%d 自动收起=%d Dock预留=%d）",
         enabled ? L"开启" : L"关闭", TopBarHeightForWorkArea(),
         s.autoCollapse ? 1 : 0, KeepTopDockReserve());
    UpdateKeepTopWorkArea(s, /*refitMaximized=*/true);
    SyncTopBarDockState(s, true);  // 顶栏层级立即对齐（模式变化优先级高于联动）
}

// 右键菜单 / 宿主托盘菜单共用：切换并持久化「保持顶栏」
void ToggleKeepTopFromMenu(AppState& s) {
    const bool enable = !s.keepTopEnabled;
    if (!keeptop::SetEnabledInRegistry(enable)) {
        Logf(L"[保持顶栏] 注册表写入失败（模式仅本次运行生效）");
    }
    ApplyKeepTopEnabled(s, enable, /*refitMaximized=*/true);
}

// ============================== 主循环一帧 ==============================

// 收起目标偏移：0=展开；winH=完全滑出屏幕底（菜单打开/拖拽重排期间保持展开）
float CollapseTargetOf(const AppState& s) {
    // 全屏应用让位优先于一切：游戏/全屏视频在前台时 Dock 只许完全滑出，
    // 不因菜单打开、拖拽重排等交互理由维持展开
    if (s.fullscreenActive) return static_cast<float>(s.winH);
    return (s.autoCollapse && s.hideRequested && !s.menuOpen &&
            s.dragPhase == DockDragPhase::None)
               ? static_cast<float>(s.winH)
               : 0.f;
}

// 顶栏联动派生状态：1=顶栏置顶并覆盖所有窗口（与 Dock 一样，含当前聚焦窗口）
// / 0=顶栏默认策略（只不遮挡当前聚焦窗口，让位其余情况照旧）。
// 自动收起关闭时恒为 0 → 顶栏行为不变（默认策略）。
int TopBarLinkStateOf(AppState& s) {
    // 「保持顶栏」优先：开启即恒置顶层（不受 Dock 展开/收起联动影响）
    if (s.keepTopEnabled) return 2;
    return (s.autoCollapse && CollapseTargetOf(s) == 0.0f) ? 1 : 0;
}

// 把当前联动状态投递给顶栏：状态翻转才投递（去重，避免帧驱动/多路径重复
// 发送消息风暴）；force 忽略去重，用于菜单切换、查询应答等必须即时生效的
// 路径。顶栏未运行/尚未创建窗口时只更新缓存，顶栏启动后由其查询补齐。
void SyncTopBarDockState(AppState& s, bool force = false) {
    const int state = TopBarLinkStateOf(s);
    if (!force && state == s.dockLinkStateSent) return;
    s.dockLinkStateSent = state;
    HWND bar = FindWindowW(L"DesktopTopBarWindow", nullptr);
    if (!bar || !IsWindow(bar)) return;
    PostMessageW(bar, kMsgTopBarDockState, static_cast<WPARAM>(state), 0);
}

// 自适应定时器节奏：动画/启动弹跳/悬停期间 15ms；空闲彻底停帧（零唤醒）。
// 帧驱动由事件路径负责重启：LL 钩子（进出场）、窗口鼠标消息、点击/启动、
// 菜单动作、悬停提示定时器，另有 DoPoll 安全网兜底。
void SetFrameCadence(AppState& s, bool fast) {
    const UINT want = fast ? kFrameIntervalMs : 0;  // 0 = 停止
    if (s.frameIntervalMs == static_cast<int>(want)) return;
    s.frameIntervalMs = static_cast<int>(want);
    if (want == 0) {
        KillTimer(s.hwnd, kFrameTimerId);
    } else {
        SetTimer(s.hwnd, kFrameTimerId, want, nullptr);
    }
}

// ===== 全屏应用让位（游戏全屏 / 全屏视频 / 演示模式）=====
// 判定口径与排除规则见 fullscreen_guard.h。命中后：
//   进入：取消拖拽、复位悬停真值、置收起请求 → 帧驱动把 Dock 完全滑出屏幕底，
//         滑出收敛后由 FrameTick 把窗口 SW_HIDE（连一个像素都不留在屏上，
//         也避免 WS_EX_TOPMOST 分层窗与独占全屏游戏抢 Z 序/抢画面）；
//         低层钩子同时被 g_fullscreenActive 挡下（不吞点击、不判角部）；
//         顶栏联动状态一并刷新（Dock 不再展开 → 顶栏回默认层）。
//   退出：还原窗口显示（保持收起态，触碰下缘才升起），窗口与工作区重新对齐。
// 调用点（三条互补路径，见各自注释）：
//   1. WinEvent 前台切换（kMsgFullscreen，事件级、<10ms）；
//   2. 2s 保底定时器 + 60s DoPoll（Alt+Enter 原地切全屏这类无前台切换的场景）；
//   3. 低层钩子报告「光标进入下缘触发条」时当场复核（闭掉最长 2s 的判定窗口）。
// immediate=true：不等滑出动画，直接落到完全滑出位并隐藏窗口（启动即全屏用）。
void UpdateFullscreenState(AppState& s, bool immediate = false) {
    if (!s.hwnd) return;

    const fsguard::Result r = fsguard::Detect();
    bool active = r.fullscreen;
    // 只认本 Dock 所在显示器上的全屏应用：副屏全屏（如另一块屏放全屏视频）
    // 不该收走主屏 Dock
    if (active && r.monitor) {
        RECT wa = PrimaryWorkArea();
        const HMONITOR dockMon = MonitorFromRect(&wa, MONITOR_DEFAULTTONEAREST);
        if (dockMon && dockMon != r.monitor) active = false;
    }
    if (active == s.fullscreenActive) return;

    s.fullscreenActive = active;
    g_fullscreenActive.store(active, std::memory_order_relaxed);

    if (active) {
        Logf(L"[全屏] 全屏应用占用本屏 → Dock 让位（%ls）hwnd=0x%X 几何=%d "
             L"shell=%d",
             r.note, static_cast<unsigned>(
                         reinterpret_cast<UINT_PTR>(r.hwnd)),
             r.byGeometry ? 1 : 0, r.byShell ? 1 : 0);
        if (s.dragPhase != DockDragPhase::None) ResetDockDrag(s);
        CancelSwipe(s);  // 全屏让位：未落定的滑动选取一并取消
        s.mouseOverDock = false;
        s.mouseInside = false;
        s.wasOnDock = false;
        s.hideRequested = true;
        if (immediate && s.winH > 0) {
            s.collapseOffset = static_cast<float>(s.winH);
            if (!s.winHiddenByFullscreen) {
                s.winHiddenByFullscreen = true;
                ShowWindow(s.hwnd, SW_HIDE);
            }
        }
        s.needsRedraw = true;
        SetFrameCadence(s, true);  // 滑出动画（immediate 时也已到位，收一拍）
        SyncTopBarDockState(s, true);
    } else {
        Logf(L"[全屏] 全屏应用已退出 → Dock 恢复常驻（保持收起，触碰下缘展开）");
        if (s.winHiddenByFullscreen) {
            s.winHiddenByFullscreen = false;
            ShowWindow(s.hwnd, SW_SHOWNOACTIVATE);
            RepositionDock(s, true);
        }
        s.hideRequested = true;  // 退出全屏后不自行升起，等光标触碰下缘
        s.wasOnDock = false;
        s.mouseOverDock = false;
        s.needsRedraw = true;
        SetFrameCadence(s, true);
        SyncTopBarDockState(s, true);
    }
}

// 全量刷新（事件驱动回调 + 60s 保底）：条目/尺寸/任务栏/组件自愈
void DoPoll(AppState& s) {
    s.lastPollTick = GetTickCount64();
    // 诊断：拆段计时，只在总耗时 >5ms 时落一条日志（日志关闭时只多几次 QPC，
    // 可忽略）。用于回答“30ms 的刷新尖峰到底花在哪一段”。
    LARGE_INTEGER qpf{};
    LARGE_INTEGER q0{}, q1{};
    QueryPerformanceFrequency(&qpf);
    QueryPerformanceCounter(&q0);
    auto msSince = [&qpf](const LARGE_INTEGER& a) {
        LARGE_INTEGER b{};
        QueryPerformanceCounter(&b);
        return qpf.QuadPart
                   ? static_cast<double>(b.QuadPart - a.QuadPart) * 1000.0 /
                         static_cast<double>(qpf.QuadPart)
                   : 0.0;
    };
    RefreshItems(s);
    const double tItems = msSince(q0);
    QueryPerformanceCounter(&q1);
    EnsureWindowSize(s);
    EnsureTaskbarHidden(s);        // explorer 重启重建任务栏后再次隐藏
    RefreshSuiteWindowCache();     // 组件可能重启/重建窗口，刷新自愈缓存
    HealMinimizedSuiteWindows();   // 保底（正常由 WinEvent 即时触发）
    RefreshPrimaryWorkArea();      // 保底刷新工作区缓存（分辨率/任务栏变化）
    UpdateFullscreenState(s);      // 全屏让位保底复核（事件路径之外的兜底）
    ReconcileAppSuspend(s);     // 挂起状态保底复核（事件路径之外的兜底）
    const double tSys = msSince(q1);
    // 停帧安全网：收起偏移与目标不一致说明事件路径漏踢帧，重启帧驱动
    if (s.collapseOffset != CollapseTargetOf(s)) SetFrameCadence(s, true);
    const bool willDraw = s.needsRedraw;
    if (s.needsRedraw) {
        const bool animating =
            UpdateLayoutOneFrame(s);  // 帧已停时几何缓存先对齐再画
        DrawAndPresent(s);
        if (animating) SetFrameCadence(s, true);  // 余下缓动交给帧驱动
    }
    const double tAll = msSince(q0);
    if (tAll > 5.0) {
        Logf(L"[刷新耗时] 合计=%.1fms 条目=%.1f 系统=%.1f 绘制=%.1f "
             L"(items=%zu 重绘=%d)",
             tAll, tItems, tSys, tAll - tItems - tSys, s.items.size(),
             willDraw ? 1 : 0);
    }
}

void FrameTick(AppState& s) {
    HealMinimizedSuiteWindows();  // 保底（事件路径之外的兜底检查）

    // 自动收起动画：收起 = 窗口向下滑出屏幕底边，展开 = 从屏幕底边升起
    // （缓动收敛；菜单打开期间保持展开以便操作）
    {
        const float target = CollapseTargetOf(s);
        const float prevTarget = s.diagLastTarget;
        if (target != prevTarget) {
            // 诊断：收起/展开目标翻转（含启动首拍 -1 → 目标值）
            Logf(L"[收起] 目标变化 %.1f → %.1f (offset=%.1f autoCollapse=%d "
                 L"hideRequested=%d menuOpen=%d)",
                 prevTarget, target, s.collapseOffset, s.autoCollapse ? 1 : 0,
                 s.hideRequested ? 1 : 0, s.menuOpen.load() ? 1 : 0);
            s.diagLastTarget = target;
        }
        const float cur = s.collapseOffset;
        const float next = cur + (target - cur) * 0.22f;
        s.collapseOffset =
            (std::fabs(target - next) < 0.5f) ? target : next;
        // 诊断：动画收敛完成（首拍不记，避免启动噪声）
        if (prevTarget >= 0.f && s.collapseOffset == target &&
            s.diagLastOffset != target) {
            if (target == 0.f) {
                Logf(L"[展开] 完成 offset=0");
            } else {
                Logf(L"[收起] 完成 offset=%.1f (winH=%d)", target, s.winH);
            }
        }
        s.diagLastOffset = s.collapseOffset;
    }
    const bool collapseAnimating =
        s.collapseOffset != 0.f && s.collapseOffset != static_cast<float>(s.winH);

    // 全屏让位：滑出动画收敛后把窗口整体藏起来（连一个像素都不留在屏上，
    // 避免 WS_EX_TOPMOST 分层窗与全屏游戏抢画面；退出全屏时由
    // UpdateFullscreenState 还原显示）
    if (s.fullscreenActive && !s.winHiddenByFullscreen &&
        s.collapseOffset >= static_cast<float>(s.winH) - 0.5f) {
        s.winHiddenByFullscreen = true;
        ShowWindow(s.hwnd, SW_HIDE);
        Logf(L"[全屏] 让位收尾：Dock 窗口已隐藏（winH=%d）", s.winH);
    }

    // 顶栏联动：展开/收起意图翻转即同步给顶栏（去重投递，顶栏据此在
    // 置顶/桌面层之间切换）。所有能翻转状态的路径（钩子进出场、拖拽收尾、
    // 菜单切换、帧内自愈）都会踢帧，因此在帧上做一次集中同步即可覆盖，
    // 无需逐事件发送。
    SyncTopBarDockState(s);

    const bool animating = UpdateLayoutOneFrame(s);
    const uint64_t sig = MakeSignature(s);
    const bool structureChanged = sig != s.lastSignature;
    if (structureChanged) s.lastSignature = sig;

    if (structureChanged) s.needsRedraw = true;

    // 悬停/收起动画期间持续重绘；空闲时零重绘
    if (s.needsRedraw || animating || collapseAnimating) {
        DrawAndPresent(s);
    }

    // 动画/弹跳收敛后即停帧（零唤醒）；状态翻转由事件路径踢帧重启。
    // 拖拽重排期间帧驱动必须持续：插入位/幽灵槽随光标实时更新。
    SetFrameCadence(s, animating || collapseAnimating ||
                           !s.pendingLaunches.empty() ||
                           s.dragPhase == DockDragPhase::Dragging);
}

// 配置轮询（2s）：把注册表里被外部改动过的 Dock 配置拉回来。
// 目前关注两项 ——
//   BottomGap：Dock 距屏幕底部的间隙（用户改它 = 想调 Dock 站的高度）
//   AutoCollapse：自动收起（同时决定「保持顶栏」是否让出 Dock 高度带）
// 变化时立刻重摆位置/重算工作区并踢一帧；没变化就是 3 次注册表读取，零副作用。
// 返回是否发生了变化。
bool ReloadDockConfigFromRegistry(AppState& s) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegPath, 0, KEY_READ, &key) !=
        ERROR_SUCCESS) {
        return false;
    }
    const int gap = std::clamp<int>(
        static_cast<int>(ReadRegDword(key, L"BottomGap",
                                      static_cast<DWORD>(s.bottomGapBase))),
        0, 200);
    // 旧版本默认 6（悬空）→ 新版本默认 0（贴底）的迁移，与 LoadConfig 同口径
    const int gapMigrated = (gap == 6) ? 0 : gap;
    const bool autoCollapse =
        ReadRegDword(key, L"AutoCollapse", s.autoCollapse ? 1 : 0) != 0;
    const bool suspendInactive =
        ReadRegDword(key, L"SuspendInactive", s.suspendInactive ? 1 : 0) != 0;
    const bool residualCleanup =
        ReadRegDword(key, L"ResidualCleanup", s.residualCleanup ? 1 : 0) != 0;
    const bool serviceGuard =
        ReadRegDword(key, L"ServiceGuardEnabled",
                     s.serviceGuardEnabled ? 1 : 0) != 0;
    const bool swipeInvert =
        ReadRegDword(key, L"SwipeInvert", s.swipeInvert ? 1 : 0) != 0;
    const ULONGLONG swipeCommitMs = std::clamp<ULONGLONG>(
        ReadRegDword(key, L"SwipeCommitMs",
                     static_cast<DWORD>(s.swipeCommitMs)),
        200, 3000);
    RegCloseKey(key);

    bool changed = false;
    if (gapMigrated != s.bottomGapBase) {
        Logf(L"配置变化：Dock 距屏幕底部间隙 %d → %d px", s.bottomGapBase,
             gapMigrated);
        s.bottomGapBase = gapMigrated;
        changed = true;
    }
    if (autoCollapse != s.autoCollapse) {
        Logf(L"[保持顶栏] 自动收起被外部改为 %d → 重算工作区"
             L"（hideRequested=%d offset=%.1f winH=%d）",
             autoCollapse ? 1 : 0, s.hideRequested ? 1 : 0, s.collapseOffset,
             s.winH);
        s.autoCollapse = autoCollapse;
        if (!s.autoCollapse) s.hideRequested = false;
        changed = true;
    }
    if (suspendInactive != s.suspendInactive) {
        s.suspendInactive = suspendInactive;
        if (!s.suspendInactive) {
            g_suspender.ResumeAll();
            s.suspendSince.clear();
            s.suspendLogAt.clear();
        }
        Logf(L"[挂起] 配置被外部改为 %d", s.suspendInactive ? 1 : 0);
        changed = true;
    }
    if (residualCleanup != s.residualCleanup) {
        s.residualCleanup = residualCleanup;
        if (!s.residualCleanup) {
            for (auto& kv : s.residualTrackers) {
                if (kv.second.cancel) kv.second.cancel->store(true);
            }
            s.residualTrackers.clear();
            if (s.hwnd) {
                KillTimer(s.hwnd, kResidualTimerId);
                KillTimer(s.hwnd, kResidualStartupTimerId);
            }
        } else {
            SeedResidualStartupSweep(s);
        }
        Logf(L"[清理] 配置被外部改为 %d", s.residualCleanup ? 1 : 0);
        changed = true;
    }
    if (serviceGuard != s.serviceGuardEnabled) {
        s.serviceGuardEnabled = serviceGuard;
        Logf(L"[服务守护] 配置被外部改为 %d", s.serviceGuardEnabled ? 1 : 0);
        changed = true;
    }
    if (swipeInvert != s.swipeInvert) {
        s.swipeInvert = swipeInvert;
        Logf(L"[滑动切换] 方向反转被外部改为 %d（双指右滑 = %ls）",
             s.swipeInvert ? 1 : 0, s.swipeInvert ? L"选中项向左" : L"选中项向右");
        changed = true;
    }
    if (swipeCommitMs != s.swipeCommitMs) {
        s.swipeCommitMs = swipeCommitMs;
        Logf(L"[滑动切换] 抬手兜底窗口被外部改为 %llu ms",
             static_cast<unsigned long long>(s.swipeCommitMs));
        changed = true;
    }
    return changed;
}

// ===== 收起状态监视（诊断、只记录不干预）=====
// 每 2s 校验一次「光标已离开 Dock 区但窗口仍展开」的不一致状态：
//   - wasOnDock=1 且 hideRequested=0：离开事件（kMsgHookMouse）丢失/未生效
//     —— 记录「本应收起但未收起」；
//   - wasOnDock=0（从未进场）但 offset=0 展开停留：启动/复位后从未被触碰
//     —— 同样记录（否则 Dock 启动后永远展开）；
//   - hideRequested=1 但帧驱动已停（offset 未推进）：记录「收起请求停在原地」。
// 以上只落日志、不改任何状态（待复现确认后再决定修复方案）。
// menuOpen 或 autoCollapse=关闭 期间不判定（菜单期保持展开属预期行为）。
void CollapseWatchdog(AppState& s) {
    if (!s.autoCollapse || s.menuOpen) {
        if (s.diagWatchState != 0) {
            Logf(L"[监视] 停止（autoCollapse=%d menuOpen=%d 期间不判定）",
                 s.autoCollapse ? 1 : 0, s.menuOpen.load() ? 1 : 0);
            s.diagWatchState = 0;
        }
        return;
    }
    POINT cp{};
    GetCursorPos(&cp);
    const bool inZone = PointInDockOrStrip(cp);
    const bool expandedLike =
        s.collapseOffset < static_cast<float>(s.winH) - 4.f;

    if (!inZone && expandedLike && !s.hideRequested) {
        // 展开且光标不在区内却没有收起任务 —— 即「本应收起但未收起」
        const ULONGLONG now = GetTickCount64();
        if (s.diagWatchState == 0 || now - s.diagWatchLogTick >= 30000) {
            Logf(L"[监视] 本应收起但未收起：光标=(%d,%d) 区内=%d wasOnDock=%d "
                 L"offset=%.1f winH=%d 原因=%ls（仅记录，未干预）",
                 cp.x, cp.y, inZone ? 1 : 0, s.wasOnDock ? 1 : 0,
                 s.collapseOffset, s.winH,
                 s.wasOnDock ? L"离开事件丢失" : L"从未进场/进场事件未达");
            s.diagWatchLogTick = now;
        }
        s.diagWatchState = 1;
        return;
    }
    if (!inZone && expandedLike && s.hideRequested) {
        // 已请求收起但未见推进（帧驱动停/offset 未动）：记录（不踢帧）
        const ULONGLONG now = GetTickCount64();
        if (s.frameIntervalMs == 0 && s.collapseOffset == 0.f &&
            (s.diagWatchState != 2 ||
             now - s.diagWatchLogTick >= 30000)) {
            Logf(L"[监视] 收起请求已置但帧停：offset=%.1f winH=%d（仅记录，未干预）",
                 s.collapseOffset, s.winH);
            s.diagWatchLogTick = now;
        }
        if (s.diagWatchState != 2) {
            Logf(L"[监视] 收起推进中：offset=%.1f winH=%d",
                 s.collapseOffset, s.winH);
            s.diagWatchState = 2;
        }
        return;
    }
    // 正常 / 已收起 / 光标在区内
    if (s.diagWatchState != 0) {
        Logf(L"[监视] 恢复一致：偏移=%.1f 区内=%d hideRequested=%d",
             s.collapseOffset, inZone ? 1 : 0, s.hideRequested ? 1 : 0);
    }
    s.diagWatchState = 0;
}

// ============================== 窗口过程 ==============================

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppState* s = &g_state;

    // explorer 重启后重建任务栏的广播：立即重新隐藏（替代周期 FindWindow 轮询）
    if (s->taskbarCreatedMsg && msg == s->taskbarCreatedMsg) {
        EnsureTaskbarHidden(*s);
        return 0;
    }
    if (s->serviceGuardDoneMsg && msg == s->serviceGuardDoneMsg) {
        Logf(L"[服务守护] broker 完成（%ls）", wParam ? L"OK" : L"FAIL");
        return 0;
    }

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_NCHITTEST:
            return HTCLIENT;

        case WM_MOUSEMOVE: {
            if (!s->trackingMouse) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                TrackMouseEvent(&tme);
                s->trackingMouse = true;
            }
            s->mouseX = static_cast<float>(GET_X_LPARAM(lParam));
            s->mouseY = static_cast<float>(GET_Y_LPARAM(lParam));
            s->mouseInside = true;
            SetFrameCadence(*s, true);  // 进入 Dock：立即切回动画帧（放大不卡顿）
            s->needsRedraw = true;
            // 钩子未安装的回退路径：窗口自身消息接手拖拽推进
            // （钩子路径由低层钩子投递 kMsgDockDrag）
            if (g_showDesktopHook == nullptr &&
                s->dragPhase != DockDragPhase::None && s->leftBtnDown) {
                ProcessDockDragMove(*s);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            // 悬停/收起状态由 LL 钩子按光标物理位置驱动（ShowDesktopHookProc），
            // 这里只复位窗口侧悬停数据；几何变化引发的假 leave 不影响任何状态
            s->trackingMouse = false;
            s->mouseInside = false;
            s->mouseX = -100000.f;
            s->mouseY = -100000.f;
            s->hoverIndex = static_cast<size_t>(-1);
            s->needsRedraw = true;
            SetFrameCadence(*s, true);  // 空闲已停帧：离开也需要一帧完成擦除
            return 0;

        // 触控板双指左右滑动（水平滚轮）。正常路径由低层钩子拦截后投递
        // kMsgDockSwipe（钩子在时会先把原消息吞掉，这里不会重复收到）；
        // 钩子安装失败/未介入时可走到这里，两条路径共用同一套选取逻辑。
        case WM_MOUSEHWHEEL: {
            const int delta = static_cast<int>(static_cast<short>(HIWORD(wParam)));
            HandleSwipeWheel(*s, delta);
            return 0;
        }

        case WM_LBUTTONDOWN: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (s->swipeActive) CancelSwipe(*s);  // 点击抢先：滑动选取让位
            s->leftBtnDown = true;  // 回退路径：窗口消息记录的按住态
            const int idx = HitIndexAt(*s, static_cast<float>(pt.x),
                                           static_cast<float>(pt.y));
            if (idx >= 0) {
                if (s->items[idx].pinned) {
                    // 固定区：与钩子路径一致 —— 按压预备，松手再区分点击/拖拽
                    BeginDockPress(*s, static_cast<size_t>(idx), pt);
                } else {
                    ToggleFocusOrLaunch(*s, static_cast<size_t>(idx), true);
                }
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            // 钩子未安装的回退路径：窗口自己收到按下/抬起
            s->leftBtnDown = false;
            if (s->dragPhase != DockDragPhase::None) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ProcessDockDragUp(*s, pt);
            }
            return 0;
        }

        case WM_MBUTTONUP: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (s->swipeActive) CancelSwipe(*s);  // 中键关闭抢先
            const int idx = HitIndexAt(*s, static_cast<float>(pt.x),
                                           static_cast<float>(pt.y));
            if (idx >= 0) {
                // 中键关闭应用：标记关闭中并立即重绘，运行圆点立刻消失。
                RequestCloseByIndex(*s, static_cast<size_t>(idx));
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            // 右键菜单打开期间低层钩子放行全部事件并清除按钮态，拖拽中的
            // 左键松手不会被投递 —— 打开菜单前先取消未完成的拖拽，防止
            // 拖拽态永久悬挂（后续固定区点击全部被当作按压预备）。
            if (s->dragPhase != DockDragPhase::None) ResetDockDrag(*s);
            if (s->swipeActive) CancelSwipe(*s);  // 右键菜单抢先
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int idx = HitIndexAt(*s, static_cast<float>(pt.x),
                                           static_cast<float>(pt.y));
            if (idx >= 0) {
                // 图标右键：保留图标自身的操作，同时追加全局菜单项
                // （自动收起开关 / 退出），保证任意位置都能看到空白处内容。
                ShowItemContextMenu(*s, static_cast<size_t>(idx));
            } else {
                ShowBlankContextMenu(*s);
            }
            return 0;
        }

        // 低层鼠标钩子线程检测到进入/离开 Dock：只把状态切换投递到 UI 线程，
        // 避免钩子线程直接修改 UI 状态；即使 UI 线程偶然阻塞，鼠标钩子也已返回。
        case kMsgHookMouse: {
            const bool onDock = wParam != 0;
            const POINT hsPos{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            // 全屏让位第三条路径：光标真触到下缘触发条时当场复核一次全屏
            // 状态（前台事件与 2s 保底之外，闭掉最长 2s 的判定窗口）——
            // 命中则一步都不下发展开
            if (onDock && !s->fullscreenActive) UpdateFullscreenState(*s);
            if (s->fullscreenActive) {
                s->mouseOverDock = false;
                Logf(L"[全屏] 屏蔽下缘触发/进出场：全屏应用运行中（光标=(%d,%d) "
                     L"进=%d）",
                     hsPos.x, hsPos.y, onDock ? 1 : 0);
                return 0;
            }
            // 钩子线程送来的位置同样按「毛玻璃本体 ∪ 触发条」复核一次：
            // 窗口矩形里的阴影/留白不算碰到 Dock（悬停放大只认看得见的部分）
            s->mouseOverDock = onDock && OnDockPointer(*s, hsPos);
            if (onDock) {
                if (!s->wasOnDock || s->hideRequested) {
                    // 诊断：进场（含收起途中折返：收起-展开跳动即在此留下记录）
                    Logf(L"[钩子] 进入有效区 光标=(%d,%d) wasOnDock=%d "
                         L"hideRequested=%d offset=%.1f winH=%d",
                         hsPos.x, hsPos.y, s->wasOnDock ? 1 : 0,
                         s->hideRequested ? 1 : 0, s->collapseOffset, s->winH);
                }
                s->wasOnDock = true;
                if (s->hideRequested) s->hideRequested = false;
                s->needsRedraw = true;
                SetFrameCadence(*s, true);
            } else {
                s->mouseInside = false;
                if (s->wasOnDock) {
                    // 用钩子线程采集的“触发翻转时的光标位置”判定离开方向，
                    // 而不是在这里重新 GetCursorPos：UI 线程处理该消息时游标
                    // 可能已因 1-2px 抖动回到边界内（贴顶离开最常见的失败），
                    // 让收起判定永远落空。lParam 即钩子投递的钳制后真实位置
                    // （见 RealHookPoint：贴住屏幕外缘的原始坐标按虚拟屏钳制，
                    // 与系统对真实光标的钳制结果一致）。
                    const POINT cp{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                    RECT wr{};
                    if (GetWindowRect(s->hwnd, &wr)) {
                        const bool topExit = cp.y < wr.top;
                        const bool leftExit = cp.x < wr.left;
                        const bool rightExit = cp.x >= wr.right;
                        // 底部“离开”必须区分两种，只对第一种不收起：
                        //  1) 离开后仍落在 Dock 有效区（窗口/空隙/触发条/贴边
                        //     容差）内 —— 触碰下缘意为保持展开，且不复位
                        //     wasOnDock（光标仍在有效区，下次真正离开会重新判定）；
                        //  2) 越过有效区下缘（如移到主屏下方的副屏、或超出
                        //     贴边容差）—— 这是真正的离开，必须收起。（此前
                        //     只认上/左/右三个方向，下方越界会误判为“还在
                        //     有效区”，导致光标远走后 Dock 停留在展开态。）
                        const bool stillInZone = PointInDockOrStrip(cp);
                        const bool collapseIt =
                            topExit || leftExit || rightExit || !stillInZone;
                        // 光标离开 Dock 有效区：未落定的滑动选取一并取消
                        // （Dock 随即收起，选中圈没必要留在屏幕外等人抬手）
                        if (collapseIt && s->swipeActive) CancelSwipe(*s);
                        Logf(L"[钩子] 离开有效区 光标=(%d,%d) win=(%d,%d..%d,%d) "
                             L"上=%d 左=%d 右=%d 仍区内=%d 拖拽=%d → %ls",
                             cp.x, cp.y, wr.left, wr.top, wr.right, wr.bottom,
                             topExit ? 1 : 0, leftExit ? 1 : 0,
                             rightExit ? 1 : 0, stillInZone ? 1 : 0,
                             s->dragPhase == DockDragPhase::None ? 0 : 1,
                             collapseIt ? L"开始收起" : L"下缘空白，保持展开");
                        if (collapseIt) {
                            // 拖拽/点击收尾期间不随光标离开收起（否则窗口滑出
                            // 屏幕、幽灵消失）；结束后由 ResetDockDrag 按当前
                            // 光标位置补判定（含未超拖拽阈值的普通点击）。
                            if (s->dragPhase == DockDragPhase::None) {
                                s->hideRequested = true;
                                s->wasOnDock = false;
                                s->needsRedraw = true;
                                SetFrameCadence(*s, true);
                            } else {
                                Logf(L"[钩子] 离开有效区但拖拽重排中 → 不收起");
                            }
                        }
                    }
                } else {
                    // 诊断：离开时 wasOnDock=0 —— 若此刻窗口仍展开，即
                    // “进场事件未达/状态错位”的痕迹（监视器只记录、不干预）。
                    Logf(L"[钩子] 离开有效区(未进场) 光标=(%d,%d) wasOnDock=0 "
                         L"offset=%.1f → 不触发收起",
                         hsPos.x, hsPos.y, s->collapseOffset);
                }
            }
            return 0;
        }

        // 测试钩子：注入一次接触数上报（见 kMsgPtpTestContact）。
        case kMsgPtpTestContact:
            // wParam = MAKELONG(contacts, tips)：低 16 位接触数，高 16 位手指数
            OnPtpContactSample(*s, static_cast<int>(LOWORD(wParam)),
                               static_cast<int>(HIWORD(wParam)));
            return 0;

        // 触摸板接触上报（RawInput HID）：只用来判断「手指是否还按在板上」，
        // 抬手（接触数 0）即落定。必须交给 DefWindowProc 让系统清理缓冲，
        // 所以这里 break 到末尾的默认处理。
        case WM_INPUT:
            HandlePtpRawInput(*s, lParam);
            break;

        // 触控板双指左右滑动（低层钩子拦截的水平滚轮）：wParam = 带符号 delta，
        // 选取/移动光标/打开窗口都在 UI 线程执行（钩子只采集，与点击同一原则）。
        case kMsgDockSwipe: {
            HandleSwipeWheel(*s, static_cast<int>(static_cast<short>(wParam)));
            return 0;
        }

        // WH_MOUSE_LL 钩子只采集点击，真正的窗口/输入管理动作在 UI 线程执行。
        // 这样避免 AttachThreadInput / SetForegroundWindow / ShowWindow 等调用
        // 发生在低层鼠标钩子回调里，杜绝资源管理器（explorer shell）失去
        // 鼠标响应、只能 Ctrl+Alt+Del 恢复的卡死。
        case kMsgHookClick: {
            // 任何点击都优先于滑动选取：先收掉未落定的选取，避免「点了图标
            // 之后 260ms 又替用户打开另一个应用」的双重动作。
            if (s->swipeActive) CancelSwipe(*s);
            if (wParam == kHookClickDockLeft ||
                wParam == kHookClickDockMiddle) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                const int idx = HitIndexAt(*s, static_cast<float>(pt.x),
                                           static_cast<float>(pt.y));
                if (idx >= 0) {
                    if (wParam == kHookClickDockLeft) {
                        if (s->items[idx].pinned) {
                            // 固定区：进入按压预备态，松手再区分点击/拖拽重排
                            BeginDockPress(*s, static_cast<size_t>(idx), pt);
                        } else {
                            ToggleFocusOrLaunch(*s, static_cast<size_t>(idx), true);
                        }
                    } else {
                        RequestCloseByIndex(*s, static_cast<size_t>(idx));
                    }
                }
            } else if (wParam == kHookClickStart) {
                TriggerWinKey();
            } else if (wParam == kHookClickShowDesktop) {
                ToggleShowDesktop();
            } else if (wParam == kHookClickTopLeftVolume) {
                // 左上角触发角：请求顶栏展开/收起当前应用的音量面板
                HWND bar = FindWindowW(L"DesktopTopBarWindow", nullptr);
                if (bar && IsWindow(bar)) {
                    PostMessageW(bar, kMsgTopBarVolumePanel, 0, 0);
                } else {
                    Logf(L"[角部] 左上角触发：顶栏未运行，忽略");
                }
            }
            // 与 Dock 交互后立即自愈工作区：开始菜单/显示桌面等操作可能让
            // explorer 把工作区改回“任务栏占位”，导致 Dock 跳到任务栏上方。
            EnsureTaskbarHidden(*s);
            return 0;
        }

        // 顶栏启动/重置时查询联动状态：以返回值应答当前展开态（顶栏先行
        // 计算初始层级/风格），同时按需补投递一次状态消息对齐去重缓存。
        // 返回值：2 = 「保持顶栏」模式（恒置顶）/ 1 = 联动展开 / 0 = 默认策略。
        case kMsgTopBarDockQuery: {
            // 顶栏（重新）启动：上一轮缓存的目标窗口属于旧顶栏进程，作废重查。
            s->topBarTargetValid = false;
            s->topBarTargetFrom = nullptr;
            SyncTopBarDockState(*s, true);
            return TopBarLinkStateOf(*s);
        }

        // 宿主托盘菜单「保持顶栏」：写注册表的是发起方，这里重读并生效。
        // wParam = 0 仅重读（以注册表为准）/ 1 强制打开 / 2 强制关闭。
        case kMsgDockKeepTopSet: {
            bool enable = keeptop::IsEnabledFromRegistry();
            if (wParam == 1) enable = true;
            else if (wParam == 2) enable = false;
            ApplyKeepTopEnabled(*s, enable, /*refitMaximized=*/true);
            return 0;
        }

        // 固定区拖拽重排（低层钩子按钮态采集 → UI 线程执行）：
        //   Move：推进拖拽（阈值判定/重排/幽灵由帧布局自愈）
        //   Up：收尾 —— 拖拽则重排持久化，未拖拽则执行点击
        case kMsgDockDrag: {
            if (wParam == kDockDragMove) {
                ProcessDockDragMove(*s);
            } else if (wParam == kDockDragUp) {
                POINT cp{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                RECT wr{};
                if (GetWindowRect(hwnd, &wr)) {
                    cp.x -= wr.left;  // 屏幕物理坐标 → 客户坐标（松手点判定用）
                    cp.y -= wr.top;
                }
                ProcessDockDragUp(*s, cp);
            }
            return 0;
        }

        case WM_DROPFILES: {
            HDROP drop = reinterpret_cast<HDROP>(wParam);
            UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            int added = 0;
            for (UINT i = 0; i < count; ++i) {
                wchar_t path[MAX_PATH * 2] = {};
                if (DragQueryFileW(drop, i, path, MAX_PATH * 2 - 1) == 0) {
                    continue;
                }
                if (PinPathIfNew(*s, path)) ++added;
            }
            DragFinish(drop);
            if (added > 0) {
                s->needsRedraw = true;
                SetFrameCadence(*s, true);  // 空闲已停帧：新固定项需要重摆一帧
            }
            return 0;
        }

        // 启动台拖入固定：lpData = UTF-16 路径（见 launcher_main.cpp 协议）
        case WM_COPYDATA: {
            auto* cds = reinterpret_cast<COPYDATASTRUCT*>(lParam);
            if (cds && cds->dwData == kDesktopDockPinMagic && cds->lpData &&
                cds->cbData >= sizeof(wchar_t)) {
                std::wstring path(
                    reinterpret_cast<const wchar_t*>(cds->lpData),
                    cds->cbData / sizeof(wchar_t));
                while (!path.empty() && path.back() == L'\0') {
                    path.pop_back();
                }
                if (!path.empty() && PinPathIfNew(*s, path)) {
                    Logf(L"启动台拖入固定：%ls", path.c_str());
                    SetFrameCadence(*s, true);  // 空闲已停帧：新固定项需要重摆一帧
                    return TRUE;
                }
            }
            return FALSE;
        }

        case WM_TIMER:
            if (wParam == kFrameTimerId) {
                FrameTick(*s);
            } else if (wParam == kRefreshTimerId) {
                // 事件风暴合并定时器到期：执行合并后的刷新
                KillTimer(hwnd, kRefreshTimerId);
                s->refreshArmed = false;
                DoPoll(*s);
            } else if (wParam == kSafetyTimerId) {
                DoPoll(*s);  // 事件失效保底（1 次/分钟）
            } else if (wParam == kSuspendTimerId) {
                // 宽限期/最小进程年龄的延后重试（一次性）
                KillTimer(hwnd, kSuspendTimerId);
                ReconcileAppSuspend(*s);
            } else if (wParam == kResidualTimerId) {
                // 关闭后清理：一次性宽限到期；执行后不自动重试。
                KillTimer(hwnd, kResidualTimerId);
                ReconcileResidualDue(*s);
            } else if (wParam == kResidualStartupTimerId) {
                // 启动 30s 后一次性 sweep（不是周期扫描）。
                KillTimer(hwnd, kResidualStartupTimerId);
                SeedResidualStartupSweep(*s);
            } else if (wParam == kCollapseWatchTimerId) {
                // 2s 保底：全屏应用进出（如 Alt+Enter 原地切全屏、全屏窗口
                // 原地退出，都不产生前台切换事件）必须在这里兜住
                UpdateFullscreenState(*s);
                // 「工作区 / 配置」档按 5s 执行：这一段是这一拍的主要开销
                // （6 次注册表读取 + SPI_GETWORKAREA 比较 + 可能的窗口重排），
                // 而它服务的都是“外部改配置”这类低频人工操作，5s 延迟无人能感知。
                // 全屏让位（上面）与挂起复核（下面）对时效敏感，仍按 2s。
                const ULONGLONG nowWatch = GetTickCount64();
                if (nowWatch - s->lastWorkAreaWatchTick >= kWorkAreaWatchMs) {
                    s->lastWorkAreaWatchTick = nowWatch;
                    // 「保持顶栏」保底：开关被注册表外部改动（脚本/重启前的残留）、
                    // 顶栏进程内重启后高度变化、Dock 高度带变化都要在这里对齐
                    // （ApplyWorkArea 幂等，目标不变时零系统调用）
                    {
                        // 先把外部改过的 Dock 配置（间隙 / 自动收起）拉回来
                        const bool cfgChanged = ReloadDockConfigFromRegistry(*s);
                        if (cfgChanged) {
                            RepositionDock(*s, true);  // 间隙/收起态变化 → 重新贴底
                            SetFrameCadence(*s, true);
                            Logf(L"[保持顶栏] 配置变化后 Dock 屏幕位置=(%d,%d) "
                                 L"间隙=%dpx 自动收起=%d",
                                 s->winX, s->winY, s->bottomGapBase,
                                 s->autoCollapse ? 1 : 0);
                        } else if (!s->autoCollapse &&
                                   s->collapseOffset != CollapseTargetOf(*s)) {
                            // 关掉自动收起后 Dock 必须真的升起来：帧驱动若因
                            // 空闲停摆，这里补一拍（外部改注册表的路径没有
                            // 鼠标事件来踢帧）
                            SetFrameCadence(*s, true);
                        }
                        const bool regOn = keeptop::IsEnabledFromRegistry();
                        if (regOn != s->keepTopEnabled) {
                            ApplyKeepTopEnabled(*s, regOn, /*refitMaximized=*/true);
                        } else {
                            // 「保持顶栏」让出的 Dock 高度带依赖间隙/自动收起，
                            // 这里按新配置重算（幂等：目标不变时零系统调用）
                            UpdateKeepTopWorkArea(*s, /*refitMaximized=*/true);
                        }
                    }
                }
                // 后台应用挂起：外部把开关改掉时，最迟 5s 后的那一拍配置重读
                // 会让它生效；顶栏目标消息丢失、宽限期到期等情况仍按 2s 复核
                // （幂等；宽限计时在 Reconcile 内）。
                ReconcileAppSuspend(*s);
                CollapseWatchdog(*s);  // 诊断：2s 校验「应收未收」并自愈
            } else if (wParam == kTooltipTimerId) {
                // 悬停名称提示到期：踢一帧完成绘制
                KillTimer(hwnd, kTooltipTimerId);
                SetFrameCadence(*s, true);
            } else if (wParam == kSwipeTimerId) {
                // 兜底计时到期：有触摸板接触上报时它只是「等抬手」的复核点，
                // 绝不落定 —— 手指按着不动再久也不能替用户确认（用户口径：
                // 不抬手永远不确认）。真的抬手由 Contact Count=0 的报告立即
                // 落定，见 OnPtpContactCount。
                KillTimer(hwnd, kSwipeTimerId);
                if (s->swipeActive && s->swipeSawContact) {
                    if (!s->swipeSilentLogged) {
                        s->swipeSilentLogged = true;
                        Logf(L"[滑动切换] 静默到期但手指仍在触摸板上（接触=%d）"
                             L" → 不落定，等抬手",
                             s->ptpContacts);
                    }
                } else {
                    // 本次选取期间没见过手指接触（外接鼠标滚轮/触摸屏/非 PTP）：
                    // 沿用静默兜底，否则这类输入永远无法落定。
                    CommitSwipe(*s);
                }
            } else if (wParam == kSwipeDropTimerId) {
                // 接触数下降确认窗口到期：仍低于峰值 = 两指手势确实结束了
                // （本机 PTP 抬手只报 1、不报 0，见 kSwipeDropConfirmMs 注释）
                KillTimer(hwnd, kSwipeDropTimerId);
                if (s->swipeActive && s->swipeDropSince != 0 &&
                    s->ptpContacts < s->swipeMaxContacts) {
                    Logf(L"[滑动切换] 接触数 %d → %d 持续 %llums → 手势结束，落定",
                         s->swipeMaxContacts, s->ptpContacts,
                         static_cast<unsigned long long>(
                             GetTickCount64() - s->swipeDropSince));
                    CommitSwipe(*s);
                }
            }
            return 0;

        // 关闭后清理 worker 完成（一次性；UI 只更新状态/日志）
        case kMsgResidualDone:
            DrainResidualResults(*s);
            return 0;

        // 隐藏应用清单变化（ReadDirectoryChangesW 监听线程 → 这里）：
        // 记事本保存后立即重读；删掉名称/整行即恢复，文件不存在=全部恢复。
        // 零轮询：没有变化时监听线程阻塞在内核里，不产生任何唤醒。
        case kMsgHiddenConfigChanged:
            if (ReloadHiddenAppsConfig(*s)) {
                Logf(L"隐藏应用清单已更新：%zu 项（%ls）",
                     s->hiddenApps.size(), s->hiddenConfigPath.c_str());
                RefreshItems(*s);
                EnsureWindowSize(*s);
                RepositionDock(*s, true);
                s->needsRedraw = true;
                SetFrameCadence(*s, true);
            }
            return 0;

        // WinEvent 事件：窗口集合/托盘状态变化 → 合并刷新（事件风暴下限 1s）
        case kMsgRefresh: {
            if (s->lastPollTick == 0) {
                DoPoll(*s);
                return 0;
            }
            const ULONGLONG now = GetTickCount64();
            if (now - s->lastPollTick >= kRefreshMinGapMs) {
                DoPoll(*s);
            } else if (!s->refreshArmed) {
                s->refreshArmed = true;
                const ULONGLONG wait =
                    kRefreshMinGapMs - (now - s->lastPollTick);
                SetTimer(hwnd, kRefreshTimerId, static_cast<UINT>(wait),
                         nullptr);
            }
            return 0;
        }

        // WinEvent 事件：套件组件被最小化（Win+D）→ 立即恢复
        case kMsgHeal:
            HealMinimizedSuiteWindows();
            return 0;

        // WinEvent(EVENT_SYSTEM_FOREGROUND)：前台切换 → 先恢复挂起目标，
        // 再复核全屏让位（游戏全屏/退出全屏绝大多数伴随前台切换；原地
        // Alt+Enter 切全屏由 2s 保底与下缘触发前复核兜住）。
        case kMsgFullscreen:
            ResumeForegroundSuspendedApp(*s, reinterpret_cast<HWND>(lParam));
            UpdateFullscreenState(*s);
            // 前台切换也顺带复核：顶栏目标变化消息通常紧随其后，但若
            // 顶栏未运行/消息丢失，这里至少能立刻恢复新的前台应用。
            ReconcileAppSuspend(*s);
            return 0;

        // 顶栏目标变化（lParam = 新目标 HWND）：新目标立即恢复，旧目标
        // 进入宽限期。比等 2s 保底及时得多，也避免在切换瞬间冻结。
        // 同时刷新 2s 保底用的目标缓存（省掉那一拍的跨进程查询）。
        case kMsgTopBarTargetChanged: {
            const HWND target = reinterpret_cast<HWND>(lParam);
            s->topBarTarget = target;
            s->topBarTargetFrom = FindWindowW(L"DesktopTopBarWindow", nullptr);
            s->topBarTargetValid = true;
            ReconcileAppSuspend(*s, target, true);
            return 0;
        }

        // Alt+Tab / 触摸板切换开始或结束：切换前恢复可能被选中的挂起应用。
        //   0/1/4 = 键盘提前触发 / SWITCHSTART / 任务切换器显示
        //           → 保护期设到会话上限；
        //   2/3/5 = SWITCHEND / Alt 松开 / 切换器隐藏
        //           → 保护期改为落定期，恢复最终目标并复核一次。
        // 所有恢复都在本 UI 线程执行（Suspender 线程约束），事件回调只投递。
        case kMsgAltTab: {
            if (!s->suspendInactive) return 0;
            const ULONGLONG now = GetTickCount64();
            const HWND target = reinterpret_cast<HWND>(lParam);
            if (wParam == 0 || wParam == 1 || wParam == 4) {
                // 提前触发（0/4）总是开新会话；SWITCHSTART（1）只补目标，
                // 不把已进入落定期（或已开新会话）的保护期重新拉长——
                // 它由 shell 的 WinEvent 线程投递，可能晚于键盘的“松开
                // Alt”/切换器 hide 消息，无条件延长会让非目标应用多挂起 10s。
                if (wParam == 0 || now >= s->altTabSuppressUntil) {
                    s->altTabSuppressUntil = std::max(
                        s->altTabSuppressUntil, now + kAltTabHoldMaxMs);
                }
                if (wParam == 4) {
                    Logf(L"[挂起] 任务切换器显示（触摸板/Alt+Tab）");
                }
                ResumeAltTabCandidates(
                    *s, wParam == 1 ? target : nullptr,
                    wParam == 4 ? L"切换器"
                                : (wParam == 1 ? L"开始" : L"提前"));
            } else if (wParam == 2 || wParam == 3 || wParam == 5) {
                s->altTabSuppressUntil = now + kAltTabSettleMs;
                if (wParam == 5) {
                    Logf(L"[挂起] 任务切换器关闭");
                }
                ResumeAltTabCandidates(
                    *s, wParam == 2 ? target : nullptr,
                    wParam == 5 ? L"切换器关闭"
                                : (wParam == 2 ? L"结束" : L"松开 Alt"));
                ReconcileAppSuspend(*s);
            }
            return 0;
        }

        // 托盘图标触发完成（worker 线程）：确保任务栏保持隐藏并收尾
        // （溢出触发会临时显示过任务栏，这里清截止时刻并做兜底自愈）
        case kMsgTriggerDone: {
            const bool ok = wParam != 0;
            g_taskbarShowUntil.store(0, std::memory_order_relaxed);
            EnsureTaskbarHidden(*s);  // 兜底：隐藏任务栏 + 工作区扩回全屏
            if (!ok) {
                // 触发失败：回退评分强显（旧行为兜底，尽力而为）
                const size_t idx = static_cast<size_t>(lParam);
                if (idx < s->items.size()) {
                    g_skipTrayTriggerOnce = true;
                    WakeTrayOnlyApp(*s, idx);
                    g_skipTrayTriggerOnce = false;
                }
            }
            DoPoll(*s);  // 尽快把恢复的窗口纳入条目/更新运行状态
            return 0;
        }

        case WM_DPICHANGED: {
            s->dpi = static_cast<int>(HIWORD(wParam));
            s->scale = static_cast<float>(s->dpi) / 96.0f;
            delete s->uiFont;
            s->uiFont = nullptr;
            RefreshPrimaryWorkArea();  // DPI 变化常伴随工作区物理尺寸变化
            EnsureWindowSize(*s);
            RepositionDock(*s, true);
            s->needsRedraw = true;
            UpdateLayoutOneFrame(*s);  // 几何缓存与新尺寸对齐后再画
            DrawAndPresent(*s);
            return 0;
        }

        case WM_DISPLAYCHANGE:
            RefreshPrimaryWorkArea();  // 分辨率变化 → 工作区变化
            EnsureWindowSize(*s);
            RepositionDock(*s, true);
            s->needsRedraw = true;
            UpdateLayoutOneFrame(*s);
            DrawAndPresent(*s);  // 空闲可能已停帧，直接完成重绘
            return 0;

        case WM_DESTROY:
            KillTimer(hwnd, kFrameTimerId);
            KillTimer(hwnd, kRefreshTimerId);
            KillTimer(hwnd, kSafetyTimerId);
            KillTimer(hwnd, kCollapseWatchTimerId);
            KillTimer(hwnd, kSuspendTimerId);
            KillTimer(hwnd, kResidualTimerId);
            KillTimer(hwnd, kResidualStartupTimerId);
            KillTimer(hwnd, kSwipeTimerId);  // 滑动切换：未落定的选取不再落定
            KillTimer(hwnd, kSwipeDropTimerId);
            StopResidualWorker();
            // 退出前恢复所有自己挂起的进程。
            g_suspender.ResumeAll();
            UninstallDockWinEventHook();
            UninstallShowDesktopHook();
            ShowTaskbar();  // 恢复 Windows 任务栏
            // 顶栏联动收尾：Dock 退出后顶栏不再受联动约束，回到默认策略
            // （否则 Dock 展开态退出会留下一个"覆盖所有窗口"的顶栏，
            //  含压住当前聚焦窗口）
            {
                HWND bar = FindWindowW(L"DesktopTopBarWindow", nullptr);
                if (bar && IsWindow(bar)) {
                    PostMessageW(bar, kMsgTopBarDockState, 0, 0);
                }
            }
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ============================== 入口 ==============================

}  // namespace

// ============================== 组件接口 ==============================

std::atomic<HWND> g_dockHwnd{nullptr};

namespace {

// 进程内重启（托盘关闭后再次打开）时重建全部全局状态：
// g_state 里累积的 items/geoms/orderMap/缓存等都来自上一运行周期。
void ResetDockGlobalsForRestart() {
    // 组件重启（托盘里关掉 Dock 再打开）时，上一轮若还挂起了某些应用，
    // 先全部恢复，避免新实例启动时应用仍停在挂起态。
    g_suspender.ResumeAll();
    g_state.~AppState();
    ::new (static_cast<void*>(&g_state)) AppState();
    g_showDesktopMinimized.clear();
    g_showDesktopActive = false;
    g_suiteWindows.clear();
    g_hookLastOnDock = false;
    g_hookLeftDownOnDock = false;
    g_hookMiddleDownOnDock = false;
    g_skipTrayTriggerOnce = false;
    g_taskSwitcherActive = false;
    g_taskSwitcherHwnd = nullptr;
    g_fullscreenActive.store(false, std::memory_order_relaxed);  // 新一轮运行重新判定
}

}  // namespace

DWORD WINAPI DockThreadProc(LPVOID param) {
    const HINSTANCE hInstance = static_cast<HINSTANCE>(param);

    ResetDockGlobalsForRestart();

    EnableDpiAwareness();
    RefreshPrimaryWorkArea();  // DPI 感知就绪后建立工作区缓存（后续热路径零系统调用）
    RefreshPrimaryScreen();    // 屏幕整幅画面缓存（Dock 贴底/命中判定基准）

    // Shell API（SHGetFileInfo 解析 .lnk / jumbo 图标）需要 STA COM
    HRESULT comInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    ULONG_PTR token = 0;
    GdiplusStartupInput gsi{};
    if (GdiplusStartup(&token, &gsi, nullptr) != Ok) {
        if (SUCCEEDED(comInit)) CoUninitialize();
        return 1;
    }

    AppState& s = g_state;
    s.hwnd = nullptr;
    s.dpi = QueryPrimaryDpi();
    s.scale = static_cast<float>(s.dpi) / 96.0f;

    bool configExists = false;
    LoadConfig(s, &configExists);  // 先读配置（含持久化的日志开关），再开日志
    // 隐藏应用清单以文件为准（缺失时把旧注册表隐藏项迁进来并清理旧值）
    LoadHiddenAppsAtStartup(s);
    // 「保持顶栏」开关（与顶栏共用同一注册表键，见 keep_top.h）
    s.keepTopEnabled = keeptop::IsEnabledFromRegistry();
    if (!configExists) {
        SeedDefaultPinsIfEmpty(s);
        SaveConfig(s);
    }
    LogInit();
    if (DedupePins(s)) SaveConfig(s);  // 去重后立即持久化（收敛历史重复固定项）
    Logf(L"配置载入：固定 %zu 项，隐藏 %zu 项（%ls），挂起豁免 %zu 项，"
         L"后台应用挂起=%d，关闭后清理=%d",
         s.pins.size(), s.hiddenApps.size(), s.hiddenConfigPath.c_str(),
         s.suspendExceptions.size(), s.suspendInactive ? 1 : 0,
         s.residualCleanup ? 1 : 0);

    // 挂起控制器初始化（ntdll!NtSuspendProcess/NtResumeProcess，Vista+ 都有）。
    // 取不到函数指针时功能降级为关闭；之后仍尝试恢复上次异常退出留下的
    // 挂起表（含旧版“挂起”实现写入的 SuspendedState）。
    if (!g_suspender.Initialize()) {
        Logf(L"[挂起] NtSuspendProcess/NtResumeProcess 不可用，功能降级为关闭");
        s.suspendInactive = false;
    }
    {
        std::wstring recoveredDetail;
        const size_t recovered =
            g_suspender.RecoverPersisted(&recoveredDetail);
        if (recovered > 0 || !recoveredDetail.empty()) {
            Logf(L"[挂起] 异常退出残留：%ls", recoveredDetail.c_str());
        }
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&wc)) {
        if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            // 组件在进程内被重启（关闭后再次打开）时类已注册，视为成功
            GdiplusShutdown(token);
            LogClose();
            if (SUCCEEDED(comInit)) CoUninitialize();
            return 1;
        }
    }

    const SIZE initial = DesiredWindowSize(s);
    s.hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE |
            WS_EX_ACCEPTFILES,
        kWindowClass, L"DesktopDock", WS_POPUP, CW_USEDEFAULT, CW_USEDEFAULT,
        initial.cx, initial.cy, nullptr, nullptr, hInstance, nullptr);
    if (!s.hwnd) {
        GdiplusShutdown(token);
        LogClose();
        if (SUCCEEDED(comInit)) CoUninitialize();
        return 1;
    }

    g_dockHwnd.store(s.hwnd);  // 先发布窗口句柄，宿主可立即隐藏/关闭
    // 窗口就绪后再挂文件监听：事件不会因窗口未发布而丢失；
    // 启动加载到这一刻之间的潜在改动在这里补读一次（无变化只有一次 stat）。
    StartHiddenAppsWatch(PathDir(s.hiddenConfigPath));
    ReloadHiddenAppsConfig(s);

    DragAcceptFiles(s.hwnd, TRUE);
    // 触摸板接触状态：滑动切换的「抬手」判定依据（失败则退回静默兜底）
    SubscribePtpContactInput(s.hwnd);

    s.uiFont = new Font(L"Microsoft YaHei UI",
                        static_cast<REAL>(MulDiv(12, s.dpi, 96)),
                        FontStyleBold, UnitPixel);
    CreateBacking(s, initial.cx, initial.cy);
    s.winW = initial.cx;
    s.lastIdleW = initial.cx;
    HideTaskbar();  // Dock 常驻期间隐藏 Windows 任务栏（此后定位使用全屏工作区）
    EnsureTaskbarHidden(s);  // 启动即自愈：防止 explorer 异步把工作区改回任务栏占位
    RepositionDock(s, true);
    InstallShowDesktopHook();  // 右下角显示桌面隐形按钮（与 Windows 按钮同尺寸）

    // 关闭后清理：启动 30s 后做一次 sweep；worker 只处理事件登记的任务。
    s.residualStartupAt = GetTickCount64() + kResidualStartupSettleMs;
    StartResidualWorker(s.hwnd);

    RefreshItems(s);
    s.lastSignature = MakeSignature(s);
    UpdateLayoutOneFrame(s);
    DrawAndPresent(s);
    // ULW 窗口同样必须 ShowWindow 一次，否则始终处于隐藏态
    ShowWindow(s.hwnd, SW_SHOWNOACTIVATE);
    // 诊断：记录启动态（展开/收起、开关、光标位置），便于对账
    {
        POINT cp{};
        GetCursorPos(&cp);
        Logf(L"[启动] autoCollapse=%d collapseOffset=%.1f winH=%d 光标=(%d,%d) 区内=%d",
             s.autoCollapse ? 1 : 0, s.collapseOffset, s.winH, cp.x, cp.y,
             PointInDockOrStrip(cp) ? 1 : 0);
    }
    // 启动即全屏（用户在全屏游戏里启动本套件）：立即让位，不闪一帧
    UpdateFullscreenState(s, true);
    // 「保持顶栏」模式：启动时把开关投递给顶栏（顶栏启动早于 Dock 时它已按
    // 注册表自行生效，此处只是对齐 Dock 侧去重缓存），并把工作区按模式重算
    // 一次（含已最大化窗口的重排：删除顶栏高度那一段被覆盖的区域）
    SyncTopBarDockState(s, true);
    UpdateKeepTopWorkArea(s, /*refitMaximized=*/true);
    // 事件驱动接管（替代定时轮询）：空暇零唤醒
    s.taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");
    s.serviceGuardDoneMsg =
        RegisterWindowMessageW(L"DesktopSuite.ServiceGuardDone");
    InstallDockWinEventHook();   // 窗口集合变化 / Win+D 最小化自愈
    StartTrayRegistryWatch();    // 托盘注册表阻塞式监听（RegNotifyChangeKeyValue）
    SetTimer(s.hwnd, kSafetyTimerId, static_cast<UINT>(kSafetyPollMs),
             nullptr);           // 事件失效保底（1 次/分钟）
    SetTimer(s.hwnd, kCollapseWatchTimerId, kCollapseWatchMs,
             nullptr);           // 诊断：收起状态监视（2s）
    // 启动时刚做过一次配置/工作区对齐，把 5s 档的计时器起点放到现在，
    // 避免第一拍就重复整段注册表读取。
    s.lastWorkAreaWatchTick = GetTickCount64();
    if (s.residualCleanup) {
        SetTimer(s.hwnd, kResidualStartupTimerId,
                 static_cast<UINT>(kResidualStartupSettleMs), nullptr);
    }
    s.lastPollTick = GetTickCount64();  // 启动后立即首次轮询
    SetTimer(s.hwnd, kFrameTimerId, kFrameIntervalMs, nullptr);
    // 启动时先复核一次（功能关闭时是空操作）。顶栏可能尚未创建窗口，
    // Reconcile 会回退到系统前台并保护它，不会误冻当前应用。
    ReconcileAppSuspend(s);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    KillTimer(s.hwnd, kFrameTimerId);
    KillTimer(s.hwnd, kSuspendTimerId);
    g_suspender.ResumeAll();  // 幂等兜底：确保没有进程被留在挂起态
    UninstallShowDesktopHook();
    delete s.uiFont;
    ClearIconCache(s);
    DestroyBacking(s);
    GdiplusShutdown(token);
    LogClose();
    if (SUCCEEDED(comInit)) CoUninitialize();
    g_dockHwnd.store(nullptr);  // 窗口已销毁，线程即将退出
    return static_cast<DWORD>(msg.wParam);
}
