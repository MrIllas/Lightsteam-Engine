# Testing

The editor has its own tests, which you start with a command-line option. Each one returns a nonzero exit code when it fails.

> [!WARNING]
> Never run a test with a real project as the working directory. Some tests write files there.

## Editor tests

Build the solution first. Then run a test from the repository root:

```powershell
$editor = "$env:USERPROFILE\Documents\_Lightsteam Engine\Debug\x64\Lightsteam Engine.exe"
& $editor --api-test | Out-Host
$LASTEXITCODE
```

These tests create their own temporary project:

| Option | Checks |
| --- | --- |
| `--api-test` | The C# API, physics and compilation |
| `--gizmos-test` | Scene and game gizmos, including an exported game |
| `--history-test` | Undo, redo and restoring files |
| `--inspector-test` | Editing in the Inspector and Keep on Stop |
| `--ui-test` | Layout, input and drawing of the game UI |
| `--primitives-test` | Built-in meshes and colliders |
| `--ember-test` | Ember's editor commands, the manual and F1 help |
| `--ember-trial-test` | A full Ember practice with a scripted model |
| `--ember-team-test` | Sub-agents, web research and automatic image generation with a scripted model |

These need no project:

| Option | Checks |
| --- | --- |
| `--vulkan-test` | Renderer resources, images and error handling. Needs the [validation layer](#vulkan-validation). |
| `--vulkan-window-test` | The same with window changes. Needs the validation layer and the desktop. |
| `--library-test`, `--library-test --gpu` | Asset files, and with `--gpu` thumbnails |
| `--panel-test` | Maximizing panels |
| `--rendering-showcase-test` | Build and open a disposable rendering showcase and check camera output, LODs and reimport behavior. |
| `--polyx-pan-test` | Open a fresh Polyx showcase, enter Play, compare Game pixels during smooth and stepped camera movement and check camera settings after Stop. |
| `--rendering-showcase-export-test` | Run the showcase checks and verify loose and packed players. |
| `--rendering-showcase-benchmark` | Run the packed player offscreen at 1920 × 1080 with a live Standard portrait. |
| `--animation-render-benchmark` | Compare CPU and GPU skinning, time animated crowds at 720p and check parallel pose preparation against serial pixels, draw order and bounds after timing. |

For throughput runs use Release x64. The showcase player turns off VSync and validation for the benchmark process only. It fixes the orthographic lens and measures Standard and Polyx separately after 120 warm-up frames. FPS includes the final queue drain. Per-frame percentiles measure the interval between consecutive application updates. They exclude desktop presentation. Compare the same build configuration, scene and device across runs. See [renderer verification and remaining limitations](RenderingValidation.md).

Set `LIGHTSTEAM_SHOWCASE_CAPTURE` to an absolute file path to save the editor Game view as raw RGBA8 for inspection. The console reports the dimensions. This capture precedes the timed player run. The player also writes 1920 × 1080 images with the extensions `.standard.rgba` and `.polyx.rgba` after measuring each profile. Each image starts with the top row.

The player repeats each warmed scene for 600 frames with GPU timestamps. `graphics` covers the draw command buffer. `transferAndCompute` covers the separate upload and compute command buffer when present. Pass times within each buffer overlap these totals. `peakAllocatedBytes` counts VMA allocations across heaps. `peakUploadBytes` counts instrumented writes including uniforms, mesh and texture uploads and light records.

The historical `Tests/Rendering.py` harness is separate from the current checkout. It prepares the input folders for `--script-test`, `--script-ui-test`, `--vulkan-scene`, `--vulkan-smoke`, `--build-smoke`, `--vulkan-benchmark` and `--vulkan-benchmark-render`.

Run the scripted UI checks on a fresh copy of the saved script test fixture. Include `Assets`, `Resources`, `Packages`, `Project`, `BuildSettings.json`, `ScriptingTest.fixture`, `.lightsteam/compile-on-save` and `.lightsteam/Undo/last-scene.txt`. Give the copy an empty `imgui.ini` and the script UI layout. Keep the original Undo directory in the first fixture. Its recovery dialog would consume the Code Editor's keyboard shortcuts.

Script tests cause errors on purpose. Judge a run by its exit code, not by the messages.

## Vulkan validation

Install the Khronos validation layer, for example with the Vulkan SDK. For an unpacked copy, set `VK_LAYER_PATH` to its folder.

| Variable | Effect |
| --- | --- |
| `LIGHTSTEAM_VK_VALIDATION` | Turns the layer on in the editor and player |
| `VK_VALIDATION_VALIDATE_SYNC` | Set to `1` to check synchronization too |
| `LIGHTSTEAM_RENDER_TRACE` | Writes `RENDER1` lines with timings to the error output |

The two `LIGHTSTEAM` variables count as on with any value, including 0. Remove them to turn them off, especially before you measure performance.

## The Tests folder

`Tests` is not in Git. `.gitignore` excludes it, so a fresh clone does not have it. If you have the folder, it contains two suites.

### Rendering.py

It needs Python 3.10 or later and the validation layer. It creates projects, exports games and compares images. Use a copy of the build and a **new** output folder with a short path:

```powershell
$run = Join-Path $env:TEMP ("LS-" + [guid]::NewGuid().ToString("N").Substring(0, 8))
Copy-Item "$env:USERPROFILE\Documents\_Lightsteam Engine\Release\x64" "$run\bin" -Recurse
python Tests/Rendering.py "$run\bin" "$run\checks" --suite --scripts --trace
```

| Option | Adds |
| --- | --- |
| `--suite` | The editor tests above |
| `--scripts` | Script and Code Editor tests |
| `--sweep` | Broken projects, culling and deep hierarchies |
| `--windows` | Minimizing, restoring and separate windows on each display |
| `--pressure` | Many texture uploads |
| `--trace` | Renderer diagnostics |
| `--bench N` | N timing runs |
| `--reference PATH` | Reuses the project of an earlier run |
| `--timing-only` | Skips the checks. Use it with `--bench` and `--reference`. |

Tests that simulate the mouse and keyboard need the desktop. Run one at a time and leave the computer alone.

### EmberTests

These check Ember's protocols, settings and storage with a local test server. They need no account. Use a Developer PowerShell in the repository root:

```powershell
msbuild Tests\EmberTests.vcxproj /p:Platform=x64 /p:Configuration=Debug
& "$env:USERPROFILE\Documents\_Lightsteam Engine\Debug\x64\EmberTests.exe"
```

## Which tests to run

| Change | Tests |
| --- | --- |
| Renderer, shaders, materials | `--vulkan-test`, `--vulkan-window-test`, `Rendering.py --suite --sweep` |
| C# API, physics | `--api-test`, `Rendering.py --scripts` |
| Scene, prefabs, history, Inspector | `--history-test`, `--primitives-test`, `--inspector-test` |
| Game UI | `--ui-test` |
| Assets, Library | `--library-test` |
| Export | `Rendering.py` |
| Ember, the manual | `EmberTests`, `--ember-test`, `--ember-team-test`, `--ember-trial-test` |

[Building](Building.md) · [Rendering](Vulkan.md)

## Audio

Run the built editor with `--audio-test`. It generates a temporary signal, measures actual stereo samples and exercises effects, attenuation, voice limits, time scaling, snapshots and streaming from both archive layouts without opening a device. Optionally point `LIGHTSTEAM_AUDIO_FIXTURES` at a folder with non-silent one-second `signal.wav`, `signal.mp3`, `signal.ogg` (Vorbis) and `signal.flac` files. Set `LIGHTSTEAM_AUDIO_DEVICE_TEST=1` to check async decoding, the muted device callback and a reconnect with a real output device.

Run `--audio-benchmark` in Release for warm offline callback timings at 32, 64, 128 and 256 voices. Each row samples 300 stereo buffers of 512 frames at 48 kHz. Compare the 99th percentile with 10.67 ms. The timing excludes source updates, device latency, asset loading and rendering.

`--api-test` exercises the managed bindings in Play and both exported layouts. `--ember-test` covers editor actions and silent playback checks. `--vault-test` verifies WAV import.
