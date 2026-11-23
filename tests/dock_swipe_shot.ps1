# dock_swipe_shot.ps1 —— 滑动进行中截一张 Dock 区域的图，用来确认「白色选中圈」
#
# 做法：把光标放到 Dock 栏上（SendInput，钩子可见），然后每 90ms 投递一次
# 水平滚轮（WM_MOUSEHWHEEL）—— 每次都会重置「抬手静默」定时器，所以整个
# 截图期间选取态一直保持；滑动进行中把 Dock 区域抓成 PNG。
# 抓完停止投递，静默 800ms（SwipeCommitMs）后 Dock 会自己落定并打开选中应用（这是正常行为）。
#
# 用法：
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests\dock_swipe_shot.ps1
#   ... -Out logs\dock_swipe_ring.png -Delta 240 -Steps 4
param(
    [string]$Out = '',
    [int]$Delta = 240,
    [int]$Steps = 6
)

$ErrorActionPreference = 'Stop'

Add-Type -AssemblyName System.Drawing

Add-Type @'
using System;
using System.Runtime.InteropServices;
public class Shot {
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls, string win);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
    [DllImport("user32.dll")] public static extern uint SendInput(uint n, INPUT[] inputs, int size);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint msg, IntPtr wp, IntPtr lp);
    [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X; public int Y; }
    [StructLayout(LayoutKind.Sequential)] public struct MOUSEINPUT {
        public int dx; public int dy; public uint mouseData; public uint dwFlags; public uint time; public IntPtr dwExtraInfo;
    }
    [StructLayout(LayoutKind.Sequential)] public struct INPUT { public uint type; public MOUSEINPUT mi; }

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

[Shot]::SetProcessDPIAware() | Out-Null
$WM_MOUSEHWHEEL = 0x020E
$root = Split-Path -Parent $PSScriptRoot
if (-not $Out) { $Out = Join-Path $root 'logs\dock_swipe_ring.png' }
$Out = [System.IO.Path]::GetFullPath($Out)
$null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Out)

$hwnd = [Shot]::FindWindowW('DesktopDockWindow', [NullString]::Value)
if ($hwnd -eq [IntPtr]::Zero) { throw 'Dock 窗口没找到：请先启动 MyWigets' }

function Get-Rect {
    $r = New-Object Shot+RECT
    [Shot]::GetWindowRect($hwnd, [ref]$r) | Out-Null
    return $r
}

$screenH = [Shot]::GetSystemMetrics(1)

# 先把 Dock 叫出来（贴一下屏幕下缘触发条），等它展开
$r = Get-Rect
[Shot]::MoveTo([int](($r.Left + $r.Right) / 2), $screenH - 1) | Out-Null
Start-Sleep -Milliseconds 700
$r = Get-Rect
$barX = [int](($r.Left + $r.Right) / 2)
$barY = $r.Bottom - 45

# 光标放到图标行上（真实输入 -> 钩子看到 -> 保持展开）
[Shot]::MoveTo($barX, $barY) | Out-Null
Start-Sleep -Milliseconds 300

# 开始投递滑动事件：先投一次让选中圈出现，再截图；期间持续投递保持选取态
$hi = $Delta -band 0xFFFF
$wp = [IntPtr]([int64]$hi * 65536)
[Shot]::PostMessageW($hwnd, $WM_MOUSEHWHEEL, $wp, [IntPtr]::Zero) | Out-Null
Start-Sleep -Milliseconds 120

$captured = $false
for ($i = 0; $i -lt $Steps; $i++) {
    [Shot]::PostMessageW($hwnd, $WM_MOUSEHWHEEL, $wp, [IntPtr]::Zero) | Out-Null
    if (-not $captured -and $i -ge 1) {
        # 截图范围：整窗（含阴影留白，便于看清圈相对毛玻璃的位置）
        $r = Get-Rect
        $w = $r.Right - $r.Left
        $h = $r.Bottom - $r.Top
        $bmp = New-Object System.Drawing.Bitmap $w, $h
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $g.CopyFromScreen($r.Left, $r.Top, 0, 0, $bmp.Size)
        $g.Dispose()
        $bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
        $bmp.Dispose()
        $captured = $true
        Write-Host ("[i] 已截图：{0}（窗口 {1},{2} {3}x{4}）" -f $Out, $r.Left, $r.Top, $w, $h)
    }
    Start-Sleep -Milliseconds 90
}

if (-not $captured) { Write-Warning '没有截到图' ; exit 1 }
Write-Host '[i] 事件停止投递：静默 800ms（SwipeCommitMs）后 Dock 会落定并打开选中应用（正常行为）'
Start-Sleep -Milliseconds 950
Write-Host ("[i] 完成：{0} ({1} 字节)" -f $Out, (Get-Item $Out).Length)
