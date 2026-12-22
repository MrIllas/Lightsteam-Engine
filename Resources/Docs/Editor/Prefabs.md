# Prefabs

A `.prefab` asset stores a reusable GameObject hierarchy, components and serialized script fields. Each linked instance has its own object and script IDs. A cube icon marks the instance root in [Hierarchy](Hierarchy.md).

## Create a prefab

Stop Play. Drag a non-root object from Hierarchy onto a writable folder or the background in [Library](Library.md). Alternatively, right-click the object and choose **Save as Prefab...**. Check **Folder**, enter a new name without the extension and click **Save**. The original object becomes a linked instance.

References to objects and scripts inside the hierarchy follow each new instance. Asset references stay shared. A reference to a scene object outside the prefab prevents saving. Clear that field or move its target into the hierarchy, then assign scene-specific references on individual instances.

## Place and nest instances

Drag a single prefab from Library onto a parent in Hierarchy, or onto [Scene](Scene.md) to add it under the scene root. The prefab keeps its saved local transform. Use the Inspector to adjust its placement.

Place a prefab inside another prefab to keep a nested link. Nested instances receive updates from their own sources. Circular dependencies are rejected.

## Edit the source

Double-click the asset in Library or click **Open Prefab** in [Inspector](Inspector.md). The editor sets the current scene aside and displays the prefab in isolation. Keep exactly one object under the temporary root. Edit that object and its descendants in the normal Scene, Hierarchy and Inspector panels.

The top toolbar shows the asset path. **Save** writes the source and stays in prefab mode. **Back** offers **Save and return**, **Discard unsaved edits** and **Cancel**. Discarding edits preserves earlier saves. Return to the scene before using Play, scene save, scene switching or project history.

## Overrides

Edit a linked instance to override inherited values, add or remove objects and components, or change parenting. Moving a child outside its containing instance detaches it from that instance. Select the instance or a descendant in Hierarchy. Inspector shows each containing prefab with its destination asset path.

- **Overrides** lists changed properties and structural additions or removals. **Revert** beside a change restores that property or branch.
- **Apply** writes all overrides of the displayed instance to its source, including its transform. Check the destination before confirming **Apply to source**. Apply to a containing prefab to keep a nested change specific to that container. Apply to the nested prefab itself to update all its instances.
- **Revert** beside Apply restores the entire instance from its saved source state, discarding local changes.
- **Unpack** removes that link and preserves the current objects. Other nested links remain intact.
- **Refresh** checks source assets for updates. Locally overridden properties take precedence.

## Missing sources and removed children

If a source disappears or fails to load, its saved instance stays in the scene with a warning. Restore the asset and its metadata through [History](History.md#pending-deletions), then click **Refresh**. To keep the objects independently, use **Unpack**. Resolve missing links before Play or export.

When a source removes a child, Lightsteam preserves locally edited or referenced objects and their required ancestors as local overrides. Inspector warns about preserved objects. Untouched, unreferenced children disappear on refresh.

## Spawn at runtime

Assign a [Prefab](../API/Prefab.md) asset to a public script field in Inspector. An instance created during Play lasts only in the runtime scene.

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

Export collects prefabs referenced by included scenes, serialized fields and nested instances. For assets found only by ID at runtime, include them explicitly in [Project Settings](Project-Settings.md). The exported player uses resolved hierarchies without the editor's override metadata.
