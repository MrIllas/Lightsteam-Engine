# Run after building Release x64. All project writes go into a disposable copy.
[CmdletBinding()]
param(
    [ValidateRange(1,10)][int]$Runs = 3,
    [string]$Executable = "$env:USERPROFILE\Documents\_Lightsteam Engine\Release\x64\Lightsteam Engine.exe",
    [string]$Project = "$PSScriptRoot\Output\dev",
    [switch]$Validate
)
$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path -LiteralPath $Executable).Path
$stage = Join-Path (Split-Path -Parent $exe) ("Benchmark-" + [guid]::NewGuid().ToString('N'))
$results = Join-Path $stage 'frames.csv'
$oldValidation = $env:LIGHTSTEAM_VK_VALIDATION
$oldSync = $env:VK_LAYER_VALIDATE_SYNC
try {
    if ($Validate) {
        $env:LIGHTSTEAM_VK_VALIDATION = '1'
        $env:VK_LAYER_VALIDATE_SYNC = '1'
    } else {
        $env:LIGHTSTEAM_VK_VALIDATION = $null
        $env:VK_LAYER_VALIDATE_SYNC = $null
    }
    New-Item -ItemType Directory -Path $stage | Out-Null
    Write-Host "Results in $results"
    Copy-Item -LiteralPath $Project -Destination "$stage/project" -Recurse
    $config = "$stage/project/Resources/config.xml"
    [xml]$settings = Get-Content -LiteralPath $config -Raw
    $settings.config.NativeWindow.Maximized.value = 'false'
    $settings.config.NativeWindow.Fullscreen.value = 'false'
    $settings.config.NativeWindow.FullscreenDesktop.value = 'false'
    $settings.config.NativeWindow.Resolution.Width = '1920'
    $settings.config.NativeWindow.Resolution.Height = '1057'
    $settings.config.Renderer3D.Vsync.value = 'false'
    $settings.config.Editor.Scene.value = 'true'
    $settings.config.Editor.Configuration.value = 'true'
    'Run,Mode,Width,Height,Cap,Frames,FPS,MeanMs,MedianMs,P99Ms,GPU' | Set-Content $results -Encoding ASCII
    for ($run = 1; $run -le $Runs; ++$run) {
        foreach ($mode in 'present','render') {
            $argument = if ($mode -eq 'present') { '--vulkan-benchmark' } else { '--vulkan-benchmark-render' }
            $limits = if ($mode -eq 'present') { 180,0 } else { 0,180,240 }
            foreach ($limit in $limits) {
                $saved = if ($limit) { $limit } else { 180 }
                $settings.config.Application.FpsCap.SetAttribute('value', [string]$saved)
                $settings.config.Application.FpsCap.SetAttribute('enabled', ($limit -gt 0).ToString().ToLowerInvariant())
                $settings.Save($config)
                $prefix = "$stage/$run-$mode-$limit"
                $p = Start-Process -FilePath $exe -WorkingDirectory "$stage/project" -ArgumentList $argument -WindowStyle Hidden -PassThru -RedirectStandardOutput "$prefix.out" -RedirectStandardError "$prefix.err"
                if (!$p.WaitForExit(90000)) { $p.Kill(); throw "Timeout for $prefix" }
                $p.WaitForExit()
                $line = Get-Content "$prefix.out" | Where-Object { $_ -like 'BENCH,*' }
                if ($p.ExitCode -ne 0 -or !$line -or $line -notlike "BENCH,$mode,1920,1057,$limit,*") {
                    Get-Content "$prefix.err" -Tail 16
                    throw "Benchmark failed for $prefix with exit code $($p.ExitCode). Output was $line"
                }
                $row = "$run," + $line.Substring(6)
                Add-Content $results $row -Encoding ASCII
                Write-Host $row
            }
        }
    }
}
finally {
    $env:LIGHTSTEAM_VK_VALIDATION = $oldValidation
    $env:VK_LAYER_VALIDATE_SYNC = $oldSync
}
