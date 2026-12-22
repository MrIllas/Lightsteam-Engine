param(
    [string]$Blender = 'C:\Program Files\Blender Foundation\Blender 5.2\blender.exe',
    [string]$Python = 'python',
    [switch]$SkipPreviews
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$scene = Join-Path $root 'Ember.blend'
function Invoke-EmberBlender {
    param([string]$ScriptName, [string]$Stage, [switch]$NewScene)
    $arguments = @('--background','--factory-startup','--python-exit-code','1')
    if (!$NewScene) { $arguments += $scene }
    $arguments += @('--python',(Join-Path $PSScriptRoot $ScriptName))
    if ($Stage) { $arguments += @('--',$Stage) }
    & $Blender @arguments
    if ($LASTEXITCODE -ne 0) { throw "Blender failed in $ScriptName $Stage" }
}
Invoke-EmberBlender -ScriptName build.py -NewScene
Invoke-EmberBlender -ScriptName export.py
Invoke-EmberBlender -ScriptName validate.py -Stage imports
if (!$SkipPreviews) {
    foreach ($stage in @('stills','movies')) {
        Invoke-EmberBlender -ScriptName render_previews.py -Stage $stage
        & $Python (Join-Path $PSScriptRoot 'finish.py') $stage
        if ($LASTEXITCODE -ne 0) { throw "Preview assembly failed for $stage" }
    }
}
