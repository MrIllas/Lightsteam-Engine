[CmdletBinding()]
param([ValidateSet("Debug","Release")][string]$Configuration = "Release", [string]$LayerPath = $env:VK_LAYER_PATH)
$ErrorActionPreference = 'Stop'
$bin = Join-Path $env:USERPROFILE "Documents\_Lightsteam Engine\$Configuration\x64"
$editor = Join-Path $bin 'Lightsteam Engine.exe'
$stage = Join-Path $bin ("CS-" + [guid]::NewGuid().ToString('N').Substring(0,8))
New-Item -ItemType Directory -Path "$stage/Assets" | Out-Null
Write-Host "Testing in $stage"
New-Item -ItemType File -Path "$stage/ScriptingTest.fixture" | Out-Null
New-Item -ItemType File -Path "$stage/Assets/Probe.material" | Out-Null
@"
#version 410 core
#ifdef VERTEX_PROGRAM
layout(location = 0) in vec3 aPos;
void main() { gl_Position = vec4(aPos,1.0); }
#endif
#ifdef FRAGMENT_PROGRAM
uniform float strength;
out vec4 FragColor;
void main() { FragColor = vec4(strength,0,0,1); }
#endif
"@ | Set-Content "$stage/Assets/Probe.shader" -Encoding ASCII
Copy-Item -LiteralPath "$PSScriptRoot/Output/dev/Resources" -Destination "$stage/Resources" -Recurse
[xml]$config = Get-Content "$stage/Resources/config.xml" -Raw
$config.config.NativeWindow.Maximized.value='false'
$config.config.NativeWindow.Fullscreen.value='false'
$config.config.NativeWindow.FullscreenDesktop.value='false'
$config.config.NativeWindow.Resolution.Width='1200'
$config.config.NativeWindow.Resolution.Height='800'
$config.Save("$stage/Resources/config.xml")

function Invoke-ScriptCheck([string]$exe,[string]$mode,[string]$label,[string]$directory) {
    $out = "$stage/$label.out"
    $err = "$stage/$label.err"
    $process = Start-Process -FilePath $exe -ArgumentList $mode -WorkingDirectory $directory -WindowStyle Hidden -PassThru -RedirectStandardOutput $out -RedirectStandardError $err
    if (!$process.WaitForExit(90000)) { $process.Kill(); throw "$label timed out" }
    $process.WaitForExit()
    Get-Content -LiteralPath $out
    if ($process.ExitCode -ne 0 -or (Select-String -Path $err -Pattern 'Validation Error|VUID-|SYNC-HAZARD')) {
        Get-Content -LiteralPath $err -Tail 36
        throw "$label failed with $($process.ExitCode). Logs in $stage"
    }
    $loaded = Select-String -LiteralPath $err -SimpleMatch 'CoreCLR '
    if (!$loaded -or !$loaded.Line.Contains((Split-Path -Parent $exe))) { throw "$label did not use bundled CoreCLR" }
    Write-Host $loaded.Line
}
$old = @{}
foreach ($key in 'VK_LAYER_PATH','LIGHTSTEAM_VK_VALIDATION','VK_LAYER_VALIDATE_SYNC','DOTNET_ROOT','DOTNET_ROOT_X64','PATH') {
    $old[$key] = [Environment]::GetEnvironmentVariable($key)
}
try {
    if ($LayerPath) {
        $env:VK_LAYER_PATH=$LayerPath
        $env:LIGHTSTEAM_VK_VALIDATION='1'
        $env:VK_LAYER_VALIDATE_SYNC='1'
    }
    $env:DOTNET_ROOT="$stage/MissingRuntime"
    $env:DOTNET_ROOT_X64=$env:DOTNET_ROOT
    $env:PATH="$env:SystemRoot/System32;$env:SystemRoot"
    Invoke-ScriptCheck $editor '--script-test' 'editor' $stage
    $config.config.NativeWindow.Resolution.Width='1280'
    $config.config.NativeWindow.Resolution.Height='800'
    $config.config.Editor.About.value='false'
    $config.config.Editor.Inspector.value='true'
    $config.Save("$stage/Resources/config.xml")
    Invoke-ScriptCheck $editor '--script-ui-test' 'controls' $stage
    $settings = Get-Content -LiteralPath "$stage/BuildSettings.json" -Raw | ConvertFrom-Json
    foreach ($kind in 'Loose','Packed') {
        $settings.game.compressed=($kind -eq 'Packed')
        $settings.game.development=($kind -eq 'Loose')
        $settings.game.product=$kind
        $settings | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath "$stage/BuildSettings.json" -Encoding ASCII
        Invoke-ScriptCheck $editor '--build-game' "build-$kind" $stage
        $game=(Resolve-Path "$stage/Builds/$kind").Path
        if (Get-ChildItem $game -File -Recurse | Where-Object { $_.Name -match '\.cs$|CodeAnalysis|Lightsteam.Tools|Lightsteam Engine.exe' }) { throw 'Editor content in player' }
        if ((Test-Path "$game/Game_Data/Resources.pak") -ne $settings.game.compressed) { throw 'Wrong packaging mode' }
        $shader = (Get-Content "$stage/Assets/Probe.shader.meta" -Raw | ConvertFrom-Json).UUID
        if ($kind -eq 'Loose' -and !(Test-Path "$game/Game_Data/Shaders/$shader.lssbin")) { throw 'Missing script-only shader' }
        Invoke-ScriptCheck (Join-Path $game "$kind.exe") '--script-test' "player-$kind" $env:TEMP
        $trace = @(Get-Content "$stage/player-$kind.out" | ForEach-Object { $_ | ConvertFrom-Json })
        if ($trace.Count -ne 2 -or $trace[0].scene -ne 'Scenes/Test.sc' -or $trace[0].cameraX -ne 3 -or
            $trace[1].scene -ne 'Scenes/Second.sc' -or $trace[1].cameraX -ne 9 -or $trace[1].messages.Count) {
            throw "$kind scripted camera motion or scene switch failed"
        }
    }
} finally {
    foreach ($key in $old.Keys) { [Environment]::SetEnvironmentVariable($key,$old[$key]) }
}
