# Animator

Open **Editors > Animator** and select a rigged model. Each node has
its own clock, pose and parameters. Double-click a state to preview it. Press **Stop graph preview** to pause it. Drag a state to move it in the graph.

## Transitions

Choose a clip under **To**, click **Add state**, then **Set entry**. Add a second
state. Choose **From** and **To**, or click a source and Shift-click the destination.
Press **Connect**. The first matching transition in the list wins. Use **Up** to
change priority.

- Set a crossfade in seconds and an optional exit phase from 0 to 1.
- Add conditions using a named parameter. All conditions must pass. A trigger resets
  when consumed. Use **Match phase** for cycles such as walking and running.
- Set a group path such as `Locomotion/Ground`. A source of `Locomotion/Ground/*`
  matches the group and its descendants. A source of `*` matches any state.
- During Play, watch the current state, time and parameters. Set parameters with
  [Animator.SetFloat](../API/Animator.md#setfloat).

Under **Parameters and layers**, choose **Parameter type** before adding a
parameter. Boolean and Trigger store zero or one. Integer rounds to the nearest
whole number. Float keeps fractional values.

### Nested state machines

1. Set the Walk state's group to `Move/Slow`.
2. Open **Nested state machines**. Set **Group** to `Move/Slow`, choose Walk as
   **Entry** and click **Add machine**.
3. Add a parent group `Move` with entry `@Move/Slow`. Set its **Exit to** to Idle.
4. Connect Idle to `@Move` with a movement condition. Connect `Move/*` to `@exit`
   with a stop condition. The child's default exit passes control to its parent,
   which returns to Idle.

An entry must lead to a clip. The window restores the previous machines if a change
leaves an entry that is missing or points back to itself.

## Blend trees and layers

For a 1D tree, use an X parameter such as Speed. Add samples for Idle at 0 and
Walk at 1. For a 2D tree, assign a Y parameter and give each sample distinct X and Y
coordinates. Synchronize cyclic motions to share a normalized phase.

Layers blend in list order. Use a bone mask to limit a layer to part of the body.
An additive layer applies its difference from the rest pose. A weight parameter
lets scripts control the amount. A layer keeps its own clock when the state below it
loops or changes. A layer with blend samples follows that state's phase while
**Synchronize** is on.

## Retargeting

Drop the source model under **Retargeting**. Keep **Match humanoid aliases**
enabled for common humanoid bone names. Turn it off for exact names on generic
rigs. Correct individual mappings and give each source a unique prefix.
**Auto map** clears manual overrides.

To align different rest poses, save the reference pose as a clip in
[Animation](Animation.md). Preview that clip here and press **Use current reference pose**. **Use bind pose** returns to the
imported reference. Press **Rebuild clips** after changing the mapping or pose.
Check a contact pose and a full stride before adjusting **Translation scale**.

## Motion and physics

| Control | Effect |
| --- | --- |
| InPlace | The script controls movement. Use clips authored in place for Ember. |
| Apply | Extract translation and rotation from the chosen motion bone. |
| Hybrid | Choose the axes and turn to apply to the owner. |
| Capture motion sample | Store a pose and label its velocity and turn for matching. |
| TwoBone or FABRIK | Move a chain toward a model-space target. Use a pole for bend direction. |
| Aim or LookAt | Point the bone's positive Z axis at the target. |
| Ground foot | Probe the floor, solve the leg and adjust the selected pelvis. |
| Build ragdoll | Add bone bodies and joints. Inspect collision radii before Play. |

Matching uses VelocityX, VelocityZ, AccelerationX, AccelerationZ and Turn. The horizon
predicts velocity. Switch penalty discourages frequent changes. Matching scales the
clip rate to travel speed. Use the **Evaluation** controls for distant characters.
A distance of zero disables throttling. Root motion, foot placement, sockets and
physics require full updates.

For each grounded foot, set **Sole height** to the offset from the contact point
to its bone in metres. **Weight** blends the foot correction. Pick **Pelvis** to
let the body lower when a leg would otherwise fall short. A foot the clip lifts
keeps its height above the ground. Placement pauses while a CharacterController is
in the air. **Ground probe** controls the distance checked above and below each foot.

For a travelling clip in InPlace mode, enable **Remove horizontal travel and turn**.
For a moving hand, head or eye target, choose a node in **Track scene node**
in the constraint. Lightsteam converts the node's position to model space each update.

Use **Distant bone branches** to hold a branch and all its children in the bind
pose during reduced updates. The panel shows sample count and evaluation time.
Events continue to use simulation time when a visual update is skipped.

## Share settings

Select **Asset type**, enter a new name and press **Save as asset**. To apply a
snapshot, choose the matching type and drop the file from Library onto **Load asset**, or click the button to choose it.

| File | What it applies |
| --- | --- |
| `.animator` | Controller settings on the current rig. Rebind scene targets on the new character. |
| `.skeleton` | Bone hierarchy and rest transforms. A model with a rig uses this as a reference pose. |
| `.bonemask` | Bone weights for an existing **Layer number**, starting at 1. |
| `.retarget` | One source model and its mapping, plus an optional reference pose. Choose an existing **Source number** or the next slot, starting at 1. |
| `.motion` | Motion matching samples for a rig with the corresponding clips. |

Each instance keeps its own copy of the loaded values. Use [Animation](Animation.md#clip-files)
to share a clip that stays linked and [Timeline](Timeline.md) to share a sequence.
