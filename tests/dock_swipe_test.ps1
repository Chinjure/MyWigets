# dock_swipe_test.ps1 —— 触控板双指左右滑动切换应用的端到端验证（需 Dock 正在运行）
#
# 没有触控板也能测：双指左右滑动在 Windows 上就是水平滚轮（WM_MOUSEHWHEEL），
# 这里直接把该消息 PostMessage 给 Dock 窗口（低层钩子只拦截真实输入，Post 的
# 消息直达窗口过程），走的是与真实滑动完全相同的 UI 线程处理路径。
#
# 验证点：
#   1. 光标在 Dock 栏上时，水平滚轮开始一次「滑动选取」（日志 [滑动切换] 开始）
#   2. 物理鼠标全程不动（选中态由 Dock 自己画的白色选中圈表达，不是鼠标指针）
#   3. 静默 800ms（注册表 SwipeCommitMs）后落定并打开选中应用（日志 松手选中）
#   4. 手指停在触摸板上不动（滑两格 → 停 600ms → 再滑两格）不得中途落定
#   5. 滑动开始后把光标移出 Dock，必须取消、不打开任何窗口
#
# 视觉验证（白色选中圈）见 tests\dock_swipe_shot.ps1 —— 那边会在滑动进行中
# 截一张 Dock 区域的图，便于确认圈的形状/位置。
#
# 说明：需要 Dock 日志可写（注册表 HKCU\Software\DesktopSuite\Dock\LogEnabled=1，
# 启动时读取）。测试会短暂移动光标并打开一个应用，结束后还原光标与前台窗口；
# 若运行期间有人在真的动鼠标，会被检测为「环境被占用」并跳过该项，不算失败。
#
# 用法：
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests\dock_swipe_test.ps1
#   ... -Delta -240          手动指定方向（默认正负各测一次，覆盖两个方向）
#   ... -LogPath <path>      手动指定 dock.log
#   ... -KeepForeground      不还原测试前的前台窗口（默认还原）
param(
    [int]$Delta = 0,
    [string]$LogPath = '',
    [switch]$KeepForeground
)

$ErrorActionPreference = 'Stop'

Add-Type @'
using System;
using System.Runtime.InteropServices;
public class Swipe {
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls, string win);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern uint SendInput(uint n, INPUT[] inputs, int size);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint msg, IntPtr wp, IntPtr lp);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X; public int Y; }
    [StructLayout(LayoutKind.Sequential)] public struct MOUSEINPUT {
        public int dx; public int dy; public uint mouseData; public uint dwFlags; public uint time; public IntPtr dwExtraInfo;
    }
    [StructLayout(LayoutKind.Sequential)] public struct INPUT {
        public uint type; public MOUSEINPUT mi;
    }

    // 用 SendInput 而不是 SetCursorPos：低层鼠标钩子只认真实输入事件，
    // SetCursorPos 只产生 WM_MOUSEMOVE，Dock 的钩子看不到它（收起态就不会展开）。
    public static void MoveTo(int x, int y) {
        int sw = GetSystemMetrics(0), sh = GetSystemMetrics(1);
        if (sw < 2 || sh < 2) return;
        INPUT[] inp = new INPUT[1];
        inp[0].type = 0;   // INPUT_MOUSE
        inp[0].mi.dx = (int)Math.Round(x * 65535.0 / (sw - 1));
        inp[0].mi.dy = (int)Math.Round(y * 65535.0 / (sh - 1));
        inp[0].mi.dwFlags = 0x0001 | 0x8000;   // MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE
        SendInput(1, inp, Marshal.SizeOf(typeof(INPUT)));
    }
}
'@

[Swipe]::SetProcessDPIAware() | Out-Null

$WM_MOUSEHWHEEL = 0x020E

# 注意：PowerShell 把 $null 绑给 [string] 参数时会变成空串，而 FindWindow 的
# 空串 = 「标题必须为空」（Dock 标题是 DesktopDock），必须用 [NullString]::Value。
$hwnd = [Swipe]::FindWindowW('DesktopDockWindow', [NullString]::Value)
if ($hwnd -eq [IntPtr]::Zero) { throw 'Dock 窗口没找到：请先启动 MyWigets（Dock 是其中一个组件）' }
if (-not [Swipe]::IsWindowVisible($hwnd)) { throw 'Dock 窗口不可见（全屏让位中？）' }

# Dock 日志路径与 LogInit 同口径：<exe 所在目录的上级>\logs\dock.log
# （部署版 C:\Users\<user>\Desktop\MyWigets-x64.exe → C:\Users\<user>\logs\dock.log）
if (-not $LogPath) {
    $dockPid = [uint32]0
    [Swipe]::GetWindowThreadProcessId($hwnd, [ref]$dockPid) | Out-Null
    $proc = Get-Process -Id $dockPid -ErrorAction SilentlyContinue
    if ($proc -and $proc.Path) {
        $LogPath = Join-Path (Split-Path -Parent (Split-Path -Parent $proc.Path)) 'logs\dock.log'
    }
    if (-not $LogPath -or -not (Test-Path $LogPath)) {
        $LogPath = Join-Path (Split-Path -Parent $PSScriptRoot) 'logs\dock.log'
    }
} else {
    $LogPath = (Resolve-Path $LogPath).Path
}
$logPath = $LogPath
if (-not (Test-Path $logPath)) { throw "日志文件不存在：$logPath（注册表 LogEnabled=0 时 Dock 不写日志，无法核对）" }
Write-Host ("[i] 日志：{0}" -f $logPath)

function Get-DockRect {
    $r = New-Object Swipe+RECT
    [Swipe]::GetWindowRect($hwnd, [ref]$r) | Out-Null
    return $r
}

function Get-Cursor {
    $p = New-Object Swipe+POINT
    [Swipe]::GetCursorPos([ref]$p) | Out-Null
    return $p
}

function Read-NewLog([int]$skip) {
    if (-not (Test-Path $logPath)) { return @() }
    $all = @(Get-Content -Path $logPath -Encoding UTF8)
    if ($skip -ge $all.Count) { return @() }
    return @($all[$skip..($all.Count - 1)])
}

function Read-LogCount {
    if (-not (Test-Path $logPath)) { return 0 }
    return @(Get-Content -Path $logPath -Encoding UTF8).Count
}

# 水平滚轮：delta 放在 wParam 的高 16 位（有符号），与窗口/钩子投递的格式一致
function Post-Swipe([int]$d) {
    $hi = $d -band 0xFFFF                      # 负数取补码低 16 位（-240 → 0xFF10）
    $wp = [IntPtr]([int64]$hi * 65536)         # 高 16 位；64 位 IntPtr 不会溢出
    [Swipe]::PostMessageW($hwnd, $WM_MOUSEHWHEEL, $wp, [IntPtr]::Zero) | Out-Null
}

# 把光标按住在 Dock 上；有人真的在动鼠标时重试几次，仍失败返回 $false
function Hold-Cursor([int]$x, [int]$y, [int]$tol = 4) {
    for ($i = 0; $i -lt 4; $i++) {
        [Swipe]::MoveTo($x, $y) | Out-Null
        Start-Sleep -Milliseconds 130
        $p = Get-Cursor
        if ([Math]::Abs($p.X - $x) -le $tol -and [Math]::Abs($p.Y - $y) -le $tol) { return $true }
    }
    return $false
}

$screenH = [Swipe]::GetSystemMetrics(1)
$r = Get-DockRect
$cx = [int](($r.Left + $r.Right) / 2)
$bottomY = $screenH - 1

# ---- 0) 先确保 Dock 展开：光标贴一下屏幕下缘触发条 ----
[Swipe]::MoveTo($cx, $bottomY) | Out-Null
Start-Sleep -Milliseconds 600
$r = Get-DockRect
$barY = $screenH - 35          # 图标行（毛玻璃底边之上）
$barX = [int](($r.Left + $r.Right) / 2)
Write-Host ("[0] Dock 窗口 = {0}  屏幕 = {1}x{2}  Dock 矩形 = {3},{4}..{5},{6}  图标行 y={7}" -f `
    $hwnd, [Swipe]::GetSystemMetrics(0), $screenH, $r.Left, $r.Top, $r.Right, $r.Bottom, $barY)

$cursor0 = Get-Cursor
$fg0 = [Swipe]::GetForegroundWindow()

$results = @()
$deltas = if ($Delta -ne 0) { @($Delta) } else { @(-240, 240) }

foreach ($d in $deltas) {
    $mark = Read-LogCount
    if (-not (Hold-Cursor $barX $barY)) {
        Write-Host ("[1] delta={0}  跳过：光标无法停在 Dock 上（有其它输入在抢）" -f $d) -ForegroundColor Yellow
        $results += [pscustomobject]@{ Delta = $d; Started = 0; Committed = 0; Picked = ''; Ok = $true; Skipped = $true }
        continue
    }
    $before = Get-Cursor
    Write-Host ("[1] 光标 = ({0},{1})  发送 2 次水平滚轮 delta={2}" -f $barX, $barY, $d)
    Post-Swipe $d
    Start-Sleep -Milliseconds 45
    Post-Swipe $d
    Start-Sleep -Milliseconds 60
    # 抬手：保持不动等静默兜底（注册表 SwipeCommitMs，默认 800ms）
    Start-Sleep -Milliseconds 1200
    $after = Get-Cursor
    $lines = Read-NewLog $mark
    $started = @($lines | Where-Object { $_.Contains('[滑动切换] 开始') })
    $committed = @($lines | Where-Object { $_.Contains('[滑动切换] 松手选中') })
    $picked = ''
    if ($committed.Count -gt 0) {
        $m = [regex]::Match($committed[-1], '松手选中：(.*?) → 打开全部窗口')
        if ($m.Success) { $picked = $m.Groups[1].Value }
    }
    # 「独立光标」验证：滑动期间物理鼠标一动不动（选中圈才是光标），
    # 光标只允许有 1~2px 的系统抖动。
    $cursorStayed = ([Math]::Abs($after.X - $before.X) -le 2) -and ([Math]::Abs($after.Y - $before.Y) -le 2)
    $ok = ($started.Count -gt 0 -and $committed.Count -gt 0 -and $cursorStayed)
    Write-Host ("    delta={0}  开始={1}  落定={2}  选中=[{3}]  物理光标({4},{5})→({6},{7}) 未动={8}  {9}" -f `
        $d, $started.Count, $committed.Count, $picked, `
        $before.X, $before.Y, $after.X, $after.Y, `
        $cursorStayed, $(if ($ok) { 'OK' } else { 'FAIL' }))
    if (-not $ok -and $started.Count -eq 0 -and $committed.Count -eq 0) {
        Write-Host '        提示：完全没收到事件 —— 大概率是光标在发消息前已被移走' -ForegroundColor Yellow
    }
    $results += [pscustomobject]@{ Delta = $d; Started = $started.Count; Committed = $committed.Count; Picked = $picked; Ok = $ok; Skipped = $false }
}

# ---- 1.5) 关键回归：手指停在触摸板上"思考"（不松手）不能打开应用 ----
# 滑两格 → 静默 600ms（< 800ms 兜底窗口、指针不动）→ 再滑两格 → 等落定。
# 正确行为：全程只有一次「开始」、一次「落定」，说明中间的停顿没有被当成抬手。
$mark = Read-LogCount
$ok15 = $true
if (-not (Hold-Cursor $barX $barY)) {
    Write-Host '[1.5] 跳过：光标无法停在 Dock 上（有其它输入在抢）' -ForegroundColor Yellow
} else {
    Post-Swipe 240
    Start-Sleep -Milliseconds 40
    Post-Swipe 240
    Start-Sleep -Milliseconds 600        # 手上的停顿：不许落定
    $paused = @(Read-NewLog $mark | Where-Object { $_.Contains('[滑动切换] 松手选中') }).Count
    Post-Swipe 240
    Start-Sleep -Milliseconds 40
    Post-Swipe 240
    Start-Sleep -Milliseconds 1200       # 这次才是真的抬手
    $lines = Read-NewLog $mark
    $started15 = @($lines | Where-Object { $_.Contains('[滑动切换] 开始') }).Count
    $committed15 = @($lines | Where-Object { $_.Contains('[滑动切换] 松手选中') }).Count
    $ok15 = ($paused -eq 0 -and $started15 -eq 1 -and $committed15 -eq 1)
    Write-Host ("[1.5] 停顿 600ms：停顿期间落定={0}（必须 0）  全程 开始={1} 落定={2}（各 1）  {3}" -f `
        $paused, $started15, $committed15, $(if ($ok15) { 'OK' } else { 'FAIL' }))
}

# ---- 2) 反向验证：滑动开始后把光标移出 Dock，静默后必须取消、不打开窗口 ----
$mark = Read-LogCount
$ok2 = $true
if (-not (Hold-Cursor $barX $barY)) {
    Write-Host '[2] 跳过：光标无法停在 Dock 上（有其它输入在抢）' -ForegroundColor Yellow
} else {
    Post-Swipe 240
    Start-Sleep -Milliseconds 40
    [Swipe]::MoveTo($barX, [int]($screenH / 2)) | Out-Null   # 移出 Dock
    Start-Sleep -Milliseconds 700
    $lines = Read-NewLog $mark
    $canceled = @($lines | Where-Object { $_.Contains('[滑动切换] 取消') })
    $committed2 = @($lines | Where-Object { $_.Contains('[滑动切换] 松手选中') })
    $ok2 = ($canceled.Count -gt 0 -and $committed2.Count -eq 0)
    Write-Host ("[2] 中途移出 Dock：取消={0} 落定={1}  {2}" -f $canceled.Count, $committed2.Count, $(if ($ok2) { 'OK' } else { 'FAIL' }))
}

if (-not $KeepForeground) {
    if ($fg0 -ne [IntPtr]::Zero) { [Swipe]::SetForegroundWindow($fg0) | Out-Null }
    [Swipe]::MoveTo($cursor0.X, $cursor0.Y) | Out-Null
}

Write-Host ''
$failed = @($results | Where-Object { -not $_.Ok }).Count + `
    $(if ($ok15) { 0 } else { 1 }) + `
    $(if ($ok2) { 0 } else { 1 })
$skipped = @($results | Where-Object { $_.Skipped }).Count
if ($failed -gt 0) {
    Write-Host ("结论：{0} 项失败（日志尾部见下）" -f $failed) -ForegroundColor Red
    Read-NewLog ([Math]::Max(0, (Read-LogCount) - 20)) | ForEach-Object { Write-Host "    $_" }
    exit 1
}
if ($skipped -gt 0) {
    Write-Host ("结论：通过，但有 {0} 项因输入冲突被跳过（空闲时重跑可得到完整结果）" -f $skipped) -ForegroundColor Yellow
    exit 0
}
Write-Host '结论：全部通过（滑动选取 → 白色选中圈移动、物理光标不动 → 停顿不误判 → 抬手落定打开窗口；中途离开 Dock 会取消）' -ForegroundColor Green
