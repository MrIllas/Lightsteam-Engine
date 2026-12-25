# WrapMode

**Namespace**  `Lightsteam`
**Underlying type**  int

Selects what an [AnimationCurve](AnimationCurve.md) returns outside its keys.

## Example

Inside `Start` with `using Lightsteam;` in the file.

```csharp
var bob = AnimationCurve.EaseInOut(0, 0, 1, 0.5f);
bob.PostWrapMode = WrapMode.PingPong;
```

## Clamp

`Clamp = 0`

Holds the value of the nearest end key. The default value.

## Loop

`Loop = 1`

Starts again from the other end.

## PingPong

`PingPong = 2`

Runs back and forth.

## See also

[AnimationCurve](AnimationCurve.md)
