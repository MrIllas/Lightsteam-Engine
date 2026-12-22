# CursorLockMode

**Namespace**  `Lightsteam`
**Inherits**  System.Enum

Selects how [Cursor.LockState](Cursor.md#lockstate) restricts the pointer while Game is focused.

## Example

Inside `Start` with `using Lightsteam;` in the file.

```csharp
Cursor.LockState = CursorLockMode.Confined;
```

## None

`CursorLockMode.None`

Free pointer movement. The default value.

## Locked

`CursorLockMode.Locked`

Hides the pointer and enables relative motion. [Input.MousePosition](Input.md#mouseposition) returns the Game image center. Read `Input.MouseDelta` for movement.

## Confined

`CursorLockMode.Confined`

Limits movement to the visible Game image or the player window. The pointer remains visible unless `Cursor.Visible` is false.

## See also

[Cursor](Cursor.md) · [Screen](Screen.md)
