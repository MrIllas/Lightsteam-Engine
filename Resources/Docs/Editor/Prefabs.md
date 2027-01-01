# Prefabs

A prefab is an object with its children, saved as an asset that you can place many times. Change the prefab and every copy, called an instance, follows. A cube icon marks instances in the [Hierarchy](Hierarchy.md).

## Create a prefab

Drag an object from the Hierarchy into a folder of the [Library](Library.md), or right-click it and choose **Save as Prefab...**. The object becomes the first instance. Play must be stopped, and the root of the scene cannot be a prefab.

Ember can save any unlocked branch, including UI. Use `create_prefab` with the object UUID in `node` and an unused `path` such as `Assets/Turret.prefab`. Approval saves the branch and links the original object.

References between objects inside the prefab work in every instance. A reference to an object outside it prevents saving. Clear that field, save, and set it on each instance.

## Place and nest instances

Drop a prefab onto an object in the Hierarchy to use its saved local position. Drop it into
[Scene](Scene.md#transform-tools) to place it at the marker under the pointer. The new
position belongs to that instance.

You can put a prefab inside another one. The inner instance still follows its own prefab. A prefab cannot contain itself.

Ember can place a linked instance with `place_prefab`. Pass the asset `path` and optionally a `parent` UUID and a `folder` array of hierarchy folder names. The returned `id` identifies the new root. Use `transform` on that root to position the copy.

## Edit the source

Ember can edit the asset directly without placing it in a scene. Use `inspect_prefab` with the asset path, then `edit_prefab` with the same path, the returned revision and a list of editing steps. Reference nodes by their source UUIDs or unique names.

When the prefab is open, Ember reads your unsaved edits and shows its changes in the prefab editor. Use **Save** when you are ready. When the prefab is closed, Ember saves the validated changes to the asset and refreshes linked instances. If the prefab changes after inspection, Ember must inspect it again.

Use these actions inside `edit_prefab`. Ember checks the whole batch before applying it.

| Target | Add | Remove |
| --- | --- | --- |
| Child object | `create_node` with `name`, optional `kind` and `parent` | `delete_node` with the child’s `node` UUID. This also removes its descendants. |
| Component | `add_component` with `node` and `component` | `remove_component` with `node`, `component` and `instance` when needed |
| Script | `attach_script` with `node` and the compiled class name in `type` | `remove_script` with `instance` set to the attachment’s `instanceId` from `Entries` |

The root object must stay in the prefab. Detaching a script leaves its C# source file intact.

### Script variables and references

Use `script_fields` with the compiled class name in `type` to see which fields the script exposes. To change one, use `script_field` with the script attachment’s `instanceId` in `instance` and the variable name in `field`.

- For data, supply `value`. Use `null` to clear a reference or omit `value`, `target` and `asset` to remove the saved field value.
- For a Library reference, supply `asset` with a readable path such as `Assets/Effects/Spark.prefab` or the asset UUID. Use an array of paths or UUIDs for arrays and lists. A model with multiple meshes needs the exact mesh UUID. Ember checks the field type and saves UUIDs, so the reference survives an asset rename.
- For a reference, supply the target node’s UUID or unique name in `target`. Ember selects the compatible object, component or behaviour. If several match, supply the exact attachment ID in `value` instead.
- Inside `edit_prefab`, use source IDs from `inspect_prefab`. Each placed copy gets its own internal links.
- For a scene object outside the prefab, inspect the placed copy and use a standalone `script_field` action with the copy’s script instance ID. Save the scene to keep the override. A reusable prefab cannot store a scene-only link.

Ember can edit a linked instance with ordinary scene actions. To change only that copy, stop there. To update the source, use `apply_prefab` with the instance root UUID in `node` and the matching asset `path`. This saves **all overrides**, including the root name and transform. Start with a fresh instance to avoid applying unrelated changes. Other copies keep their local overrides.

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
