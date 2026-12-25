# Scene and game gizmos

Gizmos are lines, shapes, labels and handles that a behaviour draws. Use them to see and edit values in [Scene](../Editor/Scene.md), or to show simple drawings to players.

| Callback | Where it draws |
| --- | --- |
| `OnDrawGizmos` | Scene, for every active object |
| `OnDrawGizmosSelected` | Scene, while the object is selected |
| `OnDrawGameGizmos` | Game and exported games |

## Example

Attach this behaviour and select the object. Drag the dot on the circle to change the radius, then save the scene. The Inspector shows the new value.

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

## Scene gizmos

The two Scene callbacks also run while you edit, with the last compiled version of your scripts. No other callback runs then.

- A handle returns the edited value. Assign it to a saved field or to your own transform, for example `transform.Position = Gizmos.PositionHandle(transform.Position)`.
- While editing, a callback can change only its own fields and transform. Other changes are refused.
- An exception stops the Scene gizmos of that behaviour and appears in the Console. The game keeps running.
- `Update`, `WorldUpdate`, `WorldLateUpdate` and `LateUpdate` can draw in Scene too. Handles do nothing there.

The **Gizmos** menu in Scene hides these drawings.

## Scene icons

Add the [SceneIcon](../API/SceneIconAttribute.md) attribute to show a clickable icon at each object. The path names an imported texture.

```csharp
using Lightsteam;

[SceneIcon("Assets/Icons/SpawnPoint.png")]
public class SpawnPoint : Behaviour
{
}
```

## Game gizmos

Override `OnDrawGameGizmos` to draw for the player. The same methods and handles work, also in exported games.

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

- The callback runs once per frame, before the updates of that frame. It is skipped while the Game tab is hidden, so do not put game logic in it.
- A handle takes the left mouse button until you release it. Read other input in `Update`.
- Pause freezes the drawing and turns off the handles.

To draw the same thing in both views, call one method from both callbacks.

## What you can draw

| Area | Methods |
| --- | --- |
| Style | `Color`, `LineWidth` in pixels, `DepthTest` and `Matrix`. Each callback starts with white, 1, true and the identity. Set `Gizmos.Matrix = transform.LocalToWorldMatrix` to use local coordinates. |
| Lines | `DrawLine`, `DrawRay`, `DrawArc`, `DrawBezier` |
| Shapes | `DrawSphere` and `DrawCube` are solid. `DrawWireSphere`, `DrawWireCube` and `DrawFrustum` are outlines. |
| Assets | `DrawMesh` and `DrawIcon` |
| Text | `DrawText` uses pixels from the top left. `DrawLabel` follows a point in the world. |
| Handles | `PositionHandle`, `RotationHandle`, `ScaleHandle`, `RadiusHandle`, `Slider`, `FreeMoveHandle` and `Button` |

Text, icons and handles are visible through objects. Script handles get the mouse before the W, E and R tools. Position, rotation and scale handles follow the snap settings of Scene.

Handles are told apart by the order of the calls. If that order changes, for example in a list, pass your own `id`.

[Gizmos API](../API/Gizmos.md) · [Scene](../Editor/Scene.md)
