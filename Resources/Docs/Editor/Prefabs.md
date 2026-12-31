# Prefabs

A prefab is an object with its children, saved as an asset that you can place many times. Change the prefab and every copy, called an instance, follows. A cube icon marks instances in the [Hierarchy](Hierarchy.md).

## Create a prefab

Drag an object from the Hierarchy into a folder of the [Library](Library.md), or right-click it and choose **Save as Prefab...**. The object becomes the first instance. Play must be stopped, and the root of the scene cannot be a prefab.

References between objects inside the prefab work in every instance. A reference to an object outside it prevents saving. Clear that field, save, and set it on each instance.

## Place and nest instances

Drop a prefab onto an object in the Hierarchy to use its saved local position. Drop it into
[Scene](Scene.md#transform-tools) to place it at the marker under the pointer. The new
position belongs to that instance.

You can put a prefab inside another one. The inner instance still follows its own prefab. A prefab cannot contain itself.

## Edit the source

Double-click the prefab in the Library, or choose **Open Prefab** in the [Inspector](Inspector.md). The editor sets your scene aside and shows only the prefab. Keep exactly one object under the temporary root.

The toolbar below the menu shows the file in place of the Play controls. **Undo** and **Redo** work within this editing session.
Use **Save**, **File > Save Prefab** or **Ctrl+S** in Scene, Hierarchy or Inspector to write
the prefab. **Back** returns to the scene and asks about unsaved edits. Return to the scene
before you use Play, open another scene or use the project history.

## Overrides

An indicator beside a property marks a local override. Right-click its label to see the inherited value, **Revert override** or **Apply property to source**. For a nested prefab, check the source path before choosing which asset to change.

Change an instance as you like: values, objects, components or parents. These changes are its overrides and they win over the prefab. The Inspector shows each containing prefab with its file.

| Control | Effect |
| --- | --- |
| **Overrides** | Compares the source and instance values. **Revert** beside one restores its source value. |
| **Apply selected...** | Writes only the checked overrides to the source prefab. |
| **Apply** | Writes all changes of this instance to the prefab, including its position. Check the file before you confirm. |
| **Revert** | Discards all changes of this instance. |
| **Unpack** | Removes the link and keeps the objects. |
| **Refresh** | Looks for changes to the prefab file. |

To share a door's color and opening speed while keeping its placement local, open **Overrides**
in the Inspector. Compare **Source** and **Instance**. Expand **Compare values** for long entries.
Check the color and speed, leave the position unchecked and choose **Apply selected...**.
Review the file path and the checked changes, then choose **Apply to source**. You can undo
the batch in one step.

With nested prefabs, apply to the outer one to change only that combination. Apply to the inner one to change all its instances.

Moving a child out of an instance disconnects it from the prefab.

## Missing sources and removed children

If the prefab file is missing, its instances stay in the scene with a warning. Restore the file through [History](History.md#pending-deletions) and choose **Refresh**, or choose **Unpack** to keep the objects. Fix this before Play or export.

If the prefab loses a child that you changed or that something refers to, the instance keeps it and the Inspector warns you. Other removed children disappear.

## Spawn at runtime

Give a script a public [Prefab](../API/Prefab.md) field and assign the asset in the Inspector.

```csharp
using Lightsteam;

public sealed class SpawnEnemy : Behaviour
{
    public Prefab enemy;

    public override void Start()
    {
        if (enemy != null)
            Instantiate(enemy, new Vector3(0, 0, 5), Quaternion.Identity);
    }
}
```

An export includes prefabs used by scenes, script fields and other prefabs. Add a prefab that you only find by ID to **Additional resources** in [Project Settings](Project-Settings.md#build-settings).

[Prefab API](../API/Prefab.md) · [Instantiate](../API/GameObject.md#instantiate)
