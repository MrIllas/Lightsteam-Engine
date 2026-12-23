# Vulkan rendering and validation

Lightsteam uses SDL3, Vulkan 1.3, dynamic rendering and a graphics queue that also supports presentation. The forward renderer has two CPU frame slots. Swapchain images are acquired separately. The player normally blits the game camera. Interactive game gizmos use ImGui composition. See [shader authoring](../Resources/Docs/Assets/Shaders.md) and [player export](BuildingGames.md).

The editor compiles HLSL 2021 through DXC. Frame data, material values and object transforms use Vulkan descriptor sets 0, 1 and 2 respectively. The renderer reuses material bindings within a frame and invalidates them when switching render targets or incompatible programs. Opaque meshes draw first. Blended meshes draw in descending distance from the camera to the world-space bounds center.

Device selection requires RGBA8 UNORM and sRGB support with linear filtering, blendable camera targets and a D32 float depth attachment. Color textures sample through sRGB views. Data textures use UNORM views. Scene lighting and blending operate in linear space and the camera target encodes RGB to sRGB. The main surface must support two or more images and an RGBA8 or BGRA8 UNORM or sRGB format with the sRGB nonlinear color space. Players also require blit support and transfer destination usage. Each rebuild checks the current surface. A format change while the UI is active requires a restart. The main window and ImGui platform windows use the checked creation and presentation code in `Presentation.cpp`. Keep the platform callbacks in sync when upgrading ImGui.

Presentation signals belong to swapchain images. With swapchain maintenance enabled, both window paths track enqueued presents with [KHR present fences](https://docs.vulkan.org/refpages/latest/refpages/source/VkSwapchainPresentFenceInfoKHR.html). Otherwise they hold earlier generations until an acquire fence confirms reacquisition of a previously presented successor image. Sixteen consecutive unresolved generations trigger a controlled failure. Final close on that fallback uses device idle, which provides a weaker guarantee than a present fence. See [Khronos swapchain recreation](https://docs.vulkan.org/samples/latest/samples/api/swapchain_recreation/README.html) and [present result handling](https://docs.vulkan.org/refpages/latest/refpages/source/vkQueuePresentKHR.html).

For the format and extent rules see [Khronos image format queries](https://docs.vulkan.org/refpages/latest/refpages/source/vkGetPhysicalDeviceImageFormatProperties.html), [physical device limits](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceLimits.html) and [swapchain creation](https://docs.vulkan.org/refpages/latest/refpages/source/VkSwapchainCreateInfoKHR.html).

## Run the regression fixtures

Build the x64 solution first. From the repository root in PowerShell, use a staged copy with the DLLs, player, managed tools and Resources beside the editor. Python 3.10+ and the Khronos validation layer are required for the combined run. For an unpacked SDK, set `VK_LAYER_PATH` to the directory holding its x64 layer manifest and library in this shell.

```powershell
$run = Join-Path $env:TEMP ("Lightsteam-" + [guid]::NewGuid())
$bin = Join-Path $run "bin"
New-Item -ItemType Directory -Path $bin | Out-Null
Copy-Item "$env:USERPROFILE\Documents\_Lightsteam Engine\Release\x64\*" $bin -Recurse
python Tests/Rendering.py $bin "$run\checks" --suite --sweep --windows --scripts --trace
```

The runner requires a **new output directory**. It creates its own scenes, package copies, shader, materials and exports. Keep paths short for managed builds. Run one desktop suite at a time so focus changes do not interrupt the simulated keyboard and mouse events. The native tests and diagnostics write temporary files, including files beside the executable. Never run editor smoke flags with a working project as the current directory.

- The default run seeds an empty camera project, imports the packaged cube and a custom shader, checks Scene and Game image detail and verifies shortcut, loose and archived exports. Both packaged forms cycle through two scenes. Nonuniform pixels alone cannot establish visual parity.
- `--suite` adds the dedicated Vulkan, Library GPU, primitives, history, API, Gizmos and Ember cases. `--scripts` creates a separate project for the script test and then opens its generated scene with a fresh layout for the UI test. The UI test reattaches Motion after compiling NewBehaviour.
- `--sweep` checks that the offline exporter rejects disabled camera ancestry, an out-of-range mesh index, mismatched and malformed material fields, and missing or wrong-kind references. It also checks an intentionally damaged loose shader and launches the two-scene players after shader repair and explicit clear. It tests visible and mostly culled groups of 255, 256, 257 and 1,024 cubes, varied tints, a 24-level parent chain and individually hidden views. Object counts are inputs. Use trace counts for actual visibility and draw counts.
- `--pressure` adds three W5 player builds. Each displays 32 meshes across two scenes with one, eight or 32 distinct uncompressed 128 × 128 RGBA textures. Review the upload counts and memory records in the traced player output.
- `--windows` moves a small SDL probe to each available display, reports the actual scale, performs three real minimize and restore cycles with texture uploads, and exercises a secondary ImGui viewport. It needs an interactive Windows desktop. Separate pixel checks replay panel draws at 100%, 125% and 200% scale. These cannot establish physical mixed-DPI input behavior.
- `--trace` requests renderer diagnostics and checks the layer, synchronization startup message and VMA release summary. The exact startup wording depends on the layer version. Each process has separate stdout, stderr and JSON records. A failing command, missed marker or validation error fails the run. Review warnings, skipped work and machine coverage separately.
- To use the same generated asset IDs in another build, pass `--reference "$run\checks"`. The runner checks the copied seed against its SHA-256 manifest. This skips cold import. Use only a trusted fixture produced by this runner.

For the focused native test run `& "$bin\Lightsteam Engine.exe" --vulkan-test` from the staged folder. This test requests the layer directly. Set `VK_VALIDATION_VALIDATE_SYNC=1` for synchronization validation and `LIGHTSTEAM_VK_VALIDATION=1` to request the layer in ordinary editor and player runs. Remove these variables for timings. A value of zero still enables Lightsteam's presence-based switches.

## Compare runs

```powershell
python Tests/Rendering.py $bin "$run\timings" --reference "$run\checks" --timing-only --bench 3
```

The two BENCH modes keep 90 warm-up updates, then 240 presented or 720 offscreen wall intervals. The last sample includes the final drain. Both modes run application and editor work. Frame counts report accepted presentation or completed render-only iterations, with no display latency measurement. The seed uses the shipped layout and its uncapped 1600 × 900 client after import. Smoke tests resize the client. Their view extents can be different.

Set `LIGHTSTEAM_RENDER_TRACE=1` for `RENDER1` lines on stderr. Use process identity and session together. Attempts include skips. Generation changes identify main swapchain rebuilds. Slot, acquired image, offscreen and detached flags describe different parts of a submission. A skipped update has no acquired image. Compare CPU intervals and GPU timestamps separately. Query results arrive after the owning fence, so sort by session and attempt. The first interval starts at the top of the command buffer. Later intervals measure time between bottom-of-pipe markers. A synchronous readback can include earlier pending uploads. GPU timing is unavailable on queues with zero timestamp bits. VMA block bytes can outlive allocations until allocator destruction.

Use separate runs with and without tracing to measure probe overhead. Three timing pairs are a pilot only. Retain the individual results, investigate variance and establish a noise band and practical threshold before considering a performance change.

## Frame and image contracts

A frame token is valid for one call to `present`. Only ready or offscreen frames own a writable slot. An unavailable drawable, acquire timeout or out-of-date acquire skips rendering. Input and simulation continue. Skips discard queued geometry and drain pending asset work only when needed. A submission failure leaves the session terminal until shutdown. A rendering fence alone does not establish that the presentation engine has retired its references.

Raw texture tests use generated RGBA values with independent x, y, frame and alpha channels. Camera targets clear with alpha one. Mesh and gizmo pipelines write RGB while preserving that alpha. Gizmo source alpha still controls blending. Camera captures invert Y and set alpha to 255. Panel tests use a nonzero crop origin and a contrasting excluded border. Both copies use a transfer-write to host-read dependency on the destination buffer before waiting for submission completion and invalidating the VMA allocation. For a separate GPU check, inspect the copied range, destination buffer, command buffer, submit and matching fence in a capture. See the [Khronos synchronization examples](https://docs.vulkan.org/guide/latest/synchronization_examples.html) and [LunarG synchronization validation guide](https://vulkan.lunarg.com/doc/view/latest/windows/synchronization_usage.html).

Game controls use a camera pose bound before the interactive simulation step. A later camera switch or pose change takes effect on the next view. A deleted or disabled bound camera clears the target to gray. The next frame resolves the selected camera against the active hierarchy. Normal gameplay without interactive controls steps before sampling the view. Hidden Game capture can request an initial 960 × 540 target. Scene and clean views share the current mesh transforms. Background previews use their own simulated transforms, lens and time with authored materials.

Once callbacks finish, the renderer collects active, finite meshes in traversal order. Each view filters the list with six planes. Traced runs compare every decision with the eight-corner test. Picking computes current bounds independently, selects the nearest segment entry and keeps traversal order for exact ties.

The engine owns a nearest and a linear sampler per device. ImGui owns two more for its UI. Lightsteam supplies the UI descriptor pool and reserves space for the font atlas separately from engine texture registrations. `ImGuiVulkan.cpp` compiles the unchanged backend once and installs engine viewport callbacks. It uses the backend’s private viewport storage type because the public API has no factory for it. Check this integration when updating ImGui. `Presentation.cpp` manages swapchain lifetime and per-image presentation semaphores for detached windows.
