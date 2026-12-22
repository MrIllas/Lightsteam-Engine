# MouseButton

**Namespace**  `Lightsteam`
**Underlying type**  int

Pointer buttons for Input queries. X1 and X2 are auxiliary buttons and may be absent on a particular mouse. Game must have focus in the editor.

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
if (Input.GetMouseButton(MouseButton.Left)) Debug.Log(Input.MousePosition);
```

## Constants

| Name | Value |
| --- | --- |
| Left | 1 |
| Middle | 2 |
| Right | 3 |
| X1 | 4 |
| X2 | 5 |

## See also

[Input](Input.md) · [C# behaviours](../Scripting/Behaviours.md)
