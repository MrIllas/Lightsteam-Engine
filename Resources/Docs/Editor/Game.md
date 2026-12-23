# Game

**View > Scene & Game > Game** previews the main game camera. An object visible in Scene can be outside the camera frustum. Check the camera selection under **Configuration > Game**, its orientation and clipping planes.

## Playback controls

| Control | Effect |
| --- | --- |
| Play | Validate the scripts and run a working copy of the scene. |
| Pause | Suspend simulation while retaining runtime objects. |
| Tick | Advance one fixed step and one Update and LateUpdate while paused. |
| Resume | Continue with the same runtime assembly. |
| Stop | Restore the authored scene and selection. |

Click inside Game to give [Input](../API/Input.md) keyboard and pointer focus. Holding a key in the Code Editor will not move a character. A focused game keeps F1. **Shift+Space** is reserved for maximizing panels in the editor, so test that combination in an exported game.

`Input.MousePosition` starts at the top left of the camera image. [Screen](../API/Screen.md) reports the full image dimensions even when the panel clips the image. Press Escape to release a [locked or confined cursor](../API/Cursor.md). Pause and focus loss temporarily release it. Stop restores normal editor control.

Override [OnDrawGameGizmos](../API/Behaviour.md#ondrawgamegizmos) to add [drawings and controls](../Scripting/Gizmos.md) to Game and exported builds. A handle consumes the left mouse button through release. Pause freezes the last drawing. A hidden Game tab skips the callback.

## Runtime edits

Stop removes changes made to runtime objects and restores any script change to VSync. [Application.Quit](../API/Application.md#quit) requests Stop in the editor. Fullscreen and resolution changes apply only to an exported game. Save source edits separately and restart Play after a recompile. Files written by scripts outside the scene remain on disk.

[Camera](../API/Camera.md) · [Time](../API/Time.md) · [Script execution](../Scripting/Behaviours.md)
