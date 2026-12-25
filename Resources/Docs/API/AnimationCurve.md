# AnimationCurve

**Namespace**  `Lightsteam`
**Inherits**  System.Object

A value that changes smoothly along time or any other input, such as a jump height or damage over distance. Make it a public field to edit it in the [Inspector](../Editor/Inspector.md#curves). Keys stay sorted by time. Two keys at the same time make a step.

Give the field an initial value as in the example. Without one it is null until you press **Create** in the Inspector.

## Example

Inside a behaviour with `using Lightsteam;` in the file.

```csharp
public AnimationCurve jump = AnimationCurve.EaseInOut(0, 0, 1, 2);

public override void Update()
{
    var position = transform.LocalPosition;
    transform.LocalPosition = position with { Y = jump.Evaluate((float)WorldTime.Elapsed) };
}
```

## Constructor

`AnimationCurve()`

`AnimationCurve(params Keyframe[] keys)`

Creates a curve from keys in any order, or an empty one. Invalid keys throw the same exceptions as `Keys`.

## Keys

`Keyframe[] Keys { get; set; }`

A copy of the keys, sorted by time. To change a key, use `MoveKey` or assign the whole array. A key with NaN or infinity throws `ArgumentException`. Null throws `ArgumentNullException`.

## Length

`int Length { get; }`

Number of keys.

## PreWrapMode

`WrapMode PreWrapMode { get; set; }`

What the curve does before the first key. The default is `Clamp`.

## PostWrapMode

`WrapMode PostWrapMode { get; set; }`

What the curve does after the last key. The default is `Clamp`.

## Evaluate

`float Evaluate(float time)`

Returns the value at a time. Where two keys share a time, it returns the value of the later one. An empty curve returns zero.

## Constant

`static AnimationCurve Constant(float timeStart, float timeEnd, float value)`

Creates a curve with the same value everywhere.

## Linear

`static AnimationCurve Linear(float timeStart, float valueStart, float timeEnd, float valueEnd)`

Creates a straight line between two points.

## EaseInOut

`static AnimationCurve EaseInOut(float timeStart, float valueStart, float timeEnd, float valueEnd)`

Creates a curve that starts and ends slowly, like [Mathf.SmoothStep](Mathf.md#smoothstep).

## AddKey

`int AddKey(float time, float value)`

`int AddKey(Keyframe key)`

Adds a key and returns its index. The first form smooths the new key and leaves its neighbours unchanged. The second form keeps the slopes of the key. A key at an existing time goes after the existing one. NaN or infinity throws `ArgumentException`.

## MoveKey

`int MoveKey(int index, Keyframe key)`

Replaces a key and returns its new index, which can change with the time. An unknown index throws `ArgumentOutOfRangeException`. NaN or infinity throws `ArgumentException`.

## RemoveKey

`void RemoveKey(int index)`

Removes a key. An unknown index throws `ArgumentOutOfRangeException`.

## SmoothTangents

`void SmoothTangents(int index)`

Sets both tangents of a key to the average slope toward its neighbours. An unknown index throws `ArgumentOutOfRangeException`.

## See also

[Keyframe](Keyframe.md) · [WrapMode](WrapMode.md) · [Mathf](Mathf.md) · [WorldTime](WorldTime.md)
