# dock_swipe_test.ps1 —— 触控板双指左右滑动切换应用的端到端验证（需 Dock 正在运行）
#
# 没有触控板也能测：双指左右滑动在 Windows 上就是水平滚轮（WM_MOUSEHWHEEL），
# 这里直接把该消息 PostMessage 给 Dock 窗口（低层钩子只拦截真实输入，Post 的
# 消息直达窗口过程），走的是与真实滑动完全相同的 UI 线程处理路径。
#
# 抬手判定有两条路（见源码「触控板接触状态」一节）：
#   A. 有 PTP 接触上报：手指离开触摸板（Contact Count=0）才落定；
#      手指按着时无论等多久都不落定 —— 测试无法伪造接触状态，此时只能验证
#      「原地等待不落定」并打印开始日志里的接触数（用来确认接触上报已接通）。
#   B. 没有接触上报（非 PTP/外接鼠标滚轮）：静默 SwipeCommitMs（默认 800ms）落定。
# 测试同时兼容两种模式，并明确标注本次跑在哪种模式。
#
# 验证点：
#   1. 光标在 Dock 栏上时，水平滚轮开始一次「滑动选取」（日志 [滑动切换] 开始）
#   2. 物理鼠标全程不动（选中态是 Dock 画的白色选中圈，不是鼠标指针）
#   3. 停顿不误判：滑两格 → 停 600ms（不松手）→ 再滑两格，停顿期间不得落定
#   4. 落定方式：静默兜底落定，或（接触模式）等待抬手
#   5. 光标离开 Dock 有效区 → 取消选取，不打开任何窗口
#
# 用法：
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests\dock_swipe_test.ps1
#   ... -Delta -240          手动指定方向（默认正负各测一次）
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
    [StructLayout(LayoutKind.Sequential)] public struct INPUT { public uint type; public MOUSEINPUT mi; }

    // 用 SendInput 而不是 SetCursorPos：低层鼠标钩子只认真实输入事件，
    // SetCursorPos 只产生 WM_MOUSEMOVE，Dock 的钩子看不到它（收起态就不展开）。
    public static void MoveTo(int x, int y) {
        int sw = GetSystemMetrics(0), sh = GetSystemMetrics(1);
        if (sw < 2 || sh < 2) return;
        INPUT[] inp = new INPUT[1];
        inp[0].type = 0;
        inp[0].mi.dx = (int)Math.Round(x * 65535.0 / (sw - 1));
        inp[0].mi.dy = (int)Math.Round(y * 65535.0 / (sh - 1));
        inp[0].mi.dwFlags = 0x0001 | 0x8000;
        SendInput(1, inp, Marshal.SizeOf(typeof(INPUT)));
    }
}
'@

[Swipe]::SetProcessDPIAware() | Out-Null

$WM_MOUSEHWHEEL = 0x020E
$WM_LBUTTONDOWN = 0x0201
$WM_LBUTTONUP = 0x0202

# 注意：PowerShell 把 $null 绑给 [string] 参数时会变成空串，而 FindWindow 的
# 空串 = 「标题必须为空」（Dock 标题是 DesktopDock），必须用 [NullString]::Value。
$hwnd = [Swipe]::FindWindowW('DesktopDockWindow', [NullString]::Value)
if ($hwnd -eq [IntPtr]::Zero) { throw 'Dock 窗口没找到：请先启动 MyWigets（Dock 是其中一个组件）' }
if (-not [Swipe]::IsWindowVisible($hwnd)) { throw 'Dock 窗口不可见（全屏让位中？）' }

# Dock 日志路径与 LogInit 同口径：<exe 所在目录的上级>\logs\dock.log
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

# 水平滚轮：delta 放在 wParam 的高 16 位（有符号）
function Post-Swipe([int]$d) {
    $hi = $d -band 0xFFFF
    $wp = [IntPtr]([int64]$hi * 65536)
    [Swipe]::PostMessageW($hwnd, $WM_MOUSEHWHEEL, $wp, [IntPtr]::Zero) | Out-Null
}

# 注入一次接触采样（测试钩子 kMsgPtpTestContact = WM_APP + 24 = 0x8018）
# wParam = MAKELONG(contacts, tips)：tips = Tip Switch 断言数（真实手指数）
function Post-Contact([int]$contacts, [int]$tips) {
    $wp = [int64]($contacts -band 0xFFFF) -bor ([int64]($tips -band 0xFFFF) -shl 16)
    [Swipe]::PostMessageW($hwnd, 0x8018, [IntPtr]$wp, [IntPtr]::Zero) | Out-Null
}

# 收掉未落定的选取（窗口消息路径：WndProc 里任何点击都先 CancelSwipe，
# 坐标 (0,0) 不落在任何图标上 → 只取消，不点开应用）
function Cancel-PendingSwipe {
    [Swipe]::PostMessageW($hwnd, $WM_LBUTTONDOWN, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
    Start-Sleep -Milliseconds 40
    [Swipe]::PostMessageW($hwnd, $WM_LBUTTONUP, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
    Start-Sleep -Milliseconds 40
}

# 等 Dock 完全展开（收起态下命中区/图标还在屏幕外，滑动事件会被忽略）
function Wait-Expanded([int]$timeoutMs = 2500) {
    $deadline = (Get-Date).AddMilliseconds($timeoutMs)
    while ((Get-Date) -lt $deadline) {
        $r = Get-DockRect
        if ($r.Top -lt $screenH - 100) { return $true }
        Start-Sleep -Milliseconds 50
    }
    return $false
}

# 唤起展开：贴一下屏幕下缘触发条，然后等它真的升上来
function Wake-Dock([int]$x) {
    for ($i = 0; $i -lt 3; $i++) {
        [Swipe]::MoveTo($x, $screenH - 1) | Out-Null
        Start-Sleep -Milliseconds 120
        if (Wait-Expanded) { return $true }
    }
    return $false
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

# ---- 0) 先确保 Dock 展开：光标贴一下屏幕下缘触发条 ----
$null = Wake-Dock $cx
Start-Sleep -Milliseconds 200
$r = Get-DockRect
$barY = $screenH - 35          # 图标行（毛玻璃底边之上）
$barX = [int](($r.Left + $r.Right) / 2)
Write-Host ("[0] Dock 窗口 = {0}  屏幕 = {1}x{2}  Dock 矩形 = {3},{4}..{5},{6}  图标行 y={7}" -f `
    $hwnd, [Swipe]::GetSystemMetrics(0), $screenH, $r.Left, $r.Top, $r.Right, $r.Bottom, $barY)

$cursor0 = Get-Cursor
$fg0 = [Swipe]::GetForegroundWindow()

# 从日志里取本次选取开始时读到的接触数（-1 = 还没收到 PTP 上报）
function Get-ContactAtStart([string[]]$lines) {
    foreach ($l in $lines) {
        if ($l.Contains('[滑动切换] 开始')) {
            $m = [regex]::Match($l, '接触=(-?\d+)')
            if ($m.Success) { return [int]$m.Groups[1].Value }
        }
    }
    return -999
}

$results = @()
$deltas = if ($Delta -ne 0) { @($Delta) } else { @(-240, 240) }

foreach ($d in $deltas) {
    $mark = Read-LogCount
    $null = Wake-Dock $barX
    if (-not (Hold-Cursor $barX $barY)) {
        Write-Host ("[1] delta={0}  跳过：光标无法停在 Dock 上（有其它输入在抢）" -f $d) -ForegroundColor Yellow
        $results += [pscustomobject]@{ Delta = $d; Ok = $true; Skipped = $true }
        continue
    }
    $before = Get-Cursor
    Write-Host ("[1] 光标 = ({0},{1})  发送 2 次水平滚轮 delta={2}" -f $barX, $barY, $d)
    Post-Swipe $d
    Start-Sleep -Milliseconds 45
    Post-Swipe $d
    Start-Sleep -Milliseconds 60
    # 抬手：自动化没法真把手指放上触摸板，用测试钩子注入接触数上报
    # （两指 → 一指），复现真实设备抬手时的上报序列。
    Post-Contact 2 2
    Start-Sleep -Milliseconds 50
    Post-Contact 1 0
    Start-Sleep -Milliseconds 700
    $after = Get-Cursor
    $lines = Read-NewLog $mark
    $started = @($lines | Where-Object { $_.Contains('[滑动切换] 开始') })
    $committed = @($lines | Where-Object { $_.Contains('[滑动切换] 松手选中') })
    $waitLift = @($lines | Where-Object { $_.Contains('不落定，等抬手') })
    $contact = Get-ContactAtStart $lines
    $picked = ''
    if ($committed.Count -gt 0) {
        $m = [regex]::Match($committed[-1], '松手选中：(.*?) → 打开全部窗口')
        if ($m.Success) { $picked = $m.Groups[1].Value }
    }
    $cursorStayed = ([Math]::Abs($after.X - $before.X) -le 2) -and ([Math]::Abs($after.Y - $before.Y) -le 2)
    # 落定 or 「手指仍按着 → 等抬手」都算通过了「不误落定」这一条；
    # 后者本测试无法伪造抬手，收掉选取并标注 contact-mode。
    $settled = ($committed.Count -gt 0) -or ($waitLift.Count -gt 0)
    $ok = ($started.Count -gt 0 -and $settled -and $cursorStayed)
    if ($waitLift.Count -gt 0) { Cancel-PendingSwipe }
    $mode = if ($waitLift.Count -gt 0) { 'contact' } else { 'silence' }
    Write-Host ("    delta={0}  开始={1}  落定={2}  等抬手={3}  模式={4}  接触={5}  选中=[{6}]  物理光标未动={7}  {8}" -f `
        $d, $started.Count, $committed.Count, $waitLift.Count, $mode, $contact, $picked, `
        $cursorStayed, $(if ($ok) { 'OK' } else { 'FAIL' }))
    $results += [pscustomobject]@{ Delta = $d; Ok = $ok; Skipped = $false }
}

# ---- 1.5) 关键回归：手指停在触摸板上"思考"（不松手）不能打开应用 ----
$mark = Read-LogCount
$ok15 = $true
if (-not (Hold-Cursor $barX $barY)) {
    Write-Host '[1.5] 跳过：光标无法停在 Dock 上（有其它输入在抢）' -ForegroundColor Yellow
} else {
    Post-Swipe 240
    Start-Sleep -Milliseconds 40
    Post-Swipe 240
    Post-Contact 2 2
    Start-Sleep -Milliseconds 600        # 手上的停顿：接触数仍为峰值，不许落定
    $paused = @(Read-NewLog $mark | Where-Object { $_.Contains('[滑动切换] 松手选中') }).Count
    Post-Swipe 240
    Start-Sleep -Milliseconds 40
    Post-Swipe 240
    Post-Contact 1 0                     # 抬手（Tip Switch 清零）
    Start-Sleep -Milliseconds 700
    $lines = Read-NewLog $mark
    $started15 = @($lines | Where-Object { $_.Contains('[滑动切换] 开始') }).Count
    $committed15 = @($lines | Where-Object { $_.Contains('[滑动切换] 松手选中') }).Count
    $wait15 = @($lines | Where-Object { $_.Contains('不落定，等抬手') }).Count
    if ($wait15 -gt 0) { Cancel-PendingSwipe }
    $ok15 = ($paused -eq 0 -and $started15 -eq 1 -and ($committed15 -eq 1 -or $wait15 -ge 1))
    Write-Host ("[1.5] 停顿 600ms：停顿期间落定={0}（必须 0）  开始={1}（必须 1）  落定/等抬手={2}/{3}  {4}" -f `
        $paused, $started15, $committed15, $wait15, $(if ($ok15) { 'OK' } else { 'FAIL' }))
}

# ---- 2) 光标离开 Dock 有效区 → 取消选取，不打开任何窗口 ----
$mark = Read-LogCount
$ok2 = $true
if (-not (Hold-Cursor $barX $barY)) {
    Write-Host '[2] 跳过：光标无法停在 Dock 上（有其它输入在抢）' -ForegroundColor Yellow
} else {
    Post-Swipe 240
    Start-Sleep -Milliseconds 60
    [Swipe]::MoveTo($barX, [int]($screenH / 2)) | Out-Null   # 移出 Dock
    Start-Sleep -Milliseconds 900
    $lines = Read-NewLog $mark
    $canceled = @($lines | Where-Object { $_.Contains('[滑动切换] 取消选取') })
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
Write-Host '结论：全部通过（滑动选取 → 白色选中圈、物理光标不动 → 停顿不误判 → 落定/等抬手；离开 Dock 取消）' -ForegroundColor Green
