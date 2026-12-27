# Timeline

Use **View > Development > Timeline** to coordinate several scene objects. Select
a node and add a Director. Choose the sequence duration in seconds. Add a track and
drop a Hierarchy node on its row to bind it. An empty binding uses the Director's node.

| Track | Setup |
| --- | --- |
| Animation | Select an Animator node, a clip, loop behavior and blend time. |
| Position, Rotation, Scale | Move the target, then key its local transform. Rotations use degrees. |
| Active | Values above 0.5 enable the target. |
| FOV | Set the camera's field of view in degrees. |
| Camera | Bind a screen camera for a cut. Assign two other camera nodes to blend between their transforms. |
| Material | Key a numeric property or RGBA color on the target's material instance. |
| Morph | Enter the target name and key weights. |
| Subtitle | Bind a UI Text node and set the text and display range. The text clears at **End**. |
| Audio | Drop a clip to play when the cursor crosses the start. |
| Event | Set a name, optional payload, prefab and burst count. |
| Sequence | Bind a different Director. Disable Play on start on the nested sequence. |

Use **Start** and **End** to trim a track on the timeline. **Source in** offsets its
local clock. **Time scale** controls playback rate. Keys use this local clock.
Use **Record** for transform changes. Expand a key to edit its time, value and
interpolation. Rows evaluate in order. Later tracks can replace earlier values.

An animation track samples its clip from the Director's clock. Clip markers fire
as playback crosses them, including on repeated loops. Seeking is silent. The
Animator holds the last sampled pose after the track ends. Use
[Animator.Play](../API/Animator.md#play) or Resume to return control to the character.
Disable EmberController while a sequence controls Ember.

Scrub the ruler or press **Preview**. The camera preview samples a separate copy of
the scene. Check audio, UI and gameplay events in Play. For reusable settings save
a `.timeline` snapshot. Rebind scene targets after applying it in a different scene.

See [Director](../API/Director.md) for runtime playback.
