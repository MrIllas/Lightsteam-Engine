# Input

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Read keyboard and mouse state in gameplay callbacks. The Game view must have focus in the editor. Use the held state for movement and the press edge for single actions.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
if (Input.GetKey(Key.W)) transform.Translate(Vector3.Forward * WorldTime.DeltaTime);
if (Input.GetKeyDown(Key.Space)) Debug.Log("Pressed");
```

## MousePosition

`static Vector2 MousePosition { get; }`

Position in Game pixels measured from the top left of the camera image. X increases right and Y increases down. The result is `(-1, -1)` outside the visible image or without focus, and the image center while the cursor is locked. Pass valid positions directly to [Camera.ScreenPointToRay](Camera.md#screenpointtoray). Existing scripts that subtract editor window offsets should remove that correction.

## MouseDelta

`static Vector2 MouseDelta { get; }`

Pointer displacement for the frame. Use this for relative motion when [Cursor.LockState](Cursor.md#lockstate) is Locked.

## Wheel

`static float Wheel { get; }`

Mouse wheel movement for the frame. Positive when the wheel turns away from the user, zero when it does not move.

## GetKey

`static bool GetKey(Key key)`

True on the press frame and while the physical key stays held.

## GetKeyDown

`static bool GetKeyDown(Key key)`

True only on the physical key press edge.

## GetKeyUp

`static bool GetKeyUp(Key key)`

True on the physical key release edge.

## GetMouseButton

`static bool GetMouseButton(MouseButton b)`

True on press and while button b is held.

## GetMouseButtonDown

`static bool GetMouseButtonDown(MouseButton b)`

True when button b is first pressed.

## GetMouseButtonUp

`static bool GetMouseButtonUp(MouseButton b)`

True on release of button b.

## See also

[Key](Key.md) · [C# behaviours](../Scripting/Behaviours.md)
