# C# gameplay in Lightsteam

## First Play

1. Build the Windows x64 solution once, then launch the editor with `Run-x64.bat`. Start in a scene with a main camera and something visible in the Game view. The camera can be added from **Hierarchy > Nodes > Camera Node**.
2. Choose **Scripts > New behaviour...** and create a script under Assets. Choose **Scripts > Compile Scripts**.
3. Select the main camera or a visible mesh and choose your script under **Inspector > Add Component**.
4. Choose **Play** to run the behaviour. Select **Stop** to return to the original scene.
5. Save your scene and add it in **File > Build Settings**. **Build and Run** exports the saved scene. Inspect the result in a new output directory. [Game builds](BuildingGames.md) covers the other settings.

Gameplay is trusted code in the engine process. Constructors and field initializers can run during reflection, even before Play. Keep them free of engine calls and side effects. Put gameplay in callbacks. An infinite loop, native crash, process exit or arbitrary file access can still hang the editor, terminate the process or modify files. The engine can isolate its own scene and material edits. It cannot undo arbitrary operations performed by your code.

## Engine build and distribution

Engine developers need the native prerequisites in the [README](../README.md), a .NET 10 or later SDK with net10.0 targeting support and access to NuGet on first restore. Run the existing solution build for Debug or Release x64. LightsteamCore's MSBuild target invokes `dotnet build Managed/Tools`, restores the pinned runtime and host packs and stages the managed dependency trees before native compilation. A changed managed file can require **Build Solution** if the IDE considers the native project up to date.

- `Managed/Lightsteam.dll`, its configuration, dependency manifest and matching symbols form the shared API.
- `DotNet/host/fxr/10.0.16` and `DotNet/shared/Microsoft.NETCore.App/10.0.16` form a private Windows x64 framework installation. The .NET license and third-party notices are under `Licences/DotNet`.
- `ScriptTools` contains the Roslyn 5.0.0 workspaces, the editor extension, dependencies and notices. Include this directory when distributing the editor.
- `Project/Scripts/<build UUID>` holds separately emitted gameplay DLL and portable PDB pairs. The editor publishes the directory as a unit after success and a revision check. Old cache directories can be deleted with the editor closed. Project sources, sidecars and saved scenes need backups.
- A scripted export receives the private framework and API plus `Managed/GameScripts.dll` and its `GameScripts.types.json` class-to-asset map. Development builds and builds with symbols include both managed PDBs. Roslyn, original source, generated IDE projects and editor plugins stay out. The managed files are adjacent to the executable even with compressed game data. Script-free exports omit the managed payload.

The editor and game do not use an SDK to compile or run gameplay. The host loads the app-local hostfxr by absolute path, supplies its private framework root, requests the assembly loader delegate and verifies the actual loaded CoreCLR path. This uses a framework-dependent component with a locally distributed framework as described by [Microsoft's hosting guide](https://learn.microsoft.com/en-us/dotnet/core/tutorials/netcore-hosting). The pinned [LTS release](https://dotnet.microsoft.com/en-us/platform/support/policy/dotnet-core) must be serviced with the engine. Update both pack versions, deployment paths, runtime configuration and native host version together and redistribute updated builds. See [Roslyn Workspaces](https://www.nuget.org/packages/Microsoft.CodeAnalysis.CSharp.Workspaces/5.0.0) for the editor dependency.

## Authoring

Open **View > Development > Code Editor** and choose **File > New behaviour...**. You can also right-click a folder or empty space in the Library and choose **New > Behaviour...**. Both open a project-relative filename dialog. Use a valid C# identifier for the initial class and a path such as `Assets/Actors/Runner.cs`. Intermediate folders are created. Double-click a script to open it. Right-click for Open, Rename or Delete. To move files, drag the selection onto a folder in the Library tree or grid. Save the affected scripts before renaming, moving or deleting them. Deleted files and metadata go to `.lightsteam/Trash`. Moving a file preserves its asset ID and class name. Renaming a C# symbol is a separate operation. Check attached classes and field overrides after renaming them.

The dockable Code Editor opens C# scripts and HLSL shaders in one tab bar. Each tab has independent undo history, line numbers, highlighting, automatic indentation, matching brackets and brace folding. Use Ctrl+S to save the focused tab or Ctrl+Shift+S to save all. Ctrl+Z and Ctrl+Y undo and redo. Use **Edit > Find / Replace** in the active file. The **Scripts** menu contains the C# commands below. **Scripts > Search project** lists matches in **Locations**. Drag the divider above **Problems**, **Locations** and **API** to resize the panel. Drag it to the bottom to hide the panel and back up to restore it. Closing a tab, closing Code Editor or exiting the engine prompts you to save or discard unsaved changes. External changes reload clean C# documents on the next scan. A conflict preserves the local buffer and blocks saving over the external edit. Copy any changes you want to keep before explicitly reloading.

- Place the caret after a dot and use **Suggest** or Ctrl+Space. Select an entry to replace the typed prefix. **Signature** or Ctrl+Shift+Space shows the symbol or method overloads.
- **Definition** or F12 navigates to source. External definitions show a signature. **References** or Shift+F12 lists source locations. Enter a new name in **Scripts > Rename** to update the project symbol in open and closed buffers. Review changed tabs and save all. **Format** uses Roslyn's formatter.
- **Compile Scripts** emits one assembly from a snapshot of all project files, including unsaved edits. Debounced background analysis and compilation report warnings and errors in **Problems** with inline underlines. Check **View > Development > Console**, with **Engine** messages on, for build status, revision and diagnostic count. Use **API** to search reflected members, enum values and constraints. **Scripts > Compile on save** persists per project.
- Click a diagnostic or an available gameplay frame to open its source. Correct the problem, save and compile again. A syntax or type error leaves the previous DLL intact. New Play and export require saved, current source. Play verifies or compiles before cloning the scene. The native exporter and explicit semantic commands can block briefly. Ctrl+B and Ctrl+Shift+B retain their game-build functions.
- Optional `Lightsteam.Game.csproj` and `Lightsteam.Game.sln` reference the project-local API copy in `.lightsteam` and glob all C# under Assets. Using them in a separate IDE requires your own SDK. Lightsteam uses its own build output. Project code can use the .NET base libraries. Additional third-party package resolution is outside this project format.

## Inspector and saved data

A script source has a stable UUID in its .meta file, a class has a fully qualified CLR name, and each attachment has an instance UUID. An ordered **Script** component holds all entries on a GameObject. Use **Attach script**, drop a script asset there, or choose the class in **Add Component**. Entries have independent toggles, Up, Down, Remove, Open and Reassign. **Duplicate hierarchy** remaps internal object, component-owner and script references, including collections. External references stay unchanged.

Public mutable instance fields appear by default. Use `[SerializeField]` for private fields, `[HideInInspector]` to retain serialized data without showing an editor, `[Header("Movement")]` to start a section, `[Tooltip("Units per second")]` for help and `[Range(0,20)]` for numeric sliders. Static, constant and readonly fields are excluded. Scripts can use booleans, integer and floating-point fields, strings, enums, Vector2/3/4, Quaternion, Color, GameObject, concrete component wrappers, Behaviour subclasses, Resource, Mesh, Texture, arrays and List<T>. The scene JSON uses native numbers, so decimal precision beyond a double is not preserved. Avoid duplicate serialized field names in inheritance chains.

Use pickers or drag hierarchy nodes and assets onto references. None clears a reference. Collections have add, remove and null controls. Saved overrides contain a type name, value and reference-remapping flag. A field with no override starts with its initializer. Hidden overrides survive save, recompilation and reassignment. Missing or incompatible fields and references are reported and retained. Repair by reassigning, restoring a type or field, choosing another reference or explicitly resetting an obsolete override. Playback validates the starting scene. Export validates every enabled scene and collects resources from typed fields and collections. Add dynamically selected assets to Additional resources in Build Settings.

## Runtime API

Use `using Lightsteam;` and inherit from `Behaviour` in a concrete, non-generic class with a parameterless constructor. Multiple classes per file and helper files are supported. The **API** tab reflects the deployed assembly. The following examples show common calls.

| Area | Examples and conventions |
| --- | --- |
| Objects | `GameObject.Create("Target")`, `GameObject.Find("Target")`, `GameObject.FindById(id)`, `gameObject.Name`, `Active`, `Parent`, `Children`, `Destroy()`. Find returns the first matching node in hierarchy order. A created transform is usable immediately. Hierarchy changes commit after LateUpdate. |
| Components | `gameObject.GetComponent<Camera>()`, `gameObject.GetComponents<CustomBehaviour>()`, `enabled`, `InstanceId`. Component references use the owner UUID and expected type. Script references use the individual instance UUID. |
| Transforms | `transform.Position` and `Rotation` are world values. `LocalPosition`, `LocalScale`, `LocalRotation` and XYZ `EulerAngles` are local. `Translate` adds a world delta. `Rotate` adds local degrees. Right is +X, up +Y and forward +Z. Vector3 supplies Dot, Cross, Length and Normalized. Quaternion is XYZW. Use AngleAxis with degrees and Mathf.Clamp or Lerp. |
| Time | `Time.DeltaTime`, `FixedDeltaTime`, `Elapsed` use seconds. `Time.Scale` clamps to 0 through 10 and resets to 1 after Stop. |
| Input | `Input.GetKey(Key.W)`, GetKeyDown, GetKeyUp, GetMouseButton, GetMouseButtonDown, GetMouseButtonUp, MousePosition, MouseDelta and Wheel. Key names represent SDL physical scancodes. Pointer values are in window coordinates. Editor input requires Game focus. |
| Rendering | Use `Camera.Main`, `camera.MakeMain()` and `camera.FieldOfView` in vertical degrees. Read [MeshRenderer.Material](../Resources/Docs/API/MeshRenderer.md#material) for a private copy or `SharedMaterial` to edit the shared instance. Set typed values with `SetColor`, `SetFloat` and `SetTexture`. Use [Shader](../Resources/Docs/API/Shader.md) for lookup and globals, [Light](../Resources/Docs/API/Light.md) for local and directional lights, and `RenderSettings.AmbientLight` for the whole scene. |
| Scenes and logs | `Scene.Current` returns the filename stem. `Scene.Load("Second")` or `Scene.Load(1)` requests a switch from the included list. Indices start at zero. In the editor, check the enabled scenes under Project Settings > Build Settings before Play. `Debug.Log`, `Warning` and `Error` feed the engine log. |

### Scene gizmos

Attach a behaviour such as this one and select the object in the Scene view. Drag the dot on the circle to change the radius, then save the scene. The Inspector shows the new radius.

```csharp
using Lightsteam;

public class RangePreview : Behaviour
{
    public float radius = 3;
    public Texture icon;

    public override void OnDrawGizmos()
    {
        Gizmos.Color = new Color(0.25f, 0.85f, 1);
        Gizmos.LineWidth = 2;
        Gizmos.DrawWireSphere(transform.Position, radius);
        Gizmos.DrawIcon(transform.Position, icon, 20);
    }

    public override void OnDrawGizmosSelected()
    {
        radius = Gizmos.RadiusHandle(transform.Position, radius);
        Gizmos.DrawLabel(transform.Position + Vector3.Up * radius, $"Range {radius:F1}");
    }
}
```

Enabled behaviours on active objects receive `OnDrawGizmos` once per visible Scene frame. The selected object also receives `OnDrawGizmosSelected`. Edit mode uses the last successful script compilation and current field overrides. Constructors and field initializers can run, while gameplay lifecycle methods stay idle. Keep initialization side effects out of constructors. A failed Scene callback reports its exception to Console and stops further Scene callbacks on that instance. Gameplay and game gizmos continue.

In Edit mode, assign the returned value to a serialized field or your own transform. For example, use `transform.Position = Gizmos.PositionHandle(transform.Position)`. During a successful handle edit the engine commits the callback's changed serialized fields and owner transform assignments. Keep unrelated assignments out of these callbacks. Other scene modifications are blocked in Edit mode. Save the scene to keep changes on disk. Play and Pause use live instances, and Stop restores the original scene.

`Update` and `LateUpdate` can submit Scene drawings. Pause retains the last simulation step until Tick, Resume or Stop. During those updates, handles return their input and buttons return false.

**Drawing in Game and exported builds**

Override `OnDrawGameGizmos()` on a behaviour to show drawings and controls to players. All the drawing methods, handles and style properties work here. Existing Scene drawings stay private. To share a drawing, call the same helper from both callbacks.

```csharp
using Lightsteam;

public class RangeControl : Behaviour
{
    public float radius = 2;

    public override void OnDrawGameGizmos()
    {
        var center = transform.Position;
        radius = Gizmos.RadiusHandle(center, radius);
        Gizmos.DrawWireSphere(center, radius);
        Gizmos.DrawText(new Vector2(16, 16), $"Range {radius:F1}");
    }
}
```

The callback runs on the live instance once per visible Game frame during Play and in exported games, including Release builds. It runs after `Start` and before the frame's simulation updates. A handle consumes the left mouse button through release. Read ordinary gameplay input in `Update` so it respects that capture. Other mouse buttons and keys stay available.

The editor skips this callback while Game is hidden. Pause freezes the last game drawing and disables its controls, including during Tick. Stop discards Play changes. The callback can change other objects just like gameplay code. An exception stops only this instance's game gizmos and appears in Console. Keep required simulation logic in the regular updates.

| Area | How to use it |
| --- | --- |
| Style and coordinates | Each callback starts with white `Color`, identity `Matrix`, `DepthTest = true` and `LineWidth = 1` pixel. Use `Gizmos.Matrix = transform.LocalToWorldMatrix` for local coordinates or construct `Matrix4x4.TRS(position, rotation, scale)`. Handle results use the same space as their inputs. |
| Shapes | `DrawLine(from, to)` joins two points. `DrawRay(origin, direction)` uses the full direction length. `DrawSphere` and `DrawCube` are solid. `DrawWireSphere` and `DrawWireCube` draw outlines. Cube sizes are full dimensions. |
| Curves and cameras | `DrawArc(center, normal, from, degrees, radius)` uses a signed angle and starting direction. `DrawBezier(start, control1, control2, end)` draws a cubic curve. `DrawFrustum(position, rotation, verticalFov, nearPlane, farPlane, aspect)` uses degrees and local +Z forward. |
| Assets | Assign a mesh subasset from an expanded model to a `Mesh` field, then use `DrawMesh(mesh, position, rotation, scale)`. Assign a project texture to a `Texture` field for `DrawIcon(position, texture, pixels)`. |
| Overlays | `DrawText(pixels, text)` measures pixels from the top left of the Scene image. `DrawLabel(position, text)` anchors to a 3D point. Text, icons and handles remain visible through geometry. |
| Transform handles | `PositionHandle(position, rotation)`, `RotationHandle(rotation, position)` and `ScaleHandle(scale, position, rotation)` return the edited vector or quaternion. The built-in W/E/R tools move and rotate on world axes and scale on local axes. |
| Other handles | `RadiusHandle(center, radius)` keeps the radius nonnegative. `Slider(position, direction)` follows an axis. `FreeMoveHandle(position)` moves parallel to the camera plane. `Button(position, pixels)` fires once on release over the button. |
| Interaction | Script handles receive input before W/E/R and object picking. The active handle keeps the drag until release. Use the optional `id` argument for stable identity when reordering a list. Otherwise IDs follow call order within a callback. |

### Timing and recovery

Play retains the authored root, selection, scene path and camera registry and constructs a runtime tree from in-memory component state. Each Play uses a new collectible assembly context. Stop restores the original objects even when scripts switched scenes. Only the two Scene gizmo callbacks run in Edit mode. While paused you may save and recompile. Tick and Resume keep using the old assembly. Restart Play to use the new code.

Callbacks run in depth-first hierarchy order, then attachment order. Each phase finishes across the eligible instances before the next phase. Field and reference binding precedes Awake. Initially active instances receive OnEnable. Start runs once before their first simulation callback. Activation changes are reconciled between phases. Each frame has zero or more FixedUpdate calls at 60 Hz with an eight-step bound, Update, then LateUpdate. The engine clamps incoming frame time to 100 ms before scaling. Pause accumulates no time. Tick advances one 1/60-second fixed step and one Update and LateUpdate, remaining paused. The next unpaused frame processes queued scene switches before simulation and camera preparation.

Removal disables active instances and calls OnDestroy. Scene changes reuse the session assembly. Final shutdown first calls OnApplicationQuit on remaining instances. Stop clears engine references and requests collection. Persistent external subscriptions or user threads can prevent unloading. Unsubscribe and cancel custom work in OnDestroy. Failures are isolated per instance with object, instance, callback and stack diagnostics. A managed exception during startup rolls back the Play copy. Callback exceptions disable the affected instance. Native engine calls from worker threads or stale objects are rejected.

See [authoring services and verification](ScriptingArchitecture.md) for the operation contracts and tests.
