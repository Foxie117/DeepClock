# Build with "build.cmd tray-test", close the normal app, then start
# build\DeepClockCheck.exe /tray. Only the test build exposes the status API
# and keeps settings (including the UAC preference and startup) in memory.
[CmdletBinding()]
param(
    [switch]$ExitCheck,
    [switch]$ShowPreview,
    [switch]$SwitchLanguage,
    [switch]$Cpu
)

$ErrorActionPreference = 'Stop'
if ($ExitCheck -and ($ShowPreview -or $SwitchLanguage -or $Cpu)) {
    throw 'Run -ExitCheck separately from the other checks.'
}
$root = Split-Path $PSScriptRoot -Parent
$test = Join-Path $root 'build\DeepClockCheck.exe'

if (-not ('DeepClockTrayTest' -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class DeepClockTrayTest {
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]
    public static extern IntPtr FindWindow(string cls,IntPtr title);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h,out uint id);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h,uint msg,UIntPtr w,IntPtr l);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h,IntPtr dc,uint flags);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h,out SizeRect r);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] public static extern int GetGuiResources(IntPtr h,int flags);
    [StructLayout(LayoutKind.Sequential)] public struct SizeRect {public int left,top,right,bottom;}

    [DllImport("user32.dll",CharSet=CharSet.Unicode)]
    static extern IntPtr SendMessageTimeout(IntPtr h,uint msg,UIntPtr w,IntPtr l,
                                             uint flags,uint ms,out UIntPtr result);
    public static int? Read(IntPtr h,uint field) {
        UIntPtr result;
        if (SendMessageTimeout(h,0x800A,(UIntPtr)field,IntPtr.Zero,2,800,out result) == IntPtr.Zero)
            return null;
        return unchecked((int)result.ToUInt64()); // Signed CPU errors.
    }
}
"@
}

$h = [DeepClockTrayTest]::FindWindow('DeepClock.AK620.Main',[IntPtr]::Zero)
[uint32]$owner = 0
[void][DeepClockTrayTest]::GetWindowThreadProcessId($h,[ref]$owner)
if (!$owner) {throw 'Start build\DeepClockCheck.exe /tray first.'}
$p = Get-Process -Id $owner
if ($p.Path -ne $test -or [DeepClockTrayTest]::Read($h,0) -ne 0xDC01) {
    throw 'Refusing to control a normal build. Use build.cmd tray-test and the isolated test executable.'
}

# These selectors match the test-only WM_APP + 10 handler in main.cpp.
$usbError = 1
$degrees = 2
$cpuError = 3
$helperRunning = 4
$mode = 5
$english = 6
$second = 7
$sampleMode = 8
$guideDone = 9

function Assert-TestWindow {
    [uint32]$current = 0
    [void][DeepClockTrayTest]::GetWindowThreadProcessId($h,[ref]$current)
    if ($p.HasExited -or $current -ne $owner) {throw 'The test window closed unexpectedly.'}
}
function Read-TestField([uint32]$Field) {
    $result = [DeepClockTrayTest]::Read($h,$Field)
    if ($null -eq $result) {throw "Test window did not respond for field $Field."}
    return $result
}
function Send-TestMessage([uint32]$Message,[uint32]$Word) {
    Assert-TestWindow
    if (![DeepClockTrayTest]::PostMessage($h,$Message,[UIntPtr]$Word,[IntPtr]::Zero)) {
        throw 'Test message rejected.'
    }
}
function Wait-TestCondition([string]$Failure,[scriptblock]$Ready,[int]$TimeoutMs = 8000) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    do {
        Assert-TestWindow
        if (& $Ready) {return}
        Start-Sleep -Milliseconds 100
    } while ($timer.ElapsedMilliseconds -lt $TimeoutMs)
    throw $Failure
}
function Write-CheckMetrics {
    $p.Refresh()
    $p | Select-Object Id,CPU,PrivateMemorySize64,WorkingSet64,HandleCount,
        @{n='GDI';e={[DeepClockTrayTest]::GetGuiResources($_.Handle,0)}},
        @{n='User';e={[DeepClockTrayTest]::GetGuiResources($_.Handle,1)}}
}
function Save-TestPreview([string]$Name) {
    Add-Type -AssemblyName System.Drawing
    $oldDpi = [DeepClockTrayTest]::SetThreadDpiAwarenessContext([IntPtr](-4))
    $bitmap = $canvas = $null
    try {
        $r = New-Object DeepClockTrayTest+SizeRect
        if (![DeepClockTrayTest]::GetClientRect($h,[ref]$r)) {throw 'Cannot get settings window size.'}
        $bitmap = [System.Drawing.Bitmap]::new($r.right,$r.bottom)
        $canvas = [System.Drawing.Graphics]::FromImage($bitmap)
        # Visibility may precede the first composited frame on a remote desktop.
        # PrintWindow can report success for a completely black client area.
        Wait-TestCondition 'Preview remained blank.' {
            $dc = $canvas.GetHdc()
            try {
                if (![DeepClockTrayTest]::PrintWindow($h,$dc,3)) {return $false}
            } finally { $canvas.ReleaseHdc($dc) }
            $background = $bitmap.GetPixel(2,2).ToArgb()
            for ($y=8; $y -lt $bitmap.Height; $y+=16) {
                for ($x=8; $x -lt $bitmap.Width; $x+=16) {
                    if ($bitmap.GetPixel($x,$y).ToArgb() -ne $background) {return $true}
                }
            }
            return $false
        } 5000
        $bitmap.Save((Join-Path $root $Name),[System.Drawing.Imaging.ImageFormat]::Png)
    } finally {
        if ($canvas) {$canvas.Dispose()}
        if ($bitmap) {$bitmap.Dispose()}
        if ($oldDpi -ne [IntPtr]::Zero) {[void][DeepClockTrayTest]::SetThreadDpiAwarenessContext($oldDpi)}
    }
}

function Assert-CpuReading {
    $value = Read-TestField $degrees
    if ((Read-TestField $sampleMode) -ne 1 -or (Read-TestField $usbError) -ne 0 -or
        (Read-TestField $helperRunning) -ne 1 -or (Read-TestField $cpuError) -ne 0 -or
        $value -lt 1 -or $value -gt 125) {
        throw 'Expected a live helper and a valid CPU sample written to the panel.'
    }
    Write-Output "CPU sample accepted: $value C"
}

Write-CheckMetrics
if ($ExitCheck) {
    Send-TestMessage 0x111 112
    if (!$p.WaitForExit(5000) -or $p.ExitCode -ne 0) {throw 'Test copy failed to exit cleanly.'}
    return
}

$originalLanguage = Read-TestField $english
$originalMode = Read-TestField $mode
if ($Cpu -and $originalMode -notin 0,2) {
    throw 'Start the CPU helper test from GPU or Hide mode in a non-elevated test copy.'
}
$opened = $changedLanguage = $changedSensor = $false
try {
    if ($SwitchLanguage) {
        Send-TestMessage 0x111 120
        $changedLanguage = $true
        Wait-TestCondition 'Language did not switch.' { (Read-TestField $english) -ne $originalLanguage }
    }
    if ($ShowPreview -or $Cpu) {
        if ([DeepClockTrayTest]::IsWindowVisible($h)) {throw 'Minimize the test copy to the tray first.'}
        $duplicate = Start-Process -FilePath $test -WindowStyle Hidden -PassThru
        $opened = $true
        try {
            if (!$duplicate.WaitForExit(3000) -or $duplicate.ExitCode -ne 0) {
                throw 'Duplicate process failed to exit cleanly.'
            }
        } finally { $duplicate.Dispose() }
        Wait-TestCondition 'Duplicate launch did not open settings.' { [DeepClockTrayTest]::IsWindowVisible($h) }
        if ($Cpu) {
            Send-TestMessage 0x111 104
            $changedSensor = $true
            Wait-TestCondition 'No fresh CPU sample. Check the panel connection.' {
                (Read-TestField $sampleMode) -eq 1 -and (Read-TestField $usbError) -eq 0
            }
            $reason = Read-TestField $cpuError
            if ($reason -ne -1) {
                throw "Expected an access-denied CPU sample before elevation. Got $reason. Check PawnIO and start the test copy as a standard user."
            }
            Send-TestMessage 0x111 106
            # The UI thread can block in ShellExecuteEx while UAC is pending.
            Wait-TestCondition 'Timed out waiting for the CPU permission dialog.' {
                [DeepClockTrayTest]::Read($h,$guideDone) -eq 1
            } 45000
            Wait-TestCondition 'CPU helper did not provide a valid temperature.' {
                if ((Read-TestField $helperRunning) -ne 1) {throw 'CPU helper was denied or exited.'}
                (Read-TestField $sampleMode) -eq 1 -and (Read-TestField $cpuError) -eq 0 -and
                    (Read-TestField $degrees) -gt 0
            }
            Assert-CpuReading
            Save-TestPreview 'build\cpu.png'
        } else {
            Save-TestPreview 'build\settings.png'
        }
        Send-TestMessage 0x10 0
        Wait-TestCondition 'Minimize to tray failed.' { ![DeepClockTrayTest]::IsWindowVisible($h) }
        $opened = $false
    }

    # Send both notifications to this window only. Require a new successful
    # USB frame after the simulated resume, not just a surviving process.
    Send-TestMessage 0x218 4
    try {
        Start-Sleep -Milliseconds 500
        $before = Read-TestField $second
    } finally { Send-TestMessage 0x218 18 }
    Wait-TestCondition 'Clock did not resume writing USB frames.' {
        (Read-TestField $usbError) -eq 0 -and (Read-TestField $second) -ne $before
    } 15000
    if ($Cpu) {
        Wait-TestCondition 'CPU did not resume reporting temperatures.' {
            (Read-TestField $cpuError) -eq 0 -and (Read-TestField $degrees) -gt 0
        }
        Assert-CpuReading
    }
} finally {
    # Restore even the disposable copy. The test binary never reads or writes
    # production preferences, including its selected GPU and UAC opt-in.
    if (!$p.HasExited) {
        if ($changedSensor) {Send-TestMessage 0x111 (103 + $originalMode)}
        if ($changedLanguage) {Send-TestMessage 0x111 120}
        if ($opened) {Send-TestMessage 0x10 0}
    }
}
Wait-TestCondition 'Test settings were not restored.' {
    (Read-TestField $mode) -eq $originalMode -and (Read-TestField $english) -eq $originalLanguage -and
        (!$changedSensor -or ((Read-TestField $sampleMode) -eq $originalMode -and (Read-TestField $helperRunning) -eq 0))
}
Write-CheckMetrics
