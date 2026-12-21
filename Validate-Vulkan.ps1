# Run from Windows PowerShell or pwsh after a Release x64 build.
[CmdletBinding()]
param([string]$LayerPath = $env:VK_LAYER_PATH, [switch]$GameBuild)

$ErrorActionPreference = 'Stop'
$bin = Join-Path $env:USERPROFILE 'Documents\_Lightsteam Engine\Release\x64'
$dev = Join-Path $PSScriptRoot 'Output\dev'
$exe = Join-Path $bin 'Lightsteam Engine.exe'
if (!(Test-Path -LiteralPath $exe)) { throw "Build Release x64 first. Missing $exe" }
if (!$LayerPath -and $env:VULKAN_SDK) { $LayerPath = Join-Path $env:VULKAN_SDK 'Bin' }
$stage = Join-Path $bin ("VulkanTest-" + [guid]::NewGuid().ToString('N'))
$oldLayer = $env:VK_LAYER_PATH
$oldValidation = $env:LIGHTSTEAM_VK_VALIDATION
$oldSync = $env:VK_LAYER_VALIDATE_SYNC

function Invoke-EngineValidation([string]$Mode, [string]$Label) {
    $out = Join-Path $stage "$Label.out"
    $err = Join-Path $stage "$Label.err"
    $process = Start-Process -FilePath $exe -ArgumentList $Mode -WorkingDirectory $stage -WindowStyle Hidden -PassThru -RedirectStandardOutput $out -RedirectStandardError $err
    if (!$process.WaitForExit(90000)) {
        $process.Kill()
        throw "$Label timed out"
    }
    $process.WaitForExit()
    Get-Content -LiteralPath $out
    $errorsFound = Select-String -Path $err -Pattern 'Validation Error|VUID-|SYNC-HAZARD|Could not|Cannot stage|[Cc]ompilation failed|ERROR:'
    if ($process.ExitCode -ne 0 -or $errorsFound) {
        Get-Content -LiteralPath $err | Select-Object -Last 60
        throw "$Label failed with exit code $($process.ExitCode). Logs retained in $stage"
    }
}

try {
    if ($LayerPath) { $env:VK_LAYER_PATH = $LayerPath }
    $env:LIGHTSTEAM_VK_VALIDATION = '1'
    $env:VK_LAYER_VALIDATE_SYNC = '1'
    New-Item -ItemType Directory -Path "$stage/Assets" | Out-Null
    Write-Host "Testing in $stage"
    Invoke-EngineValidation '--vulkan-test' 'gpu'
    Copy-Item -LiteralPath "$dev/Resources" -Destination "$stage/Resources" -Recurse
    Copy-Item -LiteralPath "$dev/Assets/BakerHouse.fbx","$dev/Assets/NewShaderFile.shader","$dev/Assets2222/Test.dds","$dev/Assets2222/TestMat.material" -Destination "$stage/Assets"
    Copy-Item -Path "$dev/Assets2222/*.shader" -Destination "$stage/Assets"
    $config = "$stage/Resources/config.xml"
    [xml]$settings = Get-Content -LiteralPath $config -Raw
    $settings.config.Application.FpsCap.RemoveAttribute('enabled')
    $settings.config.Application.FpsCap.value = '180'
    $settings.config.NativeWindow.Maximized.value = 'false'
    $settings.config.NativeWindow.Fullscreen.value = 'false'
    $settings.config.NativeWindow.FullscreenDesktop.value = 'false'
    $settings.config.NativeWindow.Resolution.Width = '1200'
    $settings.config.NativeWindow.Resolution.Height = '800'
    $settings.config.Editor.Scene.value = 'true'
    $settings.config.Editor.Game.value = 'true'
    $settings.config.Renderer3D.Texture2D.value = 'true'
    $settings.Save($config)
    $original = (Get-FileHash "$stage/Assets/TestMat.material").Hash
    Invoke-EngineValidation '--vulkan-smoke' 'import'
    [xml]$settings = Get-Content -LiteralPath $config -Raw
    if ($settings.config.Application.FpsCap.enabled -ne 'true' -or $settings.config.Application.FpsCap.value -ne '180') { throw 'Legacy FPS limit was not preserved' }
    $settings.config.Application.FpsCap.enabled = 'false'
    $settings.config.Application.FpsCap.value = '240'
    $settings.Save($config)
    if ($original -ne (Get-FileHash "$stage/Assets/TestMat.material").Hash) { throw 'Material import modified the source' }
    $shaders = @(Get-ChildItem "$stage/Project/Shaders/*.lssbin")
    if ($shaders.Count -lt 5 -or $shaders.Count -ne @(Get-ChildItem "$stage/Assets/*.shader").Count) { throw 'Missing shader cache' }
    foreach ($entry in $shaders) {
        $data = [IO.File]::ReadAllBytes($entry.FullName)
        if ([Text.Encoding]::ASCII.GetString($data,0,4) -ne 'LSV1') { throw "Unexpected cache format in $entry" }
    }
    if (@(Get-ChildItem "$stage/Project/Meshes/*.mh").Count -lt 2) { throw 'Missing BakerHouse meshes' }
    # Link this copy of the material to the newly imported texture and shader.
    $model = (Get-Content "$stage/Project/Models/*.mdl" -Raw | ConvertFrom-Json).Model
    $material = Get-Content "$stage/Project/Materials/*.material" -Raw | ConvertFrom-Json
    $texture = Get-Content "$stage/Assets/Test.dds.meta" -Raw | ConvertFrom-Json
    $shader = Get-Content "$stage/Assets/NewShaderFile.shader.meta" -Raw | ConvertFrom-Json
    $material.'Shader Uuid' = $shader.UUID
    $material.'Shader Compile Version' = $shader.Version
    ($material.Uniforms | Where-Object Name -eq 'texture_albedo').Value = $texture.UUID
    $material | ConvertTo-Json -Depth 15 | Set-Content "$stage/Project/Materials/$($material.UUID).material" -Encoding ASCII
    foreach ($node in $model) {
        foreach ($component in $node.Components) {
            if ($component.Type -eq 3) { $component | Add-Member -NotePropertyName 'Material Uuid' -NotePropertyValue $material.UUID -Force }
            if ($component.Type -eq 2) { $component.Normals = 3 }
            if ($component.Type -eq 1 -and $node.Parent_UUID) { $component.Position = @(0, -2, 10) }
        }
    }
    $camera = @{
        Name = 'Game Camera'
        UUID = [guid]::NewGuid().ToString()
        Parent_UUID = $model[0].UUID
        Components = @(
            @{ Type = 1; UUID = [guid]::NewGuid().ToString(); Active = $true; Position = @(0, 0, 20); Rotation = @(0,0,0); Scale = @(1,1,1) }
            @{ Type = 4; UUID = [guid]::NewGuid().ToString(); Active = $true; Main_camera = $true }
        )
    }
    @{ GameObjects = @($model) + @($camera) } | ConvertTo-Json -Depth 16 | Set-Content "$stage/Project/Scenes/Test.sc" -Encoding ASCII
    Invoke-EngineValidation '--vulkan-scene' 'scene'
    if (!(Select-String -Path "$stage/scene.err" -Pattern 'Loading image .*Project/Textures')) { throw 'The scene texture was not loaded' }
    # Simulate the old driver-specific shader binary on the next launch.
    $path = Join-Path $stage $shader.'Project Filepath'
    $shader.'Binary Format' = 1
    $shader | ConvertTo-Json | Set-Content "$stage/Assets/NewShaderFile.shader.meta" -Encoding ASCII
    [IO.File]::WriteAllText($path,'legacy')
    [xml]$settings = Get-Content -LiteralPath $config -Raw
    if ($settings.config.Application.FpsCap.enabled -ne 'false' -or $settings.config.Application.FpsCap.value -ne '240') { throw 'Disabled cap or remembered FPS value was lost' }
    $settings.config.Application.FpsCap.enabled = 'true'
    $settings.config.Renderer3D.Wireframe.value = 'true'
    $settings.config.Renderer3D.Vsync.value = 'true'
    $settings.config.Renderer3D.CullFace.value = 'false'
    $settings.config.Renderer3D.DepthTest.value = 'false'
    $settings.Save($config)
    Invoke-EngineValidation '--vulkan-scene' 'legacy'
    if ([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($path),0,4) -ne 'LSV1') { throw 'Legacy cache migration failed' }
    [xml]$settings = Get-Content -LiteralPath $config -Raw
    if ($settings.config.Application.FpsCap.enabled -ne 'true' -or $settings.config.Application.FpsCap.value -ne '240') { throw 'Re-enabled FPS cap was not saved' }
    Write-Host 'Vulkan and FPS settings checks passed.'
    if ($GameBuild) { & "$PSScriptRoot/Validate-GameBuild.ps1" -Fixture $stage }
}
finally {
    $env:VK_LAYER_PATH = $oldLayer
    $env:LIGHTSTEAM_VK_VALIDATION = $oldValidation
    $env:VK_LAYER_VALIDATE_SYNC = $oldSync
}
