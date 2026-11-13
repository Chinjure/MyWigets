# tests/topbar_focus_follow_test.ps1
#
# 回归验证：顶栏的「聚焦应用」无条件跟随 Windows 当前聚焦的窗口所在的应用。
#
# 规则（src/topbar_main.cpp 的 UpdateTarget）：GetForegroundWindow() 属于哪个
# 应用，顶栏目标就是那个窗口、标签条就是那个应用打开的全部窗口；没有任何
# "粘住旧应用"的状态。最小化当前窗口后 Windows 会把前台让给下一个窗口，
# 顶栏必须立刻跟过去，而不是继续显示被最小化的应用。
#
# 判定手段（两条内部查询，等价于用户看到的聚焦指示）：
#   - kDockFocusQueryMsg（WM_APP+16，wParam = 待判定窗口）：
#     1 = 该窗口属于顶栏当前目标应用，0 = 否（-1 = 顶栏无应答）；
#   - kDockTargetQueryMsg（WM_APP+19）：返回顶栏当前目标窗口 HWND。
#
# 用例窗口：同一份 C++ 源码（tests/alt_tab_victim.cpp）编译成两个**不同
# 文件名**的 exe（app_a.exe / app_b.exe）。顶栏按进程名判断"同一个应用"，
# 不同文件名才会被当成两个应用；同名进程只能验证同应用多窗口，验证不了
# "换应用"。窗口用完即关，不碰用户已开窗口。
#
# 用例：
#   1) 聚焦 A              → 顶栏目标 = A，B 不是聚焦应用
#   2) 聚焦 B              → 顶栏目标 = B（无条件跟随应用切换）
#   3) 最小化 B（前台 → A）→ 顶栏立刻跟到 A，不再停在 B（核心回归）
#   4) 还原并聚焦 B        → 顶栏目标 = B
#
# 退出码：0 = 全部 PASS，1 = 有 FAIL（旧 exe 在用例 3 应当 FAIL）。
# 前置条件：MyWigets 正在运行（DesktopTopBarWindow 存在）且已是新版本。
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$outDir = Join-Path $root 'bin\focus_follow'
$srcFile = Join-Path $root 'tests\alt_tab_victim.cpp'
$exeA = Join-Path $outDir 'app_a.exe'
$exeB = Join-Path $outDir 'app_b.exe'
$readyA = Join-Path $outDir 'ready_a.txt'
$readyB = Join-Path $outDir 'ready_b.txt'
$hbA = Join-Path $outDir 'hb_a.bin'
$hbB = Join-Path $outDir 'hb_b.bin'

Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Runtime.InteropServices;

public class TB {
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool AttachThreadInput(uint idAttach, uint idAttachTo, bool fAttach);
  [DllImport("user32.dll")] public static extern IntPtr SetFocus(IntPtr h);
  [DllImport("kernel32.dll")] public static extern uint GetCurrentThreadId();
  [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
  [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint msg, IntPtr wp, IntPtr lp);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessageTimeoutW(IntPtr h, uint msg, IntPtr wp, IntPtr lp, uint flags, uint timeout, out IntPtr result);
  public delegate bool EnumProc(IntPtr h, IntPtr l);

  public static IntPtr FindByClass(string cls) {
    IntPtr found = IntPtr.Zero;
    EnumWindows((h, l) => {
      var c = new StringBuilder(128); GetClassNameW(h, c, 128);
      if (c.ToString() == cls) { found = h; return false; }
      return true;
    }, IntPtr.Zero);
    return found;
  }

  // 查询顶栏：probe 是否属于其当前目标应用（1 = 是，0 = 否，-1 = 无应答）
  public static int BarTargets(IntPtr probe) {
    IntPtr bar = FindByClass("DesktopTopBarWindow");
    if (bar == IntPtr.Zero) return -1;
    IntPtr res;
    IntPtr ok = SendMessageTimeoutW(bar, 0x8000 + 16, probe, IntPtr.Zero,
                                    0x0002 | 0x0001, 800, out res);
    if (ok == IntPtr.Zero) return -1;
    return res == IntPtr.Zero ? 0 : 1;
  }

  // 查询顶栏当前目标窗口（0 = 无目标）
  public static IntPtr BarTargetHwnd() {
    IntPtr bar = FindByClass("DesktopTopBarWindow");
    if (bar == IntPtr.Zero) return IntPtr.Zero;
    IntPtr res;
    IntPtr ok = SendMessageTimeoutW(bar, 0x8000 + 19, IntPtr.Zero, IntPtr.Zero,
                                    0x0002 | 0x0001, 800, out res);
    if (ok == IntPtr.Zero) return IntPtr.Zero;
    return res;
  }

  // 可靠的前台切换：附加到当前前台线程与目标线程的输入队列后再
  // SetForegroundWindow/SetFocus。只用 Alt 轻敲 + SetForegroundWindow
  // 时，系统可能只更新调用线程看到的"前台"而不真正激活（也就不会产生
  // EVENT_SYSTEM_FOREGROUND），测试会误判成顶栏没跟随。
  public static bool ForceForeground(IntPtr h) {
    IntPtr fg = GetForegroundWindow();
    uint self = GetCurrentThreadId();
    uint fgPid, targetPid;
    uint fgThread = fg == IntPtr.Zero ? 0 : GetWindowThreadProcessId(fg, out fgPid);
    uint targetThread = GetWindowThreadProcessId(h, out targetPid);
    bool attachFg = fgThread != 0 && fgThread != self && AttachThreadInput(self, fgThread, true);
    bool attachTarget = targetThread != self && targetThread != fgThread && AttachThreadInput(self, targetThread, true);
    SetForegroundWindow(h);
    SetFocus(h);
    bool ok = GetForegroundWindow() == h;
    if (attachTarget) AttachThreadInput(self, targetThread, false);
    if (attachFg) AttachThreadInput(self, fgThread, false);
    return ok;
  }

  public static string Describe(IntPtr h) {
    if (h == IntPtr.Zero) return "(null)";
    var cls = new StringBuilder(128); GetClassNameW(h, cls, 128);
    var t = new StringBuilder(128); GetWindowTextW(h, t, 128);
    string title = t.ToString();
    if (title.Length > 30) title = title.Substring(0, 30);
    uint pid; GetWindowThreadProcessId(h, out pid);
    return string.Format("0x{0:X} [{1}] pid={2} \"{3}\"", h.ToInt64(), cls.ToString(), pid, title);
  }
}
'@ -Language CSharp

$fails = 0
function Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host ("PASS  {0}  {1}" -f $name, $detail) }
    else { Write-Host ("FAIL  {0}  {1}" -f $name, $detail) -ForegroundColor Red; $script:fails++ }
}

if ([TB]::FindByClass('DesktopTopBarWindow') -eq [IntPtr]::Zero) {
    Write-Host 'FAIL  顶栏未运行' -ForegroundColor Red
    exit 1
}

function Find-VsDevCmd {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $vswhere) {
        $vsPath = & $vswhere -latest -products * `
            -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
            -property installationPath
        if ($vsPath) {
            $candidate = Join-Path $vsPath 'Common7\Tools\VsDevCmd.bat'
            if (Test-Path $candidate) { return $candidate }
        }
    }
    return $null
}

# ---- 编译两个不同文件名的 victim（= 两个不同的应用）----
$vsDevCmd = Find-VsDevCmd
if (-not $vsDevCmd -and -not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    throw 'MSVC not found. Run from "x64 Native Tools Command Prompt" or install the VS C++ workload.'
}

$null = New-Item -ItemType Directory -Force -Path $outDir
$bat = Join-Path $env:TEMP 'mywigets_focus_follow_build.bat'
$lines = @('@echo off', 'setlocal')
if ($vsDevCmd) {
    $lines += "call `"$vsDevCmd`" -no_logo -arch=x64"
    $lines += 'if errorlevel 1 exit /b 1'
}
$lines += "cd /d `"$root`""
foreach ($exe in @($exeA, $exeB)) {
    $lines += "cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /permissive- /utf-8 " +
              "/DUNICODE /D_UNICODE /DNOMINMAX " +
              "/Fe:`"$exe`" `"$srcFile`" " +
              "/link /SUBSYSTEM:WINDOWS user32.lib shell32.lib"
    $lines += 'if errorlevel 1 exit /b 1'
}
$lines += 'endlocal'
Set-Content -Path $bat -Value $lines -Encoding Ascii
& cmd.exe /d /c $bat
$buildCode = $LASTEXITCODE
Remove-Item -Path $bat -Force -ErrorAction SilentlyContinue
if ($buildCode -ne 0) {
    throw "victim build failed, exit code: $buildCode"
}

function Start-Victim([string]$exe, [string]$ready, [string]$hb) {
    Remove-Item -Path $ready, $hb -Force -ErrorAction SilentlyContinue
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $exe
    $psi.UseShellExecute = $false
    $psi.Arguments = '"' + $ready + '" "' + $hb + '"'
    return [System.Diagnostics.Process]::Start($psi)
}

function Wait-Ready([string]$ready) {
    $deadline = (Get-Date).AddSeconds(8)
    while ((Get-Date) -lt $deadline) {
        if (Test-Path $ready) { break }
        Start-Sleep -Milliseconds 100
    }
    if (-not (Test-Path $ready)) { throw "ready 文件未出现：$ready" }
    $parts = @((Get-Content -Raw -Path $ready).Trim() -split '\s+')
    if ($parts.Count -lt 2) { throw "ready 文件格式错误：$ready" }
    return [IntPtr]([Convert]::ToInt64($parts[1].Substring(2), 16))
}

# 轮询顶栏目标直到等于期望窗口（或超时）。判据只认顶栏自己的目标：
# 测试进程的 GetForegroundWindow 在切换瞬间可能滞后，不能作为 PASS/FAIL
# 依据（顶栏有事件驱动 + 每秒兜底，最多 1s 内收敛）。
function Wait-Target([IntPtr]$want, [int]$timeoutMs = 2500) {
    $deadline = (Get-Date).AddMilliseconds($timeoutMs)
    $last = [IntPtr]::Zero
    while ((Get-Date) -lt $deadline) {
        $last = [TB]::BarTargetHwnd()
        if ($last -eq $want) { return $want }
        Start-Sleep -Milliseconds 100
    }
    return $last
}

$procA = $null
$procB = $null
$A = [IntPtr]::Zero
$B = [IntPtr]::Zero
try {
    $procA = Start-Victim $exeA $readyA $hbA
    $procB = Start-Victim $exeB $readyB $hbB
    $A = Wait-Ready $readyA
    $B = Wait-Ready $readyB
    Start-Sleep -Milliseconds 600

    $descA = [TB]::Describe($A)
    $descB = [TB]::Describe($B)
    Check '创建两个不同应用的测试窗口' (($A -ne [IntPtr]::Zero) -and ($B -ne [IntPtr]::Zero) -and ($A -ne $B)) ("A = $descA ; B = $descB")

    # ---- 1) 聚焦 A → 顶栏目标 = A ----
    [void][TB]::ForceForeground($A)
    $target = Wait-Target $A
    Check '顶栏目标窗口 = A' ($target -eq $A) ("target = " + [TB]::Describe($target) + " ; 本进程看到的前台 = " + [TB]::Describe([TB]::GetForegroundWindow()))
    Check '顶栏聚焦应用 = A' ([TB]::BarTargets($A) -eq 1) ("BarTargets(A) = " + [TB]::BarTargets($A) + " （期望 1）")
    Check 'B 不是顶栏聚焦应用' ([TB]::BarTargets($B) -eq 0) ("BarTargets(B) = " + [TB]::BarTargets($B) + " （期望 0）")

    # ---- 2) 聚焦 B → 顶栏目标 = B（无条件跟随应用切换）----
    [void][TB]::ForceForeground($B)
    $target = Wait-Target $B
    Check '顶栏目标窗口切到 B' ($target -eq $B) ("target = " + [TB]::Describe($target) + " ; 本进程看到的前台 = " + [TB]::Describe([TB]::GetForegroundWindow()))
    Check '顶栏聚焦应用 = B' ([TB]::BarTargets($B) -eq 1) ("BarTargets(B) = " + [TB]::BarTargets($B) + " （期望 1）")
    Check 'A 不再是顶栏聚焦应用' ([TB]::BarTargets($A) -eq 0) ("BarTargets(A) = " + [TB]::BarTargets($A) + " （期望 0）")

    # ---- 3) 最小化 B → Windows 把前台交给 A，顶栏必须跟过去 ----
    # 先把 MRU 顺序固定成 B → A：先后聚焦 A、B，最小化 B 时系统激活的
    # 下一张窗口就是 A，判据确定。
    [void][TB]::ForceForeground($A)
    [void](Wait-Target $A)
    [void][TB]::ForceForeground($B)
    [void](Wait-Target $B)
    [void][TB]::ShowWindow($B, 6)  # SW_MINIMIZE
    $target = Wait-Target $A
    Check '不再粘住被最小化的 B' ([TB]::BarTargets($B) -eq 0) ("BarTargets(B) = " + [TB]::BarTargets($B) + " （期望 0）")
    Check '顶栏目标跟到接替前台的 A' ($target -eq $A) ("target = " + [TB]::Describe($target))

    # ---- 4) 还原并聚焦 B → 顶栏跟回 B ----
    [void][TB]::ShowWindow($B, 9)  # SW_RESTORE
    [void][TB]::ForceForeground($B)
    $target = Wait-Target $B
    Check '还原并聚焦 B 后顶栏跟回 B' (($target -eq $B) -and ([TB]::BarTargets($B) -eq 1)) ("target = " + [TB]::Describe($target))
} finally {
    foreach ($h in @($A, $B)) {
        if ($h -ne [IntPtr]::Zero -and [TB]::IsWindow($h)) {
            [void][TB]::PostMessageW($h, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)  # WM_CLOSE
        }
    }
    Start-Sleep -Milliseconds 400
    foreach ($p in @($procA, $procB)) {
        if ($p -and -not $p.HasExited) {
            try { $p.Kill() } catch { }
        }
    }
}

Write-Host ""
if ($fails -eq 0) { Write-Host 'ALL PASS' -ForegroundColor Green; exit 0 }
Write-Host ("{0} FAIL" -f $fails) -ForegroundColor Red
exit 1
