# Ember tasks

[Ember](Ember.md) edits the project through the same operations as you. It needs a model with tool calling and [access to the windows](Ember-Permissions.md#window-permissions) involved.

## Multi-step tasks

Ask for a result with several parts, such as a player controller with jumping, tested in Play. Ember writes a checklist, works through it and reports at the end. Click the header above the composer to fold the list. Point at an item to see its evidence or what blocks it.

- **Stop** pauses and **Resume** continues. **Cancel task** ends the task and keeps the finished changes.
- After you reopen the project, a task waits until you resume it or write a new instruction. Old approvals do not carry over.
- **Requests per run** under **Configuration > Ember > General** limits a run to 100 requests at first. 0 means no limit. At the limit, **Resume** allows the same number again.
- **Automatic corrections** lets Ember fix a rejected or failed plan by itself. The default is 3 and 0 turns it off. If the corrections run out, Ember asks for one new plan and then stops.
- When a step fails, Ember keeps a reminder of the work that was skipped. It checks the current state and permissions before submitting a replacement plan. It never automatically runs the old queue.
- You can ask a status question during a task. After answering, Ember returns to the checklist. If it needs your input, it can pause to ask.

Ember checks the plan before it runs the first step. If validation fails, none of that reply's
actions run. Earlier completed work stays in place. During automatic correction, Ember can
keep the previous error in view when fixing one mistake reveals another.

## Working alongside Ember

You can keep editing. Ember works on the same scene but has its own selection, camera and Console filters. It waits while you edit the same thing. When Ember saves a scene or script, your unsaved changes in it can be saved too.

- “Check the Console” leaves your layout alone. “Open Console” and “Open Player.cs” change it.
- When you switch scenes, **Working in** names the scene of the task. Choosing **Discard** cancels what was pending in that scene. A request for the new scene waits its turn. **Return queued message to draft** takes it back.
- Ember does not edit the scene while you use Play or edit a prefab.
- Ember can search the Hierarchy by part of a name, exact folder path or component type and page through large results. For example, ask it to find the mesh nodes in an **Opening** folder.
- Ember loads trusted project instructions from the project root and tells the model when **AGENTS.md** is empty. The Library searches assets separately.

## Scripts

Ember can write scripts without running them in your editor. **Compile and load scripts into the editor** makes new classes available for objects. It compiles all scripts, including yours, and can run code from them.

**Automatically compile Ember script changes** under **Configuration > Ember > General** checks every script that Ember saves, in a separate process. It is off at first and does not load anything into the editor.

## Gameplay checks

Turn on **Auto-testing** under **Configuration > Ember > General** to let Ember play your game in the background. It is off at first. Active tasks keep the setting they started with.

Try “Hold D for 30 frames and check that Player moves at least one metre to the right.” Ember runs a copy of the scene in an isolated process, presses the keys and measures the result. Expand **Game checks** to compare the expected and actual values.

| Result | Meaning |
| --- | --- |
| **Passed** | Every value matched and no script reported an error |
| **Failed** | A value missed its target or a script failed. Ember can fix the problem and try again. |
| **Unverified** | The check could not run, for example because the scene changed. This proves nothing. |

A command can measure up to 12 conditions over 1 to 600 frames: whether an object exists or is active, its position and how far it moved. Movement compares the start and the end, so check a jump in midair.

Background Play runs the current scene through the same game loop and renderer as Play. Ember can inspect the completed Game frame, including objects created by scripts, material changes, camera feeds and UI. Asking for another screenshot leaves the game on the same frame.

The isolated session uses fixed steps of 1/60 second, silent audio and assets Ember can read. Use editor Play to check scene switches and audio output.

### Watch gameplay tests

Open **Panels > Ember Gameplay** or choose **Watch Gameplay** in a mini-Ember's activity panel. The window is spectator-only. Double-click a preview or choose **Maximize** to watch one test. Double-click again or choose **Grid** to see all tests.

The timer shows simulated game time. The FPS counter measures frames displayed in the preview. Tests run in batches, so the picture holds still while Ember is **Waiting** for another command or the game is **Paused**.

The preview defaults to **15 FPS** and **720p**. Lower the frame rate to reduce how often the engine reads back Game pixels. The resolution limit reduces the size of the image transferred to the editor. Each image fits its tile without changing the game's resolution or simulation steps. **Unlimited** removes the preview frame rate limit. **Native** removes the height limit.

Hidden previews stop receiving frames. If you watch a test, its last visible frame stays available. A test that ran entirely out of sight shows its result without a picture. **Completed** means the session finished. Check **Game checks** for verification details. **Failed** and **Unverified** indicate problems even when the game ran.

**Auto-open on testing** is off by default. Turn it on to open this panel without taking focus. Close it to prevent automatic reopening for the rest of the task. Use **Dismiss** to remove a finished test. A new test replaces that Ember's previous one, and a new task clears the grid.

## Shaders, materials and lights

For example: “Make a blue glass material for the selected mesh, set its alpha to 0.4, turn off depth writes and add a warm spot light.”

Ember reads shader properties before editing a material and uses the [Shaders](../Assets/Shaders.md) page as a reference when writing shaders. Editing a shared material affects every object that uses it.

To change one object, ask Ember to “Make the door's material unique and paint it blue.”
Ember can copy the material, apply the edit to the copy and assign it to that door.
The [copy](../Assets/Materials.md) appears beside the original, or in Assets for a
read-only package material. To change one object during Play, ask for a script that
uses [MeshRenderer.Material](../API/MeshRenderer.md#material).

## Repeated scene edits

Describe a layout in one message, such as “Place 100 boxes in a 10 by 10 grid centered at the origin.” Ember sends one small program, called a procedure, and the editor runs it locally. This is faster and cheaper than one request per object.

- A procedure can create, place, duplicate, move, rename and group objects, add components, assign meshes and materials, and set cameras and lights.
- It cannot delete, write files, change shaders or scripts, or use Play.
- The limits are 4,096 commands and 4,096 new objects. If a command fails, the scene returns to how it was before the procedure.
- Each loop iteration starts with its own copy of the outer variables. An `if` block shares the current scope. Use `let` to define or update a variable and `set` to update an existing variable. A misspelled name in `set` stops the procedure before it runs.
- The result flags nodes placed at the same local position under the same parent. Intentional overlaps are allowed.

## MathGeoLib in procedures

This section describes the expressions inside a procedure. Ember writes them for you.

Each function is one key with a list of operands. Names ignore case. Angles are in radians except for `FromEulerDegrees`, `ToEulerDegrees` and `transform.rotation`, which use degrees. Constants are `{"Pi":[]}`, `{"Tau":[]}` and `{"E":[]}`.

To aim a Game camera, set its local `transform.rotation` to `[pitch,yaw,roll]` in degrees. The camera faces +Z, with +X right and +Y up, and applies roll, pitch, then yaw. Positive pitch looks down. For example, an unparented camera at `[0,5,-5]` with rotation `[45,0,0]` looks at the origin. `FromEulerDegrees` and `ToEulerDegrees` use this same convention.

This procedure moves 100 existing cubes, `Cube_0` to `Cube_99`, into a ring with a radius of 32.

```json
{
  "steps": [
    {"for":"i","count":100,"steps":[
      {"let":"angle","value":{"*":[{"Tau":[]},{"/":["$i",100]}]}},
      {"let":"point","value":[{"*":[32,{"Cos":["$angle"]}]},0,{"*":[32,{"Sin":["$angle"]}]}]},
      {"action":"transform","args":{"node":{"concat":["Cube_","$i"]},"position":"$point"}}
    ]}
  ]
}
```

| Kind | Functions |
| --- | --- |
| Arithmetic | `+`, `-`, `*`, `/`, `%`, comparisons, `Mod`, `ModPos`, `Min`, `Max`, `Abs`, `Sign`, `SignOrZero`, `Floor`, `Ceil`, `Round`, `Frac` |
| Powers | `Sqrt`, `Pow`, `Exp`, `Log(base,x)`, `Ln`, `Log2`, `Log10` |
| Angles | `Sin`, `Cos`, `Tan`, `Asin`, `Acos`, `Atan`, `Atan2(y,x)`, `Sinh`, `Cosh`, `Tanh`, `SinCos(angle)`, `DegToRad`, `RadToDeg` |
| Blending | `Lerp(a,b,t)`, `InvLerp(a,b,x)`, `Step(edge,x)`, `SmoothStep(low,high,x)`, `Clamp(x,low,high)`, `Clamp01(x)` |
| Numeric arrays | `At(array,index)` |
| Vectors `[x,y,z]` | `Length`, `LengthSq`, `Normalize`, `Dot`, `Cross`, `Distance`, `DistanceSq`, `AngleBetween`, `ProjectTo`, `Reflect` |
| Quaternions `[x,y,z,w]` | `FromEulerDegrees(vector)`, `RotateAxisAngle(axis,angle)`, `RotateFromTo(a,b)`, `Rotate(q,v)`, `QuatMul(a,b)`, `QuatInverse(q)`, `Slerp(a,b,t)`, `ToEulerDegrees(q)` |
| Transforms, 12 numbers by rows | `FromTRS(position,quaternion,scale)`, `MatMul(a,b)`, `Inverse(m)`, `TransformPos(m,v)`, `TransformDir(m,v)` |

`At` and array variables accept flat arrays of 2, 3, 4 or 12 finite numbers. The index must be
an integer from 0 to the array length minus one. For three lanes, `{"At":[[-4,0,4],"$i"]}`
works for `i` from 0 to 2. To repeat the lanes, use `{"At":[[-4,0,4],{"%":["$i",3]}]}`.
For strings, nested lists or other lengths, use `if` and `set` or separate commands.

An invalid expression stops the plan before it changes anything. For an out-of-range index,
Ember gets the failing step, loop iteration, index and allowed range.

## Skills and references

A skill is a set of instructions for a kind of work. Type `$` or `@` before a skill name in the chat, or choose it from the suggestions. Two are included: `$grilling` interviews you about a design, and `$karpathy-guidelines` asks for small, focused code changes.

In **Manual** mode a skill only works when you mention it with `$` or `@`. In **Automatic** mode the model can also load it when it judges it useful, even without a mention. Set the mode and import your own under [Configuration](Configuration.md#skills). If you disable or remove a skill while a task uses it, the task pauses.

## Project conventions and scene folders

Ember follows, in this order: your message, the [AGENTS.md](Project-Settings.md#ember) of the project, the patterns it finds in the project and the defaults of Lightsteam. Put rules that it cannot guess from examples into AGENTS.md.

- New objects go into [folders](Hierarchy.md#folders-and-order) of the Hierarchy. Existing ones stay where they are unless you ask.
- “Empty object” creates an **Empty Node** without a position. Ask for a position or a pivot to get a **Spatial Node**.
- Ember cannot change locked objects. Unlock them first.

## Tool discovery

Ember has many commands. To keep requests small, the model first sees a short list of groups, such as **scene**, **code** and **play**, and then gets the commands of the groups it chooses. Each choice uses one request. **Compact** and **Detailed** show the chosen groups. A choice grants no permissions.

Ember also adds matching pages of this manual and C# signatures to a request by itself. This lookup is local and needs no extra request.

## Delegating work

Ember can start [sub-agents](Ember-Team.md) while continuing its own work. Developers
make project edits, researchers inspect information and reviewers can run authorized checks.
Workers can publish milestones, coordinate directly and ask Ember to transfer a shared file
or component. Ember collects their results before it finishes.

Start your request with `/delegate` to ask for a team or `/solo` to keep it with Ember.
The default is three simultaneous workers. Change the limit under
**Configuration > Ember > Sub-agents**. See [Team commands](Ember-Team.md#team-commands).

[Ember](Ember.md) · [Ember permissions and privacy](Ember-Permissions.md) · [History](History.md#ember-tasks)

## Checking sound and music

The `audio` command reads settings when you omit `properties`. Use the returned names when
editing. For example, `{"playOnAwake":false}` in `properties` disables automatic playback on
an AudioSource or MusicPlayer. If a node has several sources, pass the desired `instanceId`
as `instance`. Both `instanceId` and `shape` are read-only.

Ember can assign imported clips to components, create playlists and edit project mixer settings with the corresponding permissions. Background Play runs the audio system with silent output. Use `audioPlaying`, `audioPlayCount`, `audioTime` or `audioVolume` with a node ID. `musicPlaying` checks the session player. A passing check confirms playback logic. Listen in editor Play to judge the mix, clipping and spatial placement.
