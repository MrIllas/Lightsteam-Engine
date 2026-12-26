# Troubleshooting

Open the [Console](../Editor/Console.md) and turn on its **Engine** button, because engine messages start hidden. Look for the first error. Later ones are often a result of it.

## The Game view is empty or black

A gray or black screen usually means that no camera sees anything.

- **No Main Camera set!** Choose one under **Configuration > Diagnostics > Game**. The camera, its object and all parents must be active.
- The object may be outside the picture. Select the camera, find a good view in Scene and press **G**.
- Check that the object has a mesh and a material and is active.
- Check the near and far clipping planes of the camera.

## An object is magenta or pink

Its shader is missing or has never compiled. Open the shader and look for the error in the Console. If the shader was deleted, choose another one in the material.

## An object is black

Lightsteam/Lit needs light. Add a light, check its direction and range, or raise the ambient light on the root of the scene. Lightsteam/Unlit needs none.

## Colors or bumps look wrong

Turn on **Linear data (normal maps, masks)** for normal maps and masks in the [Library](../Editor/Library.md). Leave it off for color textures.

## Input does not work

- Click inside the Game view during Play.
- Use `GetKey` while a key is held and `GetKeyDown` for a single press. Read them in `Update`.
- Check that the object and the behaviour are active and that the game is not paused.

## Objects fall through or do not collide

If an object falls through the floor, check these points:

- Both objects need a collider, and at least one needs a [Rigidbody](../API/Rigidbody.md) or a [CharacterController](../API/CharacterController.md).
- Check **Is Trigger** and the [layer collisions](../Editor/Project-Settings.md#physics).
- Turn on **Continuous collision** for fast, small objects.
- Do not move a body by writing its Transform every frame. That teleports it.

## A raycast finds nothing

It needs an enabled collider that is not on layer 2. A ray that starts inside a box, sphere or capsule ignores that shape. See [Physics](../API/Physics.md#query-options).

## A script is not working, missing or old

- Save all files and check **Code Editor > Problems**. One error stops every new script from loading.
- Code compiled during Play applies on the next Play.
- Two files must not define the same class.
- If the `.meta` file of a script is lost, assign the script again with **Reassign** in the Inspector.

## Play does not start

The Console names the object and field. Usual causes are scripts that do not compile, a missing script or prefab, and an exception while the scene starts.

## A build fails

- Save scenes, scripts, shaders and materials first.
- Every enabled scene needs exactly one main camera, and it must be active. Only a scene with an active **Overlay** [Canvas](../Editor/Game-UI.md#choose-a-canvas) can do without one.
- The message names the scene and the missing asset. Assign it again or remove the reference.

If the game works in the editor but not after the export, an asset that a script finds by ID or name may be missing from [Additional resources](../Building/Export.md#which-assets-are-included). If it works only on your computer, make sure that you copied the whole export folder and that the other computer supports Vulkan 1.3.

## The editor does not start

Check the [system requirements](../Getting-started/Overview.md#system-requirements) and update the graphics driver.

## Ember does not answer

- Check the provider, key and model under **Configuration > Ember > General** and press **Test connection**.
- Editor actions need a model with tool calling.
- A blocked request names the [window permission](../Editor/Ember-Permissions.md#window-permissions) that is missing.
- At the request limit, choose **Resume** to continue.

Never paste an API key into the chat or a bug report.

[Ember](../Editor/Ember.md) · [Configuration](../Editor/Configuration.md)
