# Scene and game gizmos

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

Enabled behaviours on active objects receive `OnDrawGizmos` once per visible Scene frame. Every selected object also receives `OnDrawGizmosSelected`. Edit mode uses the last successful script compilation and current field overrides. Constructors and field initializers can run, while gameplay lifecycle methods stay idle. Keep initialization side effects out of constructors. A failed Scene callback reports its exception to Console and stops further Scene callbacks on that instance. Gameplay and game gizmos continue.

In Edit mode, assign the returned value to a serialized field or your own transform. For example, use `transform.Position = Gizmos.PositionHandle(transform.Position)`. During a successful handle edit the engine commits the callback's changed serialized fields and owner transform assignments. Keep unrelated assignments out of these callbacks. Other scene modifications are blocked in Edit mode. Save the scene to keep changes on disk. Play and Pause use live instances, and Stop restores the original scene.

`Update` and `LateUpdate` can submit Scene drawings. Pause retains the last simulation step until Tick, Resume or Stop. During those updates, handles return their input and buttons return false.

## Scene icons

Add a class attribute to display a clickable icon at each object's transform. The path names an imported project texture.

```csharp
[SceneIcon("Assets/Icons/SpawnPoint.png")]
public class SpawnPoint : Behaviour
{
}
```

Open the Scene Gizmos menu to toggle the icon and script callbacks separately. Use `Gizmos.DrawIcon` when you need to choose the drawing position in code. The Scene master switch and class visibility controls leave Game callbacks unchanged.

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
| Transform handles | `PositionHandle(position, rotation)`, `RotationHandle(rotation, position)` and `ScaleHandle(scale, position, rotation)` return the edited vector or quaternion. These handles follow the Scene toolbar snap settings. The built-in W/E/R tools move and rotate in Local, Global or Grid coordinates and scale on local axes. |
| Other handles | `RadiusHandle(center, radius)` keeps the radius nonnegative. `Slider(position, direction)` follows an axis. `FreeMoveHandle(position)` moves parallel to the camera plane. `Button(position, pixels)` fires once on release over the button. |
| Interaction | Script handles receive input before W/E/R and object picking. The active handle keeps the drag until release. Use the optional `id` argument for stable identity when reordering a list. Otherwise IDs follow call order within a callback. |

[API reference](../API/Gizmos.md) · [Scene](../Editor/Scene.md)
