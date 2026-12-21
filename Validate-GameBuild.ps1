# Called with the disposable BakerHouse fixture from Validate-Vulkan.ps1.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Fixture,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release'
)
$ErrorActionPreference = 'Stop'
$bin = Join-Path $env:USERPROFILE "Documents\_Lightsteam Engine\$Configuration\x64"
$editor = Join-Path $bin 'Lightsteam Engine.exe'
$stage = Join-Path $bin ("BuildTest-" + [guid]::NewGuid().ToString('N'))
$project = Join-Path $stage 'Project'
New-Item -ItemType Directory -Path $project | Out-Null
Write-Host "Testing exports in $stage"
foreach ($folder in 'Assets','Project','Resources') {
    Copy-Item -LiteralPath (Join-Path $Fixture $folder) -Destination $project -Recurse
}
Copy-Item -LiteralPath "$project/Project/Scenes/Test.sc" -Destination "$project/Project/Scenes/Second.sc"
$extra = (Get-Content "$project/Assets/Unlit.shader.meta" -Raw | ConvertFrom-Json).UUID
$settings = @{
    game = @{
        product = 'Build Test'
        width = 960
        height = 540
        development = $true
        compressed = $false
        scenes = @('Project/Scenes/Excluded.sc', 'Project/Scenes/Second.sc', 'Project/Scenes/Test.sc')
    }
    output = "$stage/Exports"
    include = @($extra)
    disabledScenes = @('Project/Scenes/Excluded.sc')
    symbols = $true
    icon = 'test.ico'
}
Add-Type -AssemblyName System.Drawing
$stream = [IO.File]::Create("$project/test.ico")
try { [System.Drawing.SystemIcons]::Application.Save($stream) } finally { $stream.Dispose() }

function Invoke-GameCheck([string]$Program, [string]$Mode, [string]$Label, [string]$ExpectedError = '') {
    $out = Join-Path $stage "$Label.out"
    $err = Join-Path $stage "$Label.err"
    $work = $stage
    if ($Mode -in '--build-game','--build-smoke') {
        $work = $project
        $settings | ConvertTo-Json -Depth 10 | Set-Content "$project/BuildSettings.json" -Encoding UTF8
    }
    $process = Start-Process -FilePath $Program -ArgumentList $Mode -WorkingDirectory $work -WindowStyle Hidden -PassThru -RedirectStandardOutput $out -RedirectStandardError $err
    if (!$process.WaitForExit(90000)) { $process.Kill(); throw "$Label timed out" }
    $process.WaitForExit()
    Get-Content -LiteralPath $out
    if ($ExpectedError) {
        if ($process.ExitCode -eq 0 -or !(Select-String -LiteralPath $err -SimpleMatch $ExpectedError)) {
            throw "$Label should have failed with $ExpectedError. See $err"
        }
    } elseif ($process.ExitCode -ne 0 -or (Select-String -LiteralPath $err -Pattern 'Validation Error|VUID-|SYNC-HAZARD|Could not|Failed to load|ERROR:')) {
        Get-Content -LiteralPath $err | Select-Object -Last 40
        throw "$Label failed with exit code $($process.ExitCode). See $err"
    }
}

Invoke-GameCheck $editor '--build-game' 'loose'
$loose = "$stage/Exports/Build Test"
$manifest = Get-Content "$loose/Game_Data/GameConfig.json" -Raw | ConvertFrom-Json
if ($manifest.scenes[0] -ne 'Scenes/Second.sc') { throw 'Incorrect startup scene' }
$database = Get-Content "$loose/Game_Data/ResourceDatabase.json" -Raw | ConvertFrom-Json
if (!$database.$extra -or @($database.PSObject.Properties).Count -ne 6) { throw 'Unexpected resource set' }
if (!(Test-Path "$loose/Licences/Lightsteam.txt")) { throw 'Missing runtime notices' }
if (!(Test-Path "$loose/LightsteamPlayer.pdb")) { throw 'Missing symbols' }
if (Get-ChildItem $loose -Recurse -Include *.meta,*.fbx,*.shader,assimp.dll,shaderc_shared.dll,imgui.ini,config.xml) { throw 'Unexpected source or editor file' }
$settings.symbols = $false
$settings.game.compressed = $true
$settings.game.development = $false
Invoke-GameCheck $editor '--build-game' 'archive'
$packed = "$stage/Exports/Build Test-2"
if (Test-Path "$packed/LightsteamPlayer.pdb") { throw 'Unexpected symbols' }
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::OpenRead("$packed/Game_Data/Resources.pak")
try {
    if ($archive.Entries.Count -ne 10) { throw 'Unexpected archive contents' }
    foreach ($entry in $archive.Entries) {
        $stream = $entry.Open()
        try {
            $hash = (Get-FileHash -InputStream $stream).Hash
            if ($hash -ne (Get-FileHash "$loose/Game_Data/$($entry.FullName)").Hash) { throw "Mismatch in $($entry.FullName)" }
        } finally { $stream.Dispose() }
    }
} finally { $archive.Dispose() }

$settings.include = @('missing-asset')
Invoke-GameCheck $editor '--build-game' 'missing' 'Missing resource'
$settings.include = @()
$settings.game.scenes = @('Project/Scenes/Invalid.sc')
$invalid = Get-Content "$project/Project/Scenes/Test.sc" -Raw | ConvertFrom-Json
$invalid.GameObjects = @($invalid.GameObjects | Where-Object Name -ne 'Game Camera')
$invalid | ConvertTo-Json -Depth 16 | Set-Content "$project/Project/Scenes/Invalid.sc" -Encoding UTF8
Invoke-GameCheck $editor '--build-game' 'noCamera' 'main camera'
if (@(Get-ChildItem "$stage/Exports" -Force).Count -ne 2) { throw 'Failed export left partial output' }

# Start outside both the editor project and the game directory.
Invoke-GameCheck "$loose/Build Test.exe" '--verify-scene' 'loosePlayer'
Invoke-GameCheck "$packed/Build Test.exe" '--verify-scene' 'packedPlayer'
foreach ($folder in $loose,$packed) {
    if (Get-ChildItem $folder -Recurse -Include *.meta,imgui.ini,config.xml) { throw 'Player wrote editor data' }
}
$settings.game.scenes = @('Project/Scenes/RoundTrip.sc', 'Project/Scenes/Test.sc')
$settings.game.product = 'Editor Test'
$previous = $env:LIGHTSTEAM_VERIFY_BUILD
try {
    $env:LIGHTSTEAM_VERIFY_BUILD = '1'
    Invoke-GameCheck $editor '--build-smoke' 'editor'
    if (!(Select-String -LiteralPath "$stage/editor.out" -SimpleMatch 'Build and Run verified')) {
        Get-Content -LiteralPath "$stage/editor.err" | Select-Object -Last 20
        throw 'Editor Build and Run shortcut did not launch a working game'
    }
} finally { $env:LIGHTSTEAM_VERIFY_BUILD = $previous }
Write-Host 'Editor workflow, loose and compressed game checks passed.'
