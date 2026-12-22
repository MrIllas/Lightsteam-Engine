# Application

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Inspect the active game and request a clean shutdown from a behaviour callback.

## Example

Inside `Start` with `using Lightsteam;` in the file.

```csharp
Debug.Log($"{Application.ProductName} {Application.Version}");
```

## IsEditor

`static bool IsEditor { get; }`

True for scripts hosted by the editor, including Play and its headless simulation. False in an exported player.

## IsPlaying

`static bool IsPlaying { get; }`

True while the game is running or paused. False in Edit mode.

## ProductName

`static string ProductName { get; }`

The product name loaded from [Project Settings](../Editor/Project-Settings.md) at the start of Play or from the exported game manifest.

## Version

`static string Version { get; }`

The game's configured version string. The engine's own version is independent.

## Quit

`static void Quit()`

Requests a clean player exit or Stop in editor Play. The current callback can finish. The editor stays open. Headless simulation does not quit the host.

## See also

[Game](../Editor/Game.md) · [Screen](Screen.md) · [Behaviour](Behaviour.md)
