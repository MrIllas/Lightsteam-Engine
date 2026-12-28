# Audio Mixer

Open **View > Development > Audio Mixer** to balance sound effects, music, menus, ambience and voices. Each strip sends its output to another strip. Master sends the stereo mix to the playback device.

## Play your first sound

1. Drop a WAV, MP3, FLAC or Ogg Vorbis file into the Library. Select it to see the waveform. Click the waveform to seek, then use **Play** to audition the clip.
2. Drag the clip onto a Hierarchy node to add an AudioSource. A drop in the Scene creates a spatial source. You can also use **New > Audio > Audio Source** in the Hierarchy or **Add Component > Audio** in the Inspector.
3. Enable **Play On Awake**. Turn on **Loop** for a continuous sound. Choose **SFX** for an effect or **Ambience** for a background loop.
4. Enter Play. Move the object or listener and watch the stereo meters. While editing, enable **Audio** in the Scene toolbar to listen from the Scene camera instead. This preview starts off and ends when you enter Play.

## Clips and loops

The Inspector stores import options in the clip's `.meta` file. The original recording stays intact. For an intro that plays once, set the cursor to the end of the intro, press **Start at cursor**, then mark the loop end with **End at cursor**. Use **Clear loop region** to loop the full clip. Select **Force mono** when a stereo recording should behave like a single point source.

| Loading mode | When to use it |
| --- | --- |
| Automatic | Short effects decode to memory. Music, clips over 10 seconds and clips estimated above 4 MiB stream. |
| Decompress on Load | Repeated effects where decoding once saves mixing work |
| Compressed in Memory | Keep encoded data in memory and decode during playback |
| Streaming | Long recordings, including music in exported packages |

A build collects clips referenced by scenes, scripts' serialized asset fields, UI and playlists. Include assets explicitly in the build when a script only looks them up by ID. The player can stream directly from Game_Data or Resources.pak.

## Position and time

**Spatial blend** ranges from 0 for stereo playback to 1 for full 3D positioning. Minimum distance sets the full-volume radius. Maximum distance sets the outer limit. Select linear, logarithmic or custom rolloff. Double-click the curve to add a point, drag to move it and right-click to remove it. Select the source in Scene to adjust the distance handles. Cone angles and outer volume control sound behind the emitter. Spread reduces directional panning. Doppler responds to relative movement.

Camera nodes start with an Audio Listener. Only one listener determines the mix. An enabled **Override camera listener** wins, followed by a listener on a non-camera node and the active game camera. With no main camera the first eligible Always camera can listen. Render-texture cameras stay out of automatic selection. Older scenes can use the main camera's pose without adding a component. Disable its listener to silence that camera's spatial sound.

| Time mode | During WorldTime pause | During slow motion and acceleration |
| --- | --- | --- |
| World, default for SFX and Ambience | Pauses | Follows world speed and pitch |
| PauseOnly, default for Voice | Pauses | Keeps normal pitch |
| Game, default for Music and UI | Continues | Keeps normal pitch |

Editor Pause freezes every group. Tick advances one fixed step silently. Stop clears playback. **Mute on focus loss** silences output while time continues.

## Music and playlists

Create a Music Player and assign a clip or playlist. **Persist across scenes** lets the same track continue through a scene change. A different track crossfades. The default is two seconds. Set fade to zero for a cut or -1 to inherit the project setting.

Use **New > Audio > Playlist** in the Library. Add clips, reorder tracks and adjust their level and transition length. Choose **None** to finish after the final track, **Track** to loop a single track or **Playlist** to repeat the order. Shuffle selects an order when playback starts. See [Music](../API/Music.md) for programmatic control.

## Groups and snapshots

Select a strip and use **+ Group** to create a child. Choose an output or drag a strip's name onto its destination. Group IDs survive renames. Adjust the fader in decibels, use **M** to mute and **S** to solo. If **CLIP** lights up, lower the source or group gain. Effects process from top to bottom. Try Low Pass, High Pass, Echo, Reverb, Distortion or Compressor. Use bypass to compare the sound.

Save a named snapshot to recall the current levels, mute, solo and effects. During Play choose the duration and easing, then press **Transition**. Matching effect parameters blend over time. Switches and different stacks change at the end. Use **Keep on Stop** to retain live mixer edits in the project. Player volume preferences are separate from snapshots.

## Menu sounds

On a selectable control choose a clip for hover, selection, click, submit or value changes. Theme and style rules use `sound-hover`, `sound-select`, `sound-click`, `sound-submit` and `sound-change` with clip IDs. Local overrides take priority. Select None to silence an inherited cue. Submit uses the click cue when no submit clip is set. Use the UI mixer group to control these cues together.

## Performance and troubleshooting

**Project Settings > Audio** starts at 48 kHz stereo with a 512-frame buffer, 128 active voices and 512 virtual voices. Lower priority numbers are more important. Distant or quiet voices can advance virtually. At the total limit the lowest ranked sounds stop. Try increasing the buffer if the mixer misses deadlines.

**Configuration > Audio** shows the device, mixing time and fraction of the callback budget, missed deadlines, voices, streams, cached memory estimate and current music. If the device is unavailable, the timeline continues silently and the engine retries while voices are active. For a silent source check its clip, active state, distance, listener, time mode, output and parent group mutes.
