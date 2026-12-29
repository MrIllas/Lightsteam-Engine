# Lightsteam on macOS

Use the repository root as the VS Code workspace. The macOS build uses Apple Clang, CMake, Ninja, SDL 3, MoltenVK and .NET 10. The Windows solution remains the source of the editor, player and core translation unit lists.

## Build and run

Install Apple's command line tools with `xcode-select --install` if they are missing. Check `xcrun clang++ --version` and `python3 --version`. The development configuration targets the local machine. Use Xcode 16 command line tools or newer and Python 3.9 or newer.

In VS Code, press **Command-Shift-B** to run **Lightsteam: Build**. To launch the project manager without debugging, use **Terminal → Run Task → Lightsteam: Run editor (macOS)**. To use the debugger, install Microsoft's C/C++ extension and select **Lightsteam Editor (macOS)** in Run and Debug. Press **F5**. The build covers the whole project, even with a header open.

For optimized gameplay and exports, choose **Terminal → Run Task → Lightsteam: Run Release (macOS)**. This builds and launches the Release editor, which exports games with the optimized player. The Debug and Release folders are independent.

From Terminal in the repository root:

```sh
bash tools/macOS/build.sh
.mac-build/build/bin/LightsteamEngine
```

The first build needs internet access and several GB of temporary space. It downloads the toolchain and dependencies into the ignored `.mac-build` folder, restores the managed projects and builds the native code. No Homebrew installation or administrator privileges are required. The initial compilation may take a long time on a dual-core Intel Mac. Subsequent builds reuse the compiler outputs.

- `bash tools/macOS/build.sh Release` builds into `.mac-build/release/bin`.
- Use `CMAKE_BUILD_PARALLEL_LEVEL=2 bash tools/macOS/build.sh` to reduce memory use.
- Run one build at a time in each checkout. Use separate checkouts for different CPU architectures.
- After moving the checkout, regenerate the build directory because CMake records absolute paths.

## Check the editor and export

With a logged-in desktop session, choose **Terminal → Run Task → Lightsteam: Test export (macOS)** in VS Code. To run the same check in Terminal after a Debug build, use

```sh
.mac-build/tools/cmake/data/bin/ctest --test-dir .mac-build/build --output-on-failure
```

The test creates a fresh `smoke.*` directory under the build tree. It renders the launcher and five frames in a new project, attaches a C# behaviour to the camera and exports a game with a custom icon. It runs the packaged player for five frames and checks that the script updates the native transform. The test retains the project and export for inspection. It does not use a game from the recent projects list.

To export a real project, use **File → Build Settings → Build**. To build from a shell, change to the project folder containing `project.lightsteam` and run the absolute path to `LightsteamEngine` with `--build-game`. The package contains a native .app with its SDL frameworks and MoltenVK. Builds with scripts include a private .NET runtime. Signing with a distribution identity and notarizing are separate release steps.

## Implementation notes

- The macOS build takes its source lists from `Source/*.vcxproj`. Keep the lists current when adding shared files. The platform-specific Objective-C++ files are listed in CMake. The bootstrap stages a macOS copy of the bundled MathGeoLib under `.mac-build/compat` to avoid changing the Windows sources.
- `tools/macOS/bootstrap.py` pins native archives by checksum and stages the libraries. `tools/macOS/stage.sh` updates the editor resources, managed assemblies and runtime. Staged resources can be refreshed by rebuilding.
- The editor uses DXC to generate SPIR-V, including the project-aware include handler. SDL and the engine both load the bundled MoltenVK library. A system Vulkan SDK is unnecessary.
- The macOS layer uses Finder and Trash, Keychain, Core Text, FSEvents, PDFKit and AVKit. Ember's isolated script subprocess requires the system sandbox and fails closed if it cannot be enabled. Online providers require separate accounts and credentials.
