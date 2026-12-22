# Ember | Character handoff

![Ember in three-quarter view](Previews/ThreeQuarter.png)

Open [Ember.blend](Ember.blend) to edit the rig and Actions. The default timeline plays Idle. [Ember.glb](Ember.glb) carries the atlas, skin and all six animations in one file. Keep [Textures](Textures) beside [Ember.fbx](Ember.fbx) and [Animations](Animations) so their relative image paths resolve. The individual FBXs each contain the full skinned character and one take.

[Turntable](Previews/Turntable.mp4) · [Idle](Previews/Idle.mp4) · [Walk](Previews/Walk.mp4) · [Jump](Previews/Jump.mp4) · [Wireframe](Previews/Wireframe.png)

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
| Jump_Start | 1–10 | Wind-up, compression, launch |
| Jump_Air | 1–30, loop | Stretched body, asymmetrical tucked feet and tip movement |
| Jump_Land | 1–15 | Impact, overshoot, settle to the first Idle pose |
| Jump_Full | 1–55 | Start, one Air cycle, Land |

Looping Actions have a closing key at N + 1 to interpolate back to the start. Play the first N frames in Blender. In an engine, wrap at the end time without holding the duplicate key. FBX importers can prefix take names with the rig or scene name.

**Walk speed is 0.41739 m/s at 1×.** Multiply the animation rate by desired speed divided by 0.41739. Each sole travels backward at the corresponding constant speed through its support phase. The in-place preview shows that backward motion. Root stays fixed in every Action. The jump video adds a 0.63 m parabolic rise and brief holds solely for presentation. Use the game controller for trajectory and ground contact.

## Art and texture

The original Ember PNG supplied the proportions and three sampled sRGB colors — apricot #ECA477, cream #EFE9DF and charcoal #1C1B1E. The sprite suggests a turning step. The rest model squares the eyes and feet to the viewer. Depth, the rounded heel and the receding crest are interpretations of that single view.

[Ember_Diffuse.png](Textures/Ember_Diffuse.png) is a 512 × 512 RGB atlas with 48 colors. Hand-authored curves and shading strokes are rasterized from the model surface at 4× resolution. An 80-ray per-vertex occlusion bake with 14 cm reach softens recesses. The fixed PS2 light contribution is folded into the diffuse image. A single sRGB image feeds Base Color with metallic 0, roughness 1 and specular level 0. No procedural nodes are required by the game. The mascot brief guided the small movable features, palette, matte surface and close orthographic portraits. The studio fill, rim, backdrop and ground shadow are preview-only.

## Validation

- Blender 5.2.2 LTS reopened the saved source. Six-angle clay and texture reviews, a sprite comparison and pose sheets covered all Actions. The hook taper, eye closure and ankle weighting were refined during review.
- The mesh diagnostic found no open or non-manifold edges, inconsistent winding, degenerate faces, loose vertices, unweighted vertices or z-fighting. Its sole failed attachment rule was Cinder, which is intentionally detached. Eye backs and ankle tops intentionally enter the body.
- The shared UV set occupies 66.16% of the tile. Triangle separation tests across all six meshes found zero positive-area overlaps, flipped UV triangles or collapsed triangles. Area-weighted median density was 293 px/m. The median stretch ratio was 1.06, the 95th percentile 1.19 and the maximum 1.45.
- At every keyed frame, including loop closure, triangle checks found no self-intersections between nonadjacent triangles or unexpected contacts between parts. No foot passed below ground. The largest planted sole drift after travel compensation was under 0.00001 mm per step between samples. All three loops matched their start vertices exactly at closure.
- Each of eight interchange files was independently loaded into a reset Blender scene at 30 fps. Checks covered the six meshes, triangle count, UV layer, 512 px texture, armature binding, bone hierarchy, take inventory and frame ranges. Per-frame nearest source vertex comparisons within each part measured at most 0.00072 mm of deviation for FBX and 0.00050 mm for GLB. The GLB importer creates a helper sphere for joint display. It is excluded from mesh counts.
- The four H.264 previews decoded at 900 × 900 and 30 fps. Idle and Turntable each contain 180 frames. Walk and Jump each contain 150. Still images are 1280 × 1280. Lightsteam Engine playback and material appearance remain untested.

## Rebuild

Run `Scripts\Rebuild.ps1` from PowerShell in a working copy. It regenerates the source, exports and previews and replaces those files. Use `-SkipPreviews` to build and validate only the asset. Blender 5.2 handles mesh generation, paint, skinning, animation, export and Cycles rendering. The preview assembly step uses host Python with NumPy, Pillow and imageio-ffmpeg. Temporary frames go to the EmberFrames folder under TEMP or EMBER_TEMP.

Set EMBER_REFERENCE to the path of the original PNG on another machine. The painter falls back to the sampled palette when the file is absent. Scripts/_lib contains the installed PS2 Graphics utilities. The original sprite and engine source are outside the build outputs.

