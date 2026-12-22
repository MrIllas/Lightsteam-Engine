# Cursor

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Control the pointer during Play and in exported games. The cursor is visible and unlocked by default. Pause and loss of focus temporarily release the cursor. In the editor, press Escape to cancel the current lock and show the cursor. Stop restores normal cursor control.

## Example

Inside `Update` with `using Lightsteam;` in the file.

```csharp
if (Input.GetMouseButtonDown(MouseButton.Right))
    Cursor.LockState = CursorLockMode.Locked;
if (Input.GetMouseButtonUp(MouseButton.Right))
    Cursor.LockState = CursorLockMode.None;
```

## Visible

`static bool Visible { get; set; }`

Requested cursor visibility. Locked mode hides the pointer even if this property is true.

## LockState

`static CursorLockMode LockState { get; set; }`

Requested movement restriction. Use [CursorLockMode](CursorLockMode.md) to switch between free, locked and confined input.

## See also

[Input](Input.md) · [Game](../Editor/Game.md)
