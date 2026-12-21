# Vulkan editor performance

The optimized backend rendered **42.0% more frames per second offscreen** in the empty editor. With swapchain presentation enabled, the hidden window stayed close to 60 FPS on both builds. The test did not reproduce the 99 FPS seen in the foreground editor. It cannot establish the cause of that result or predict a foreground FPS increase.

## Release x64 results

| Workload | Runs per build | Before FPS | After FPS | Before P99 (ms) | After P99 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Presentation, uncapped | 3 | 59.92 | 60.08 | 18.25 | 18.58 |
| Presentation, 180 FPS cap | 3 | 59.93 | 59.90 | 18.13 | 18.71 |
| Offscreen, uncapped | 9 | 1014.44 | 1440.84 | 2.14 | 1.84 |
| Offscreen, 180 FPS cap | 3 | 178.95 | 180.00 | 6.36 | 6.11 |
| Offscreen, 240 FPS cap | 3 | 216.18 | 240.01 | 5.35 | 4.75 |

The table averages each run's FPS and 99th-percentile frame interval separately. Lower P99 means shorter slow frames. With presentation, P99 increased by 0.33 ms uncapped and 0.58 ms at the 180 limit. Three runs per case are insufficient to establish whether those small differences are repeatable. Offscreen, the 240 FPS limit averaged 4.17 ms per frame after the change, close to the 4.167 ms target.

## Method

- Both builds ran on the same NVIDIA GeForce RTX 3060 (Vulkan 1.4.351) with the Windows Release x64 editor, empty scene, editor UI, 1920 × 1057 hidden window, VSync off and validation disabled. Each build used a copy of the development project.
- The baseline retained the one-frame renderer and whole-millisecond sleep. It was instrumented with the same timing and offscreen workload, with a way to bypass the limiter. The 240 limit was supplied through XML because the old slider stopped at 180.
- Each process warmed up for 90 frames. Timing included 240 frames with swapchain acquisition and presentation, or 720 frames with the scene and ImGui rendered to offscreen images. The benchmark waited for pending GPU work at both boundaries. Presentation counts engine frames submitted for display. It does not measure monitor scanout.
- Runs 1–3 used the [benchmark script](../Benchmark-Vulkan.ps1). Uncapped offscreen runs were short, so runs 4–9 repeated that case in matched pairs, alternating which build went first. All six pairs favored the optimized build. Individual runs ranged from 822 to 1,133 FPS before and 1,097 to 1,752 FPS after. The respective medians were 1,045 and 1,422 FPS. These measurements describe the empty editor. Busy scenes may have different bottlenecks.

See the [42 measured runs](Vulkan-benchmark.csv) and [build, validation and reproduction instructions](Vulkan.md). In the CSV, a cap of 0 means uncapped. The timing data excludes validation runs.
