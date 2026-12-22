# Debug

**Namespace**  `Lightsteam`
**Inherits**  System.Object

Send messages to the engine log and editor [Console](../Editor/Console.md) or draw temporary lines in Scene. Call these static methods from an engine callback on the engine thread. The logging methods call `ToString()` on `value` and print `null` for a null reference.

## Example

Check for a camera once when the behaviour starts.

```csharp
using Lightsteam;

public sealed class CameraCheck : Behaviour
{
    public override void Start()
    {
        Debug.Print(gameObject.Name);
        if (Camera.Main == null) Debug.Warning("Missing game camera");
        else Debug.Success("Game camera ready");
    }
}
```

## Log

`static void Log(object value)`

Records an informational message under the ENGINE filter.

## Success

`static void Success(object value)`

Records a green message under the SUCCESS filter.

## Print

`static void Print(object value)`

Records a neutral message. The Console has no separate filter for neutral messages.

## Warning

`static void Warning(object value)`

Records a warning under the ATTENTION filter.

## Error

`static void Error(object value)`

Records an error under the ERROR filter. Logging an error does not stop the callback or throw an exception.

## DrawLine

`static void DrawLine(Vector3 start, Vector3 end, Color? color = null, float duration = 0, bool depthTest = true)`

Draws a world-space segment from `start` to `end` in the editor Scene view during Play. The default color is white. Duration is in scaled seconds, with zero drawing for one frame. Set `depthTest` to false to draw through geometry. Scene changes and Stop clear the lines.

## DrawRay

`static void DrawRay(Vector3 origin, Vector3 direction, Color? color = null, float duration = 0, bool depthTest = true)`

Draws from `origin` to `origin + direction` in the Scene view with the same options as `DrawLine`. The length of `direction` controls the line length. For Game and exported builds, use [Gizmos](Gizmos.md) in `OnDrawGameGizmos`.

```csharp
Debug.DrawRay(transform.Position, transform.Forward * 3, Color.Green, 0.5f);
```

## See also

[Behaviour](Behaviour.md) · [C# behaviours](../Scripting/Behaviours.md)
