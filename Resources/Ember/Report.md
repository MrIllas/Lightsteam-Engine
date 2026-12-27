# Ember | Character handoff

![Ember in three-quarter view](Previews/ThreeQuarter.png)

Open [Ember.blend](Ember.blend) to edit the rig and Actions. The default timeline plays Idle. [Ember.glb](Ember.glb) carries the atlas, skin and all twelve animations in one file. Keep [Textures](Textures) beside [Ember.fbx](Ember.fbx) and [Animations](Animations) so their relative image paths resolve. The individual FBXs each contain the full skinned character and one take.

[Turntable](Previews/Turntable.mp4) · [Idle](Previews/Idle.mp4) · [Walk](Previews/Walk.mp4) · [Jump](Previews/Jump.mp4) · [Wireframe](Previews/Wireframe.png)

## In Lightsteam

Choose **Nodes > Ember** or **Hierarchy > Create > Ember**. The first placement installs the engine resources in `Packages/Ember`. Each instance has its own Animator, capsule CharacterController and [EmberController](EmberController.cs) script. The character uses your scene camera and colliders. Set the origin on a walkable surface. WASD or the arrow keys move relative to the camera, Shift runs and Space jumps. Turn off PlayerInput on characters that should ignore the keyboard.

## Geometry and controls

The standing body measures 1.000 m to the top of the curl. The spark brings the rest height to 1.010 m. The pivot sits between the feet at ground level. Blender uses +Z up and −Y forward. Both interchange files use Y up.

| Editable part | Vertices | Triangles | Function |
| --- | ---: | ---: | --- |
| Flame | 866 | 1,728 | Continuous body and tapered, swept crest |
| Feet, pair | 356 | 704 | Splayed toes, flat soles, flexible ankles |
| Eyes, pair | 164 | 320 | Surface-fitted dark patches with independent closure |
| Cinder | 62 | 120 | Detached spark |
| **Total** | **1,448** | **2,872** | **Six skinned meshes, one shared material** |

The 12-bone generic rig uses linear skinning and at most two normalized influences per vertex. Select Ember in the Outliner and enable overlays for posing. Body drives bounce and squash. Upper tilts the face. The four crest joints delay the tip motion relative to the body. The spark inherits Upper so it can drift clear of the curl. The foot bones are independent of Body, with the upper ankle vertices blended back into Body. Scale the eyes along their local Y axis to blink.

```text
Root
├─ Body
│  └─ Upper
│     ├─ Crest.01 → Crest.02 → Crest.03 → Tip
│     ├─ Cinder
│     ├─ Eye.L
│     └─ Eye.R
├─ Foot.L
└─ Foot.R
```

## Motion at 30 fps

| Action | Playback frames | Motion |
| --- | --- | --- |
| Idle | 1–90, loop | Two breathing cycles, drifting spark and a blink around frame 54 |
| Walk | 1–30, loop | Two alternating steps with lateral weight transfer |
| Run | 1–20, loop | Alternating push-off and flight with a delayed crest |
| Fall | 1–24, loop | Lifted feet and a moving spark during descent |
| Turn_Left, Turn_Right | 1–16 | Weight shift and opposing foot pivots |
| Hard_Landing | 1–21 | Deep compression and recovery to Idle |
| Idle_Look | 1–104 | A glance, a blink and a return to the idle pose |
| Jump_Start | 1–10 | Wind-up, compression, launch |
| Jump_Air | 1–30, loop | Stretched body, asymmetrical tucked feet and tip movement |
| Jump_Land | 1–15 | Impact, overshoot, settle to the first Idle pose |
| Jump_Full | 1–55 | Start, one Air cycle, Land |

Looping Actions have a closing key at N + 1 to interpolate back to the start. Play the first N frames in Blender. In an engine, wrap at the end time without holding the duplicate key. FBX importers can prefix take names with the rig or scene name.

**At 1×, Walk travels at 0.41739 m/s and Run at 1.01087 m/s.** Divide horizontal travel speed by the corresponding clip speed to calculate the playback rate. Each sole travels backward at the corresponding constant speed through its support phase. The in-place preview shows that backward motion. Root stays fixed in every Action. The jump video adds a 0.63 m parabolic rise and brief holds solely for presentation. Use the game controller for trajectory and ground contact.

## Art and texture

The original Ember PNG supplied the proportions and three sampled sRGB colors — apricot #ECA477, cream #EFE9DF and charcoal #1C1B1E. The sprite suggests a turning step. The rest model squares the eyes and feet to the viewer. Depth, the rounded heel and the receding crest are interpretations of that single view.

[Ember_Diffuse.png](Textures/Ember_Diffuse.png) is a 512 × 512 RGB atlas with 48 colors. Hand-authored curves and shading strokes are rasterized from the model surface at 4× resolution. An 80-ray per-vertex occlusion bake with 14 cm reach softens recesses. The fixed PS2 light contribution is folded into the diffuse image. A single sRGB image feeds Base Color with metallic 0, roughness 1 and specular level 0. No procedural nodes are required by the game. The mascot brief guided the small movable features, palette, matte surface and close orthographic portraits. The studio fill, rim, backdrop and ground shadow are preview-only.

## Validation

- Blender 5.2.2 LTS reopened the saved source. Six-angle clay and texture reviews, a sprite comparison and pose sheets covered all Actions. The hook taper, eye closure and ankle weighting were refined during review.
- The mesh diagnostic found no open or non-manifold edges, inconsistent winding, degenerate faces, loose vertices, unweighted vertices or z-fighting. Its sole failed attachment rule was Cinder, which is intentionally detached. Eye backs and ankle tops intentionally enter the body.
- The shared UV set occupies 66.16% of the tile. Triangle separation tests across all six meshes found zero positive-area overlaps, flipped UV triangles or collapsed triangles. Area-weighted median density was 293 px/m. The median stretch ratio was 1.06, the 95th percentile 1.19 and the maximum 1.45.
- At every keyed frame, including loop closure, triangle checks found no self-intersections between nonadjacent triangles or unexpected contacts between parts. No foot passed below ground. The largest planted sole drift after travel compensation was under 0.00002 mm per step between samples. All five loops matched their start vertices exactly at closure.
- Each of fourteen interchange files was independently loaded into a reset Blender scene at 30 fps. Checks covered the six meshes, triangle count, UV layer, 512 px texture, armature binding, bone hierarchy, take inventory and frame ranges. Per-frame nearest source vertex comparisons within each part measured at most 0.00072 mm of deviation for FBX and 0.00050 mm for GLB. The GLB importer creates a helper sphere for joint display. It is excluded from mesh counts.
- The four H.264 previews decoded at 900 × 900 and 30 fps. Idle and Turntable each contain 180 frames. Walk and Jump each contain 150. Still images are 1280 × 1280. The Lightsteam character placement test loads the packaged FBX and atlas, plays two independent poses and exports the scene to a standalone player.

## Engine verification

The character uses an unlit material because its atlas already contains painted lighting. To change the response to scene lights, assign your own lit material to the six renderers. The [animation guide](../Docs/Editor/Animation.md) covers clip editing and the [Animator guide](../Docs/Editor/Animator.md) covers transitions.

Run these checks from the directory containing the built editor.

| Editor argument | Check |
| --- | --- |
| `--animation-test` | Interpolation, rig serialization and the twelve FBX and GLB take durations |
| `--animation-scene-test` | Import motion, place two characters, save and reopen the scene, exercise movement and C# events, then check restoration after Stop |
| `--animation-export-test` | Run the scene checks, export a standalone player, launch it and check the rendered image for detail |
| `--ember-test` | Exercise assistant actions, including sequence editing, inspection and the permission check for installing Ember |
| `--animation-benchmark` | CPU clip sampling and bone transforms over 120 measured frames per size |
| `--animation-render-benchmark` | CPU and GPU image comparison followed by a 1280 × 720 render test |

The scene test uses its own floor collider. Placing Ember from the menu adds only the character. The test drives walk, run, jumping, falling, both landing types, direction changes with the arrow keys and the idle variation. It also checks the clip name and playback clocks through the assistant's Play checks.

The same test exercises reusable asset round trips, nested state entry and exit, 1D and 2D blends, masked layers, reduced bone sampling, motion selection, root travel and warping. It checks IK against a moving target, physics contacts, partial impacts and recovery. Timeline checks cover nested sampling, marker ordering, playback rate and silent scrubbing. Set `LIGHTSTEAM_ANIMATION_FBX` to an absolute path to a meshless FBX take to run the optional separate-take check.

The render test uses GLB copies playing Run at different phases. It draws every mesh without culling, waits for GPU completion and measures 20 frames after four warm-up frames. It excludes controllers, physics and gameplay scripts. The following Release measurements used a GeForce RTX 3060 with validation disabled. They describe this test scene only.

| Characters | Meshes | CPU sampling median | Median frame | 95th percentile frame |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 6 | 0.0014 ms | 2.10 ms | 10.15 ms |
| 10 | 60 | 0.0132 ms | 2.15 ms | 9.68 ms |
| 100 | 600 | 0.0452 ms | 3.62 ms | 5.32 ms |
| 500 | 3,000 | 0.1250 ms | 16.46 ms | 17.10 ms |
| 1,000 | 6,000 | 0.2154 ms | 33.54 ms | 41.27 ms |

The CPU sampling column comes from the separate hierarchy benchmark. The frame columns include animation, skinning, drawing and the wait for GPU completion. Dual quaternion skinning uses the CPU. Scaled joints use linear blending to preserve changes in shape.

At 0.00, 0.12 and 0.34 seconds, no color channel differed by more than 3 out of 255 between CPU and GPU skinning. A separate run with Vulkan validation enabled reported zero errors.

## Rebuild

Run `Scripts\Rebuild.ps1` from PowerShell in a working copy. It regenerates the source, exports and previews and replaces those files. Use `-SkipPreviews` to build and validate only the asset. Blender 5.2 handles mesh generation, paint, skinning, animation, export and Cycles rendering. The preview assembly step uses host Python with NumPy, Pillow and imageio-ffmpeg. Temporary frames go to the EmberFrames folder under TEMP or EMBER_TEMP.

Set EMBER_REFERENCE to the path of the original PNG on another machine. The painter falls back to the sampled palette when the file is absent. Scripts/_lib contains the installed PS2 Graphics utilities. The original sprite and engine source are outside the build outputs.

