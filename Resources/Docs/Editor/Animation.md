# Animation

## Place Ember

1. Right-click in **Hierarchy** and choose **New > Ember**.
2. Put the character's origin on a surface with a collider. Frame it with your scene's camera.
3. Wait for C# compilation to finish and press **Play**.

Use WASD or the arrow keys to walk, hold Shift to run and press Space to jump.
The controller steers relative to the main camera. Each copy responds to the keyboard
until you turn off **PlayerInput** on its EmberController. Disable the script if a
cutscene or a different script should have full control.

Placement adds only the character. It installs the model, material, texture, controller
and script under `Packages/Ember`. Adjust speed, acceleration, jump height, landing
threshold and idle timing in the Inspector. Gravity comes from the script. If Ember
falls immediately, check the floor collider and the scene's layer settings.

## Animate with Ember

Ask [Ember](Ember-Chat.md) to work on a character and name the motion. For example, try
"Preview a slower walk for the guard. Keep the feet planted and show me the side view."

Ember opens the Animation tab. Watch the timeline and the 3D view. A preview stays in memory.
**Apply** writes the result. **Discard** drops the draft. Changing a key yourself pauses
Ember. Finish your edits and choose **Resume Ember** when you want it to continue.
Save or discard unrelated manual edits before starting. Keep the editor open while reviewing a preview.

For a change to one character, Ember can save a new `.lsanim` and link it to that Animator.
A copy with the same clip name overrides the original on that character. Ask explicitly to
change the shared source if every character should get the edit. Read-only clips require a copy.
Ember can save a finished task through its normal permission and task history workflow.
Applying a preview yourself is a manual edit.

Ember checks motion in this editor. It can inspect rendered frames with a vision model
and Library and Inspector access. Keep the 3D view visible. Numerical checks flag abrupt
rotation, acceleration, possible foot sliding and differences between the first and last
poses. These are clues. A jump or a non-looping action can trigger them intentionally.
Animation checks do not require entering Play.

To reuse a character's motion style across chats, ask Ember to remember the poses,
timing or movement conventions in the project. The lead can use the document tools to
maintain `Assets/Animation-<node UUID>.md`, or the asset UUID when working without a
scene character. Edit or remove this file in the Library like any other Markdown document.

## Motion tools

Expand **Motion tools** under **Clip details** on a writable clip. Changes go into
editable keys. Check the result and save with **Ctrl+S**.

- **copy** and **mirror** sample the pose at **From** and key it at the playhead.
  Mirroring reflects local motion across X and swaps recognized left and right bones.
- **retime** stretches poses, morphs and events to **Duration** in seconds.
- **combine** samples the selected reference from **From** to its end at the playhead.
  It transfers compatible bone tracks. Check the mapping when proportions differ.
- **ik** bakes a selected end joint toward **IK target** in skeleton coordinates.
  **plant** holds the joint at its current position for **Duration**. Check the reach
  of the arm or leg. **smooth** blends a selected pose with its neighbors.
- **walk** and **run** generate a starting cycle for humanoid rigs. Adjust stride,
  stiffness, weight and arm and leg swing. Enable **Root motion** for forward travel.
  **breathe**, **anticipate** and **overlap** add motion to a selected bone.
  Speed changes the time taken. Intensity and exaggeration control the rotation.

## Open a clip

- Double-click an animation clip of a model, or an `.lsanim` file, in the [Library](Library.md).
- Select a character in the scene and press **Edit clip** on its Animator component.
- Choose **Editors > Animation** to return to the last clip.

The window opens as a tab beside **Scene**. Click a tab to switch between them. Drag the tab
down to give the editor its own window, for example on a second screen. Drop its title on the
tabs to bring it back. You can also right-click the tab. The editor remembers where it was.

There is one Animation window. It lists all the clips of the open character under **Clips**.
Another clip keeps the camera where it is. Pressing Play hides its tab until you press Stop.

Drag the panels by their tabs to arrange them inside the editor. Close the ones you do not need, and
press **+** on any tab bar to bring them back. The last panel cannot be closed. **F1** opens the wheel with the
Library, Ember, the Inspector and Find. They open in the main window, also when the editor has
its own.

A clip in a read-only package is **View only**. Press **Duplicate to Assets** to edit a copy.

## 3D view

The character has its own light and floor, apart from your scene. The camera moves like the
[Scene](Scene.md) camera.

| Control | Action |
| --- | --- |
| Click a bone | Select it |
| W, E, R | Move, rotate or scale the bone |
| X | Switch between local and global axes |
| F | Center the bone, or the character when no bone is selected |
| **Skeleton** | Show the bones |
| **Onion skin** | Show the poses shortly before and after |
| **In place** | Keep the character on the spot. Turn it off to let it travel. |

An `.lsanim` file has no mesh. The editor looks for a model with matching bones in the project.
Choose a different one in **Preview model** under **Clip details**. When only some bone names
match, the skeleton belongs to the clip and the mesh follows it.

## Edit poses

1. Drag the ruler of the timeline to the moment you want to change.
2. Click a bone in the 3D view, or pick it under **Bones**.
3. Move or rotate it with the handles, or type values under **Details**.
4. Press **+ Key** or **K**.

A pose without a key goes away when you move to another time. Turn on **Record** to key every
change right away. A key changes the pose at its own time and blends to the keys beside it.

For a face with morph targets, pick a target at the end of **Bones**, adjust its **Weight** and
press **Key morph**.

Press **Ctrl+S** to save. Every character that uses the clip gets the change, in all scenes.
Edits to the clip of a model are saved in its `.meta` file and leave the model file as it is.
**Revert clip edits** returns to the imported clip.

The editor has its own **Undo** and **Redo**. Pressing **Ctrl+Z** in it never changes the scene.
Closing it with unsaved changes asks what to do with them.

## Timeline

Each row holds the keys of a bone or morph target. The first row holds the events. Names in
orange have changes on top of the imported clip.

| Control | Action |
| --- | --- |
| Drag the ruler | Move through the clip. It snaps to the **FPS** under **Clip details**. |
| Space | Play or stop |
| Left, Right | Go to the previous or next frame |
| Drag from an empty spot | Select keys with a box |
| Ctrl+click | Add or remove one key |
| Drag a key | Move the selected keys. **Escape** cancels. |
| Ctrl+C, Ctrl+X, Ctrl+V | Copy, cut or paste keys at the current time |
| Ctrl+A, Delete | Select all keys, or delete the selected ones |
| Ctrl+scroll, Shift+scroll | Zoom or move sideways |

A key that lands on another key of the same row replaces it. Set the playback speed beside
**Loop**. A negative value plays in reverse.

Select a key to change its time and curve under **Details**. **Step** holds the pose until the
next key. **Curve** uses tangents, which are slopes per second.

Open the **Curves** tab to see the values of the selected bone. Choose a channel and an axis.
Drag a point up or down to change its value, or sideways to change its time.

Under **Clip details**, **Source in** leaves out the start of the clip and **Length** sets where
it ends.

## Reimport clips

Clips update when you [save the source model again](../Assets/Import.md#update-an-asset). Your
edits stay on top of the new clips. Press **Reimport clips** to read only the clips again. It
needs the bone hierarchy of the last import.

## Events

Double-click the **Events** row to add an event. Set its name under **Details**. An optional
**End** adds a second callback. Choose the audio or prefab in its
[reference field](Inspector.md#reference-fields). Set **Particles** to fire a ParticleEmitter
on the character. Use [OnAnimationEvent](../API/AnimationEvent.md) to handle the event in C#.

Events are saved with the clip, so every character that plays it raises them.

## Clip files

Press **New clip** under **Clips** to create an `.lsanim` file beside the model. It holds one
clip, its skeleton and its events. To use it, select a character and press **Add clip** on its
Animator component, then choose the file.

The character keeps a link to the file. Changing the clip changes every character that uses it.
A clip with the name of an imported one takes its place.

To animate without a mesh, select a node with a Transform, open **Animator** and click
**Add Animator**. Then add a `.skeleton` or `.lsanim` file.

## Attach objects to a bone

Select the character. Choose a bone on its Animator component and press **Expose bone**. This
adds a child node that follows the bone. Parent a prop to it.

See [Importing assets](../Assets/Import.md) and [Timeline](Timeline.md).
