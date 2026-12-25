# SceneIconAttribute

**Namespace**  `Lightsteam`
**Inherits**  System.Attribute

Shows a clickable icon in the Scene view at every object that has the behaviour. The icon does not appear in Game or in exported games.

## Example

Import the texture first, then compile the script.

```csharp
using Lightsteam;

[SceneIcon("Assets/Icons/SpawnPoint.png")]
public sealed class SpawnPoint : Behaviour {}
```

## Constructor

`SceneIconAttribute(string path)`

Apply it to a [Behaviour](Behaviour.md) class. The path starts at the project folder and names an imported texture.

## Path

`string Path { get; }`

Returns the path supplied to the attribute constructor.

## See also

[Gizmos](Gizmos.md) · [Scene icons](../Scripting/Gizmos.md#scene-icons) · [Scene gizmos menu](../Editor/Scene.md#gizmos)
