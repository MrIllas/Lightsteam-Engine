# Authoring services and verification

## Gizmos

The [native API](../Source/Gizmos/Gizmos.h) and [C# API](../Managed/Lightsteam/Gizmos.cs) use separate Scene and Game viewports. `WindowScene` opens the viewport, draws camera frusta, runs script callbacks, then submits the selection handle before object picking. ImGuizmo handles transforms. ImGui draws annotations and point controls. Vulkan draws geometry inside each camera target, using its depth buffer and a separate vertex stream per view and in-flight frame. Ordinary mesh bounds and normals retain their existing render path.

The Game window and standalone player invoke `OnDrawGameGizmos` before the simulation step so handles can claim left-button input. The editor records game commands for paused redraws. The player loads packaged SPIR-V and composites the camera image and interactive overlay with ImGui. Scenes without game gizmo overrides keep the direct player blit.

Edit previews use a collectible assembly context. The native bridge stages owner transform assignments and validates changed fields through `Project::SetField`. Play uses the running behaviours and retains the most recent simulation drawings for Pause. See the [C# example and conventions](Scripting.md#scene-gizmos).

Run `& ".\Lightsteam Engine.exe" --gizmos-test` from the build directory. This uses a temporary project, simulated ImGui input and Vulkan pixel readback. It checks callbacks, selection, parented transforms, typed assets, persistence, mouse capture, drawing, Pause, Stop, Game input priority, independent viewport colors, fault isolation and a standalone export with gizmos as its only geometry. Set `LIGHTSTEAM_VK_VALIDATION=1` to include Khronos layer diagnostics on a machine with the validation layer installed.

## Where tools connect

Gameplay runs against [Lightsteam](../Managed/Lightsteam/Gameplay.cs). The Code Editor, Inspector and integration tests call [Authoring::Project](../Source/Authoring.h) on the editor thread. The services require no windows, dialogs, simulated input or console parser.

The editor owns [ModuleAI](../Source/ModuleAI.h) independently of the Ember window. Call `app.editor->ai->generate(request)` on the editor thread with an [Ember::Request](../Source/Ember.h). Each job snapshots the active profile and runs HTTP on a worker. Poll `takeText()` for incremental text, `cancel()` to stop, and `result()` after `done()`. Check `result().error` before using any output. Up to 16 jobs can run concurrently. Token totals reflect usage reported by the provider. Anthropic requests default to 4,096 output tokens when no limit is selected.

[Ember chat](../Source/EmberChat.cpp) partitions project histories by profile ID, provider, server and model. [History persistence](../Source/EmberHistory.cpp) stores transcripts, drafts, checklists and file IDs in the project's [Vault](../Source/EmberVault.cpp). Restored steps are read-only records. Interrupted checklists resume from saved progress on user input. Requests omit failed and cancelled exchanges and history requiring permissions that are no longer granted.

[Checklist execution](../Source/EmberTasks.cpp) exposes `task_checklist` alongside `engine_plan`. The model decides when a request warrants a checklist, updates its objectives and returns a progress message, a question or a final report. Completed items require evidence. Editor objectives cite successful results numbered across the task. The engine checks references and operation status. For a failed gameplay measurement, the objective needs a later pass with the same checks, input and frame count. The per-run request counter covers every model call including corrections. A message sent mid-task supersedes outstanding proposed actions at the next safe point. Editor batches release their slot while waiting for an approval, an active edit, manual Play or a background operation. Each conversation has a private selection and Scene camera. The editor locks scene replacement during active work. A scene generation survives Save As and changes on replacement. Paused checklists retain the project-relative scene path for recovery.

[Background checks](../Source/EmberBackground.cpp) stage the engine and managed runtime in a fresh directory. The worker starts suspended in a capability-free Windows AppContainer, joins a one-process job and checks its token and job membership before reading requests. There is no unrestricted retry. The editor supplies current buffer text and serialized authored objects. Synthetic input and bounded simulation steps produce messages, state, transforms and a camera pose. The editor renders the returned poses offscreen using existing resources. Script revision or scene changes invalidate the result. GPU-dependent behaviour and runtime scene loads require manual verification.

[Gameplay checks](../Source/EmberPlayChecks.cpp) run inside the worker. Ember supplies expectations before `play`, `tick` or `resume`. For example, `{"frames":30,"input":{"key":{"7":1}},"checks":[{"object":"<player UUID>","property":"dx","min":1}]}` tests one metre of movement along positive world X while holding D. The worker samples positions at both ends of the command and counts script errors from the start of Play. The editor rejects stale results, including changes to simulation settings or collider geometry. A compact report preserves the expected and actual values even if the full scene exceeds the chat excerpt limit.

The automatic compilation preference applies to isolated checks after Ember saves a script. A pending publication marker suppresses editor startup and save-triggered compilation until a deliberate live compile. The separate publish action requires inline approval because reflection may execute constructors. Packaging uses a snapshot of published script metadata and saved content. Source asset copies and packaging run on worker threads. Editor resource registration and GPU operations stay on the main thread.

The model maintains concise task notes alongside its objectives. At an estimated 80% of context capacity, or earlier to reserve output space, Ember compacts eligible history locally using excerpts and recent results. The estimate uses three bytes per text token and a fallback window of 8,192 tokens when model metadata is absent. Large inputs, tools, images and provider-specific tokenization can still exceed capacity. The original transcript remains in the Vault.

[Input preparation](../Source/EmberInputs.cpp) checks the selected model before encoding attachments. Follow-ups include references and requested results. The model can request file content only from eligible turns in its conversation. Library attachments resolve through asset IDs. A verified import publishes the Library reference before removing the Vault file. Image requests use a separate profile and explicit approval in chat. The [image transport](../Source/EmberImages.cpp) supports compatible generation and editing endpoints and a local ComfyUI checkpoint workflow.

For provider formats see [OpenAI file inputs](https://developers.openai.com/api/docs/guides/file-inputs), [Anthropic PDF input](https://platform.claude.com/docs/en/build-with-claude/pdf-support) and [ComfyUI routes](https://docs.comfy.org/development/comfyui-server/comms_routes).

The [window list](../Source/EmberWindows.h) drives menus and permissions. [Ember actions](../Source/EmberActions.cpp) checks recognizable requests locally, describes the `engine_plan` tool and derives required windows from the proposed operations. Declared requirements can only add to these checks. All calls in a response are checked together. The [editor adapter](../Source/EmberEditor.cpp) runs permitted commands on the editor thread, one step per frame. The chat checks access again before each step and waits for human approval on protected actions. A temporary grant belongs to one turn. Stopping a task keeps completed edits.

[Screenshot commands](../Source/EmberScreenshots.cpp) use one `screenshot` step per window. The optional `crop` is a top-left pixel rectangle given as `[x,y,width,height]`. The [capture adapter](../Source/EmberCapture.cpp) waits for presentation, isolates ImGui draw lists by their owning root panel and reads camera targets for clean viewports. Hidden windows use read-only inspection views or camera output. Capture never selects a dock tab or changes window visibility. Internal PNGs enter the next request as image inputs. Their bytes never enter step results. Each conversation retains the latest frame per window in memory until saved. The local `show_screenshot` step rechecks permissions and reuses the frame or its saved file ID. Only saved references persist in chat history. Saved captures carry their source permissions in the Vault index.

The transport returns tool calls as data. Standalone requests have no editor access. Model support for function calls varies. The editor exposes a limited set of commands and keeps provider credentials and permission changes outside those commands. Authoring permissions do not isolate compiled game code.

To check Ember from a Visual Studio Developer Command Prompt, run `msbuild Tests\EmberTests.vcxproj /p:Platform=x64 /p:Configuration=Debug` and then `"%USERPROFILE%\Documents\_Lightsteam Engine\Debug\x64\EmberTests.exe"`. The checks use protocol fixtures, a headless ImGui context, temporary preferences, an ephemeral loopback server and a disposable credential. They require no provider account.

After building the editor, run `"%USERPROFILE%\Documents\_Lightsteam Engine\Debug\x64\Lightsteam Engine.exe" --ember-test` from the repository root to exercise the editor commands in a hidden, disposable project.

| Interface | Responsibility |
| --- | --- |
| `refresh`, `documents`, `assets` | Read project-relative paths, script and resource IDs, disk conflicts, buffer text and document revisions. |
| `api`, `types`, `language`, `search` | Reflect actual managed types, input values, methods, attributes and field constraints. Query Roslyn over the current documents. Language requests use zero-based lines and columns. Returned locations and diagnostics are one-based. |
| `create`, `relocate`, `remove`, `edit`, `save`, `reload`, `saveAll` | Manage source documents. Use the per-file revision for each change. A reload is an explicit discard of local edits. |
| `compile`, `poll`, `status`, `verify` | Queue or synchronously run Roslyn on an immutable project snapshot. Match requested, current and published project revisions. The editor pumps poll once per frame. A stale completion cannot replace newer code or diagnostics. |
| `inspect`, `sceneFile`, `duplicate` | Inspect hierarchy, UUIDs, components and ordered script entries. Pass true to inspect the authored tree during Play. Runtime queries include live enabled, active and failed states and visible field values. Save and load project-relative .sc paths in Edit mode. |
| `attach`, `change`, `setField`, `resetField`, `validate` | Address objects and instances by UUID. Change order, activation, class assignment or typed overrides. A rejected field edit includes the expected descriptor and does not change the entry. |
| `control`, `build` | Play, Pause, Resume, Tick and Stop. Build wraps the same [GameBuilder](../Source/GameBuilder.cpp) used by the command line. Supply GameBuilder::Settings, including scene order and explicit assets. |

The editor uses ordinary C++ results with a boolean `ok` and an ordered JSON `data` value. File conflicts return LS409. LS428 requires saved buffers. LS403 identifies an invalid execution mode. LS404 identifies missing bindings. LS410 identifies obsolete field overrides. LS422 identifies rejected values or a failed compile. The diagnostics array in status contains Roslyn codes, severity, project file and span. Managed faults are recorded in `Scripts::messages` with code LS600, owner and instance IDs, callback, exception and source frames.

### Query, edit, diagnose and retry

This example assumes an editor-thread caller with a loaded ModuleScene and a compiled CustomBehaviour entry. The document revision and project revision have different scopes. Read the current document before retrying an edit. Merge with the current text instead of blindly resubmitting stale content.

```cpp
auto& tools = Authoring::project();
auto files = tools.documents();
auto keys = tools.api().at("types").at("Lightsteam.Key").at("values");
auto tree = tools.inspect(scene, true);
auto path = std::string("Assets/CustomBehaviour.cs");
auto document = tools.buffers().at(path);
auto edit = tools.edit(path, document.revision, document.text + "\n// Movement\n");
if (edit.ok) {
    auto stale = tools.edit(path, document.revision, document.text);
    if (!stale.ok && stale.data.at("code") == "LS409") {
        auto current = tools.buffers().at(path);
        auto retry = tools.edit(path, current.revision, current.text + "// Reviewed\n");
        if (retry.ok) tools.save(path, retry.data.at("revision").get<uint64_t>());
    }
}
auto rejected = tools.setField(scene, instanceId, "speed", 25);
if (!rejected.ok && rejected.data.at("code") == "LS422") {
    auto hi = rejected.data.at("expected").at("max").get<double>();
    auto corrected = tools.setField(scene, instanceId, "speed", hi / 2);
}
```

[ScriptTest.cpp](../Source/ScriptTest.cpp) contains the executable version, including discovery, an invalid value, a stale document, controlled Tick, native transform readback, restoration and rollback. Its separate ImGui test drives the actual controls.

## Assembly and ownership boundaries

- [ManagedHost.cpp](../Source/ManagedHost.cpp) loads the versioned `InvokeV2` entry point. The x64 function table and sequential frame, query and result layouts in [ScriptAPI.h](../Source/ScriptAPI.h) must match [NativeBridge.cs](../Managed/Lightsteam/NativeBridge.cs) and [Physics.cs](../Managed/Lightsteam/Physics.cs). Deploy the native host and Lightsteam.dll together. Existing gameplay assemblies retain the same public API.
- Simulation and game gizmos borrow a frame record for one synchronous call. The scheduler fetches eligibility in one batch and refreshes it on activation changes. Typed callbacks handle validity, transforms, world-to-screen projection and raycasts. Variable-length gameplay commands use MessagePack, including binary gizmo line vertices. Editor tools, lifecycle commands and saved data still use JSON. The caller owns request storage. Native reply storage lasts until the next call on that thread. The host frees managed control replies and error strings with CoTaskMemFree.
- [Runtime.cs](../Managed/Lightsteam/Runtime.cs) owns the collectible Gameplay context and the live behaviour list. The API assembly stays shared. Gameplay DLLs and matching PDBs load from bytes. The session's class-to-asset map is fixed at startup. Scene generations invalidate earlier wrappers. Runtime object handles carry a slot and generation so reusing a destroyed object’s slot cannot revive a stale reference. Editor previews use the authored scene. The reverse callback is installed only for synchronous engine-thread entry. No worker thread can use it.
- [ScriptRuntime.cpp](../Source/ScriptRuntime.cpp) implements native lookups, resource checks, hierarchy mutation queues and the shared simulation entry. [RuntimeMaterials.cpp](../Source/RuntimeMaterials.cpp) handles material instances, shader queries and global values. [ModuleScene](../Source/ModuleScene.cpp) retains the authored root and its registered cameras, then runs the simulation in PreUpdate ahead of renderer preparation. Stop restores the original registrations and clock.
- [Compiler.cs](../Managed/Tools/Compiler.cs) runs only with the editor extension. A separate transient assembly context reads declared field defaults and metadata. No gameplay Type, instance or delegate is stored in the editor descriptor tree. Native code publishes the artifact location only after successful emission, reflection and revision verification. The game archive contains ordinary serialized scene entries. The API and runtime files remain outside the archive.
- Component tags 0 through 5 and resource tags 0 through 6 keep their original meanings. Script entries use component 6 and script metadata uses resource 7. Authored fields are stored as typed overrides. The reference flag allows hierarchy copies to remap UUIDs without rewriting arbitrary strings.

## Running the checks

Run from the checkout root in a Visual Studio Developer PowerShell. Use your validation layer directory or omit LayerPath when it is registered. Run UI checks sequentially on an interactive Windows desktop.

```powershell
msbuild LightsteamEngine.sln /m:3 /p:Platform=x64 /p:Configuration=Debug
msbuild LightsteamEngine.sln /m:3 /p:Platform=x64 /p:Configuration=Release
$layer = Join-Path $env:VULKAN_SDK Bin
.\Validate-Scripting.ps1 -Configuration Debug -LayerPath $layer
.\Validate-Scripting.ps1 -Configuration Release -LayerPath $layer
.\Validate-Vulkan.ps1 -GameBuild -LayerPath $layer
```

Each scripting run creates a fresh `CS-*` project beside the selected editor executable with a generated shader, material, scripts, metadata, scenes and copies of editor resources. The harness redirects .NET roots to a nonexistent directory and removes SDK paths from the child environment. The native host checks which CoreCLR module Windows actually loaded. A script-only shader dependency must be present in loose output. Both exported games run from a different working directory. Tests read the main camera's rendered-frame position and require the gameplay-requested scene change. The player test never requests a scene switch itself.

The service test deliberately generates compiler errors, a constructor exception, a callback exception and a stale object access. These are expected. Check the PASS assertions, player JSON, process exit codes and Vulkan validation messages. Keep editor.out, controls.out, the player traces and matching .err logs. The shader and camera regression harness retains its own VulkanTest and BuildTest fixtures. The HLSL checks cover DXC diagnostics and keeping the last working shader after a failed compile.

## Verification record for this checkout

Windows x64, Visual Studio 18 Community, .NET SDK 11.0.101, app-local .NET 10.0.16, Roslyn 5.0.0, NVIDIA GeForce RTX 3060, Vulkan 1.4.351. The following PowerShell commands show the tools and parameters used. The validation layer came from a temporary directory on this machine. Substitute your own path for a different installation.

```powershell
dotnet restore Managed/Tools
$msbuild = 'C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe'
& $msbuild LightsteamEngine.sln /m:3 /p:Platform=x64 /p:Configuration=Debug /v:minimal
& $msbuild LightsteamEngine.sln /m:3 /p:Platform=x64 /p:Configuration=Release /v:minimal
$layer = 'C:/Users/Robert/AppData/Local/Temp/ls-vkmig-72d1/validation'
.\Validate-Scripting.ps1 -Configuration Debug -LayerPath $layer
.\Validate-Scripting.ps1 -Configuration Release -LayerPath $layer
.\Validate-Vulkan.ps1 -GameBuild -LayerPath $layer
dotnet build Output/bin/CS-7467e420/Lightsteam.Game.sln -c Release -p:NuGetAudit=false
```

All checks below were automated. Local build logs are in `Output/{Debug,Release}-scripts.log`, `Output/IDE-scripts.log`, `Output/{Debug,Release}-scripting-test.log` and `Output/Vulkan-scripts.log`. The individual scripting logs are under `Output/bin/CS-870ed83c` (Debug) and `Output/bin/CS-739e3d2f` (Release). Disposable folders and logs are ignored by Git. Each rerun generates fresh project IDs.

| Check | Observed result |
| --- | --- |
| Native and managed builds | Both x64 configurations built the editor, core and player. The optional IDE solution built with one CS0649 warning on the private camera field assigned by reflection. |
| Authoring services | Without UI interaction, discovered W and Translate, rejected a stale revision and an out-of-range value, retried both, attached by ID, ticked a camera from X=0 to X=3 and restored X=0 on Stop. Verified unsaved semantic queries, rename, format, stale job rejection, external edit protection and all five field attributes. |
| Actual editor controls | Automated ImGui input exercised Suggest, Definition, creation, typing, saving, compilation, two attachments, slider editing and navigation to CS1513 and CS0029. The test saved and reopened the scene through the scene API. Each service run presented 20 frames. The controls runs presented 191 Debug and 190 Release frames with zero Vulkan validation errors. |
| Compile and Play recovery | Both invalid sources blocked new Play and export, preserving the previous DLL. Fixed source compiled. A failed constructor restored the camera and authored state. After a paused compile, Tick and Resume each moved 3 units. The next session moved 6 in one frame. |
| Persistence and isolation | Verified same-class instances, forward references, private and hidden fields, enum lists, arrays, missing class recovery, remapped duplicates, unsaved object state, selection, private material parameters and unchanged scene and material files. |
| Lifecycle and faults | Two runs with ticks and 30/120 Hz frame deltas each recorded 2 Start, 9 FixedUpdate, 8 Update, 4 enable, 4 disable, 2 quit and 2 destroy calls on the two recorded instances. An additional destroyed object received no quit. Two faults per run came from the deliberate exception and destroyed reference. Both had Update stack frames. The scene test repeated Test → Second → Test twice, delivering one event per activation and quit only at Stop. No retained session was reported. |
| Scripted exports | All four combinations of configuration and packaging passed. Each player reported `Test.sc` at X=3 on frame 1, then `Second.sc` at X=9 on frame 4 with no script messages. Each loaded the bundled CoreCLR. Source, editor binaries and Roslyn were absent. |
| Script-free regression | The Release Vulkan suite passed shader compilation, invalid shader recovery, both camera views, scene save/load, FPS controls and Build and Run. Loose and compressed players each ran two scenes for 40 frames with zero validation errors. |

Earlier runs exposed a missed ImGui click with simultaneous editor tests and one Windows access denial on the final export folder rename. The controls test now retries focus and runs sequentially. Publication retries only access and sharing failures for up to one second and never replaces an existing build. The final runs above passed.

**Manual and unverified checks.** No manual walkthrough or physical keyboard and mouse playthrough was performed. The sample compiled. Automated motion came from the test behaviour. The machine had the SDK installed, so these checks demonstrate actual private runtime resolution with restricted environment paths, without a separate clean-machine test. Arbitrary user threads, leaking external subscriptions, native crashes and infinite loops were not exercised.
