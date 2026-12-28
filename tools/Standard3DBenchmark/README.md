# Standard 3D reference players

Use the **Vault projects** to inspect real game assets in Lightsteam. The scripts read your local packs and generate separate editable projects. Import a generated `project.lightsteam` in Project Manager, then open the Game view for the measured camera. Source packs, projects and rendered frames stay outside this repository.

## Build and capture

Use Windows x64, a Vulkan GPU, the engine's private Release test build, Python 3.10 or later, NumPy and Pillow. The Release editor test executable must honor `LIGHTSTEAM_BENCHMARK_IMPORT` when running `--vulkan-smoke`. The scripts check for hidden import support and run the player offscreen. These commands start in the repository root and use fresh output folders.

```powershell
python Tests/Build.py Release
$bench = "tools/Standard3DBenchmark"
$work = Join-Path $env:TEMP "Lightsteam-References"
python -B "$bench/Vault.py" Courtyard "$work/Courtyard" --runs 3
python -B "$bench/Vault.py" Interior "$work/Interior" --runs 3
python -B "$bench/Room.py" "$work/Interior" "$work/Room" --runs 3
python -B "$bench/Actor.py" "$work/Courtyard" "$work/Fox" --runs 3
python -B "$bench/Variants.py" "$work/Courtyard" "$work/Temple" --runs 3
python -B "$bench/Quality.py" "$work/Courtyard/Builds/Courtyard" "$work/Quality"
python -B "$bench/CheckReimport.py" "$work/Courtyard"
python -B "$bench/Gallery.py" "$work"
```

- **Courtyard** uses the Eternal Temple environment. The importer selects authored LOD0 mesh slots, preserves alpha, caps texture dimensions at 2K, reads normal maps in linear space and filters the pack's panoramic sky for lighting. Seven PBR materials cover the 134 mesh renderers.
- **Interior** requires the Eternal Temple desktop PC Linear set and the Corals sunset HDR panorama.
- **Room** adds prepared lighting to a new copy of the apothecary. Compare `Bounce.sc` with `Interior.sc`. Both use the same camera, direct lights and materials. The first uses two padded atlas regions on the floor, dedicated coordinates and 180 authored diffuse probes. The output includes an indirect-only capture at frame zero.
- **Gallery** writes a local `index.html` with eight sets of frames, the indoor comparison and a quality table. Open it from the output folder with the images and reports in place. Use the arrow keys to step between captured poses. Repeated player runs record any changed frame hashes. Inspect their pixel deltas before interpreting a hash difference as a visual defect.
- **Actor** adds a rigged fox from Quirky Series – Animals Mega Pack Vol 1 to an independent copy of the courtyard.
- **Variants** derives water, mixed shading, reflection, motion and many-light scenes from the courtyard. It exports a packed player. Pass `--resume` to rerun an already exported variant set.
- **Quality** copies the loose courtyard player and changes anti-aliasing, render scale, shadows,
  ambient occlusion, bloom and fog in isolation. Native settings run at both ends to show timing
  drift. Compare effective raster size and enabled GPU passes in `Report.json`. Use
  `--warmup 120 --samples 120` for one camera cycle per timing interval. The default measures
  600 frames after warm-up.
- **CheckReimport** copies the test host and project inputs into separate temporary folders. It verifies mesh IDs, materials and scene files after a full cache rebuild. Then it edits a material in the copy, removes one cached mesh, checks its rebuilt bytes, tests recovery from duplicate metadata slots and exports the project.

The default asset root is `Documents/Lightsteam/Vault/Vault Ready` in the Windows user profile. Supply `--vault` for another local pack location. See [Courtyard.py](Courtyard.py), [Interior.py](Interior.py) and [Actor.py](Actor.py) for exact filenames. The layout scripts use the selected meshes' shared local coordinate frame and authored atlas assignments. They are scene-specific recipes.

Use `--preview` for a short visual check. With `Vault.py --reuse --preview`, a scene-only change is copied to the latest loose export. Use `--export` after changing referenced assets. Only reuse disposable benchmark projects. Both reuse modes rewrite generated scene data. Compile a matching player for each engine build or pass its existing instrumented binary with `--driver`.

## Open a copy with scene lighting

The Vault recipes create a `.lighting` file next to each scene. Its root references the asset by
UUID. Open the **Lighting** window to adjust the scene sky, ambient light and fog. Camera exposure,
tone mapping and bloom still belong to the view.

To try an older Vault benchmark project, run [Lighting.py](Lighting.py) on a project folder or
the original `VaultProjects.zip`. Use a fresh output folder outside the source project.

```powershell
python -B "$bench/Lighting.py" "$work/VaultProjects.zip" "$work/LightingProjects"
```

The copy keeps existing scene links, explicit camera overrides and authored skyboxes. For an
unlinked scene, the tool reads the main camera's environment, creates the asset and metadata,
then links the scene. The benchmark panoramas used exposure for the visible sky alone. The tool
adjusts their indirect intensities to preserve that lighting when exposure also affects reflections.
Import the copied `project.lightsteam` in Project Manager. A new player export is required when
adding lighting files to an older project. Reusing the old player cannot add a resource to its
database.

## Stress the Forward+ player

[Stress.py](Stress.py) uses a temporary copy of a loose Courtyard export. Rebuild the private
Release tests with the current graphics instrumentation first. After the Courtyard export above,
run a short check or a longer comparison in separate output folders.

```powershell
$player = "$work/Courtyard/Builds/Courtyard"
python -B "$bench/Stress.py" $player "$work/StressCheck" --samples 120 --warmup 120
python -B "$bench/Stress.py" $player "$work/Stress" --runs 3 --meshes 512
```

The default run warms 120 frames, times 600 updates and records 600 GPU frames separately.
Use `--driver` to reuse a matching instrumented Release executable. The four cases run at
1920 × 1080 with 4× MSAA, eight-sample ambient occlusion and bloom.

| Case | What changes |
| --- | --- |
| Courtyard | The original short pan establishes a baseline. |
| CameraTravel | The camera translates, turns and cuts halfway through the path. |
| ShadowTurnover | The moving camera sees 32 moving local lights competing for atlas space. |
| DenseGeometry | Grass and bushes from the Vault use 512 distinct meshes by default. Each variant keeps its original atlas coordinates. |

`Report.json` includes the median, p95 and p99 timings. Inspect `frame` for update intervals,
`cpuExcludingFence` for elapsed main-thread work including driver and scheduling latency, and
`fenceWait` for time waiting to reuse submitted frames. `gpu.graphics` and individual passes
come from Vulkan timestamps. The timings overlap, so adding them double-counts work.

`peakTextureBytes` tracks Vulkan Memory Allocator allocations for images without attachment
usage. `peakAttachmentBytes` counts color and depth attachments. Both include resources still
in flight. `peakAllocatedBytes` covers the allocator's total sampled at submission. These peaks
can occur in different frames. Check `shadowAtlas` for actual changes in resident lights and
`uniqueColorMeshes` for distinct mesh handles drawn in color passes. The script checks
timestamp counts, visual detail and camera motion, and rejects runs with missing workload
coverage. It saves PNGs of the first run, including frames immediately before and after the cut.

## Reading the results

[StandardPlayer.cpp](StandardPlayer.cpp) renders Vulkan game frames with presentation and validation disabled. The reference camera pans over a fixed 120-frame path. Each normal run warms up for 120 frames, times 600 application updates, then collects GPU timestamps over a second pass and saves the selected camera outputs. Visual readback and PNG encoding are outside the timing interval. Check `Results` in each project for images, settings and individual measurements. Run one benchmark at a time on an otherwise idle machine.

The measured courtyard comparison used a GeForce RTX 3060, driver 616.92, native 1920 × 1080, 4× MSAA, fixed −0.4 EV, 57° vertical field of view and 1,024-pixel sun shadows. Three independent Release processes ran per row. The same 40 exported resource files matched byte for byte. The enhanced camera adds 12-sample ambient occlusion and height fog.

| Lightsteam courtyard | Median FPS | Median p95 | Range of p95 | Median p99 | Frames above 16.67 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Original renderer | 125.5 | 9.54 ms | 9.48–9.71 ms | 9.94 ms | 0 / 1,800 |
| Updated renderer, matched settings | 125.3 | 9.67 ms | 9.65–9.67 ms | 10.25 ms | 0 / 1,800 |
| Updated renderer, enhanced camera | 81.7 | 14.30 ms | 14.23–14.43 ms | 15.02 ms | 4 / 1,800 |

The two matched ranges overlap. The enhanced camera cost about 4.64 ms at p95 in this scene. These measurements cover the rendering build used for the comparison, before subsequent importer and daylight revisions. They exclude presentation, editor UI and validation cost.

To compare an archived player with a current one, build the original from a copy of the same
imported assets using the camera fields returned by `CommonScene` in
[CompareCourtyard.py](CompareCourtyard.py). Pass the current player's `Game_Data` directory as
the second argument to `CommonScene` when the scene references a lighting asset. Export loose
players containing matching instrumented `StandardPlayer.exe` binaries. Pass their folders in
order to `python -B tools/Standard3DBenchmark/CompareCourtyard.py BEFORE CURRENT RESULTS`.
The script rejects mismatched geometry, materials, textures or common camera parameters. It
creates `Index.html` with stills, report links and per-channel absolute pixel differences. A
changed pixel count alone cannot establish that an image improved.

## Separate analytical references

[Analytical](Analytical) holds private rendering controls, separate from the Vault projects. The initial reference used Unity 6000.0.84f1 with URP 17.0.4, Forward+, Vulkan, linear color, HDR, native 1080p and 4× MSAA. The code records the same 60 Hz poses, geometry placement and material inputs across eight controlled fixtures. It uses a shared panorama, a neutral grey patch and a metallic/roughness sweep. Unity uses a cubemap conversion, a 2,048-pixel main atlas with three cascades and sun intensity 2.4 divided by π. Lightsteam uses its own BRDF, panoramic filtering, a 1,024-pixel shadow setting and intensity 2.4. Character import, animation sampling, shadow filtering and highlights can differ.

Unity times offscreen camera renders. Lightsteam times the application update loop. The historical analytical run cannot establish relative engine throughput or visual parity for the later Vault scenes. Only Lightsteam rendered those Vault projects. The analytical entry point is [Run.py](Run.py). It requires a separate explicit selection of the Unity editor for the URP target.
