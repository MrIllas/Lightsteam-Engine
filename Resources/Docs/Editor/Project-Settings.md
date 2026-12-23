# Project Settings

**View > Settings > Project Settings** controls the exported game. Completed changes save to `BuildSettings.json`. The editor's own window uses [Configuration](Configuration.md).

## Ember

Open **Ember → AGENTS.md** to edit the Markdown file beside `project.lightsteam`. Choose **Source**, **Split** or **Preview**. Type **$** to insert a skill, even one in Manual mode. For example, write “Use $grilling before designing a new level.” Choose **Save** or press **Ctrl+S** in the source editor. Only saved instructions apply to Ember. Keep the file under 64 KiB and leave out secrets.

Review imported or externally changed instructions before trusting them. If a change conflicts with your draft, compare the saved version, then reload it or keep your draft to merge the changes. Project duplication includes this file even when the Vault is omitted. Exported games exclude it.

## Player and display

**Player** sets the product, company, version and optional Windows icon. Use a valid filename for the product. **Display** sets the initial resolution, window mode and VSync.

## Layers

Open **View > Settings > Project Settings > Layers** to name slots 3 and 6 through 31. Use unique names. Reserved slots are 0 Default, 1 TransparentFX, 2 Ignore Raycast, 4 Water and 5 UI. The default [Physics](../API/Physics.md) mask skips layer 2.

Choose the object's **Layer** in [Inspector](Inspector.md#colliders). New objects and older scenes default to layer 0. Objects store their layer index. If you rename a slot, update script calls that use its name, such as [LayerMask.GetMask](../API/LayerMask.md#getmask). Restart Play or rebuild the game to use the updated names.

## Physics

Open **View > Settings > Project Settings > Physics** to set the **Gravity** in metres per second squared. The default is -9.81 on Y.

**Layer collisions** lists every named layer in a grid. Clear a checkbox to let the objects of two layers pass through each other. All layers collide by default. Scripts can change both settings during Play with [Physics.Gravity](../API/Physics.md#gravity) and [Physics.IgnoreLayerCollision](../API/Physics.md#ignorelayercollision). Stop restores them.

## Build Settings

Ctrl+Shift+B opens this category. **Add Open Scene** uses the saved scene. **Add Scene** selects another file. Move rows with **Up** and **Down**. The first checked scene starts the game. Unchecked scenes do not consume indices, so reordering or disabling a row can change the target of `Scene.Load(1)`.

Include dynamically selected resources explicitly. Set the output location before building. **Build and Run** also launches the result.

[Export options](../Building/Export.md) · [Scene loading](../API/Scene.md)
