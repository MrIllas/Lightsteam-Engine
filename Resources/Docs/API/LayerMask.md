# LayerMask

**Namespace**  `Lightsteam`
**Inherits**  System.ValueType

A 32-bit bitmask for [Physics](Physics.md) filters. Each bit selects an object layer. Set names under [Project Settings > Layers](../Editor/Project-Settings.md#layers).

## Example

Inside a behaviour callback with `using Lightsteam;` in the file.

```csharp
int mask = LayerMask.GetMask("Default", "Water");
if (Physics.Raycast(transform.Position, transform.Forward, 20, mask))
    Debug.Log("Path blocked");
```

## Constructor

`LayerMask(int Value)`

Stores the supplied bits. Convert implicitly between LayerMask and int. For a saved script field use int.

## Value

`int Value { get; init; }`

The signed integer containing all 32 layer bits. Select one layer with `1 << gameObject.Layer`.

## NameToLayer

`static int NameToLayer(string name)`

Returns a layer index from 0 to 31 for an exact name, or -1 for an empty or unknown name.

## LayerToName

`static string LayerToName(int layer)`

Returns the name for an index from 0 to 31. Unassigned and out-of-range indices return an empty string.

## GetMask

`static int GetMask(params string[] names)`

Combines the named layers into one integer. Unrecognized or empty names contribute no bits. An empty mask matches nothing.

## Operators

`static implicit operator int(LayerMask mask)`

`static implicit operator LayerMask(int value)`

`static bool operator !=(LayerMask left, LayerMask right)`

`static bool operator ==(LayerMask left, LayerMask right)`

LayerMask and int convert to each other without a cast. Equality compares stored components.

## ToString

`string ToString()`

Returns a readable representation of the current value.

## GetHashCode

`int GetHashCode()`

Returns a hash for use in collections. It is unsuitable as a persistent asset ID.

## Equals

`bool Equals(object obj)`

`bool Equals(LayerMask other)`

Tests value equality across the stored components.

## Deconstruct

`void Deconstruct(out int Value)`

Copies the stored components into the corresponding output parameters.

## See also

[GameObject](GameObject.md) · [Physics](Physics.md)
