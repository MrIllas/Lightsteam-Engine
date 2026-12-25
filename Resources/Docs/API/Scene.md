# Scene

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Access the current scene and queue transitions. The enabled scene list in Build Settings determines valid destinations. The next unpaused frame processes the switch before simulation. Reacquire references after a switch.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
if (Input.GetKeyDown(Key.Enter)) Scene.Load("Level");
```

## Current

`static string Current { get; }`

Returns the filename stem of the active scene.

## Root

`static GameObject Root { get; }`

The internal root of the current hierarchy. It can lack a transform. Use GetRootGameObjects for user-created top-level objects.

## BuildIndex

`static int BuildIndex { get; }`

Zero-based index among enabled scenes, or -1 if this scene has no enabled entry.

## SceneCount

`static int SceneCount { get; }`

Number of enabled scenes in the current build list.

## Load

`static void Load(string name)`

`static void Load(int index)`

Changes to another scene or level, by scene name or by zero-based index in the build list. For example, Level selects Level.sc. The method returns before the scene is replaced. A scene that is not enabled in the build list throws `InvalidOperationException`.

## GetRootGameObjects

`static GameObject[] GetRootGameObjects(bool includeInactive = false)`

Returns a snapshot of the root's direct children. Pass true to include inactive objects.

## GetAllGameObjects

`static GameObject[] GetAllGameObjects(bool includeInactive = false)`

Returns a depth-first snapshot below Root. The default skips inactive subtrees. Pending edits appear after LateUpdate.

## Raycast

`static bool Raycast(Ray ray, out RaycastHit hit, float maxDistance = float.PositiveInfinity, int layerMask = Physics.DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders)`

Returns true for the nearest hit in the committed scene within maxDistance metres. The layer mask, trigger policy and target match [Physics.Raycast](Physics.md#raycast). Read hit only when the method returns true.

## Reload

`static void Reload()`

Queues the current enabled scene again from disk. Throws `InvalidOperationException` if BuildIndex is -1. Reacquire object and component references after the switch.

## See also

[GameObject](GameObject.md) · [C# behaviours](../Scripting/Behaviours.md)
