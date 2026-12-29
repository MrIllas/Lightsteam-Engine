# Testing

Lightsteam builds and exports games without the local `Tests/` folder. Git ignores
that folder. A fresh clone includes the [macOS smoke test](macOS.md#check-the-editor-and-export). The separate Windows test runner stays local.

## Running a relevant check

If you have the local tests, build them separately with Python 3.10 or later, Git
and the [engine build tools](Building.md). This example runs the panel check
from the repository root.

```powershell
python Tests/Build.py Debug
if ($LASTEXITCODE -ne 0) { throw "Test build failed" }
& ".\Tests\Build\Debug\x64\LightsteamTests.exe" --panel-test
$LASTEXITCODE
```

The runner accepts one test mode at a time. A nonzero exit code means failure.
Choose only checks affected by the change. Use Release for performance measurements.
See `Tests/README.md` in the local folder for fixture requirements and available options.

> [!WARNING]
> Use a disposable working directory for checks that write project files.
> Keep the test player and all test exports separate from games you distribute.

## Without the local tests

Build the [normal solution](Building.md), open a disposable project and exercise the
changed feature. For export changes, launch the [exported game](BuildingGames.md)
and verify the affected scenes. The macOS test uses the editor and player in a temporary project with `--smoke-test`.

## Scene grid and picking

1. Open a new project. Check the grid against the sky and a dark background, both at a low angle and from above. Zoom out and check that fine lines fade smoothly.
2. Place a cube away from the centre. Click it, clear the selection and drag a box from the bottom right to the top left around it. Both gestures should select the cube.
3. Pan with the middle mouse button. A point on the grid at the camera's focus distance should follow the pointer.
4. If you have 1× and 2× displays, move the detached Scene panel between them without resizing it. Repeat the checks. The viewport should stay sharp and the snap distance should stay the same.

## Vulkan validation

Install the Khronos validation layer, for example with the Vulkan SDK. For an unpacked copy, set `VK_LAYER_PATH` to its folder.

| Variable | Effect |
| --- | --- |
| `LIGHTSTEAM_VK_VALIDATION` | Turns the layer on in the editor and player |
| `VK_VALIDATION_VALIDATE_SYNC` | Set to `1` to check synchronization too |
| `LIGHTSTEAM_RENDER_TRACE` | Writes `RENDER1` lines with timings to the error output |

The two `LIGHTSTEAM` variables count as on with any value, including 0. Remove them to turn them off, especially before you measure performance.

[Building](Building.md) · [Rendering](Vulkan.md)
