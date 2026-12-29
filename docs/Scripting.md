# Scripting internals

How the engine compiles and runs C#. To write gameplay code, read [C# behaviours](../Resources/Docs/Scripting/Behaviours.md) instead.

## Parts

| Part | Files | Role |
| --- | --- | --- |
| API | `Managed/Lightsteam` | The public types that scripts use, and the runtime that calls them |
| Host | `ManagedHost.cpp` | Starts .NET and finds the entry point |
| Bridge | `ScriptAPI.h`, `ScriptRuntime.cpp`, `NativeBridge.cs` | Calls between C++ and C# |
| Compiler | `Managed/Tools/Compiler.cs` | Roslyn. Used by the editor only. |
| Services | `Authoring.h` | Documents, compilation and script fields for the editor |

## Compiling

1. `Authoring::Project` takes a snapshot of all scripts, including unsaved text.
2. A worker thread runs the compiler, which writes `GameScripts.dll`, its debug symbols and `GameScripts.types.json` with the classes and fields.
3. The editor checks that the scripts did not change in the meantime.
4. The new version is published. Until then, the last working version stays in use.

The language version is C# 14. The compiler also formats code and answers questions about completion, signatures, definitions, references and renames.

Reading the default values of fields creates an instance of each behaviour. This is why scripts must not call the engine in constructors.

## Running

The host loads the bundled .NET and calls `Lightsteam.NativeBridge.InvokeV2`. `Runtime.cs` loads the scripts from memory in a collectible assembly context, so that the files stay unlocked and Stop can unload them.

**C++ and C# must match.** The structures in `ScriptAPI.h` have the same layout as those in `NativeBridge.cs`. Change both together, and always ship the engine and `Lightsteam.dll` from the same build.

The bridge has two kinds of calls:

- Direct functions for frequent work: object lookup, transforms, raycasts and physics.
- One general `command` with MessagePack data for everything else.

Pointers in a call are only valid until it returns. All calls happen on the engine thread.

### Object handles

A C# object holds a 64-bit handle with a slot and a generation. When an object is destroyed, the generation of its slot changes. An old handle then fails the check instead of finding a new object in the same slot. This is what `IsValid` tests.

### Errors in scripts

An exception stops only the behaviour that threw it and is reported with code LS600, the callback and the source line. An exception while Play starts cancels Play and restores the scene.

## Script data in scenes

An object stores each behaviour with a UUID, the UUID of the script file, the class name and the fields that were changed in the Inspector. Fields without a change follow the initial value in the code. References to objects are marked, so that duplicating objects can redirect them.

## Authoring services

`Authoring::GetProject()` returns the service of the open project. Call it on the engine thread. It needs no window, which makes it useful for tests and tools.

| Methods | Purpose |
| --- | --- |
| `Refresh`, `Documents`, `Assets`, `Search` | Read the project |
| `Create`, `Edit`, `Save`, `SaveAll`, `Reload`, `Relocate`, `Remove` | Change files |
| `Compile`, `Poll`, `Status`, `Verify`, `Publish` | Compile. The editor calls `Poll` every frame. |
| `GetApi`, `Types`, `QueryLanguage` | Read the C# API, the project's classes and language information |
| `Inspect` | Read the scene, or the original scene during Play |
| `Attach`, `ChangeScript`, `SetField`, `ResetField`, `Duplicate` | Change behaviours and fields |
| `SceneFile`, `SetControl`, `Build` | Load and save scenes, control Play, export |

Methods that change something return a `Result` with `ok` and JSON `data`. Changes to a document need its current revision, so that nobody overwrites newer text:

```cpp
auto& project = Authoring::GetProject();
const std::string path = "Assets/Player.cs";
auto document = project.Buffers().at(path);
auto result = project.Edit(path, document.revision, document.text + "\n// Reviewed\n");
if (!result.ok)
{
	LOG(LOG_TYPE::ERRO, "%s", result.Message().c_str());
}
```

| Code | Meaning |
| --- | --- |
| LS400 | The request is invalid |
| LS403 | Not allowed in the current mode, for example during Play |
| LS404 | The object, script or class does not exist |
| LS409 | The document changed. Read it again before you retry. |
| LS410 | A saved field no longer exists in the class |
| LS422 | The value or code was rejected |
| LS428 | Save the documents first |

## Adding to the C# API

1. Add the member in `Managed/Lightsteam`. Add [Usage](../Resources/Docs/API/UsageAttribute.md) text if its purpose is not obvious.
2. Add the native side in `ScriptRuntime.cpp`, or a new function in `ScriptAPI.h` and `NativeBridge.cs`.
3. Document it in `Resources/Docs/API`.
4. If available, extend the [local script test](Testing.md) and run `--api-test` with the test runner.

## Gizmos

Scripts draw through `Source/Gizmos`. The lines are drawn by Vulkan inside the camera image, so they can use its depth. Text, icons and handles are drawn by ImGui.

Scene gizmos run the compiled scripts in a separate preview context. A preview can change only the fields and transform of its own object, and these changes go through `SetField` like an edit in the Inspector. The player starts ImGui only if the game has gizmos.

[Architecture](Architecture.md) · [Testing](Testing.md)
