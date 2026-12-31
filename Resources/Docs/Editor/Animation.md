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

## Edit a clip

Open **View > Development > Animation**. Select a model with an Animator and choose a
clip. Drag the ruler to scrub. The ruler snaps to the displayed FPS. Use the arrow
buttons for a single frame. Set **Rate** to a negative value to preview in reverse.
Turn off **Loop preview** to stop at the end of the clip. **Skeleton** draws the hierarchy in Scene. **Onion skin**
shows neighboring poses. Expand **Dope sheet** to see a row for each animated
bone. Click a diamond to select its bone and jump to that key. Scrubbing or
keying another clip keeps the Animator entry state. Change the entry with
**Set entry** in the [Animator](Animator.md) window.

Choose a bone. Adjust its local position, rotation in degrees or scale, then press
**Key pose**. **Record** keys values as you change them. Enable **Key with scene gizmo**
to key the selected bone with the Scene transform tools. Turn that option off to
move the whole object again. **Expose bone** adds a child socket that follows the
bone during playback. Parent a prop to that socket.

Open **Curve editor** and choose a channel and axis. Click the graph to scrub it.
After **Key pose**, drag a point vertically to change the value or horizontally
to retime the pose. Times snap to the frame grid and stay between neighboring
keys. Bone rotations display in degrees.

**Clip range and keys** controls the source start and playback length. Edit key
times and choose step, linear or curved interpolation. Curve tangents are slopes
per second. **Revert clip edits** clears the selected take's changes. Imported
model data remains intact. For a face with morph targets, pick a target, adjust its
weight and press **Key morph**.

## Reimport clips

After changing animation in the source model, choose **Reimport clips**. Lightsteam updates the imported takes while keeping scene edits and mesh references. Use a separate model import if you changed the bone hierarchy or geometry.

## Events

Type a name and press **Add event** at the cursor. An optional end time adds a second
callback. Choose the audio or prefab in its [reference field](Inspector.md#reference-fields). Set a particle count
to fire a ParticleEmitter on this node. Use
[OnAnimationEvent](../API/AnimationEvent.md) to handle the marker in C#.

## Reuse

Enter a new name and press **Save as asset**. The `.animation` file in Assets
contains the selected take, its skeleton and its event markers. It includes your
key edits. Keep any referenced audio and prefabs in the project.

Click **Load asset** in Animation and choose the file, or drag it from Library onto the button. This replaces any
take and markers of the same name on that Animator. The model stays in place.
To work without a mesh, select a node with a Transform, click **Add Animator**
and drop a `.skeleton` or `.animation` file on its matching row. Turn on **Skeleton**
to inspect the result. Save the scene to keep these changes.

Loading an asset copies its values. To share later edits, save another asset
and apply it to the other characters.

See [Importing assets](../Assets/Import.md) and [Timeline](Timeline.md).
