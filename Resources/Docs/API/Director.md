# Director

This component plays a [Timeline](../Editor/Timeline.md). Get it with
`gameObject.GetComponent<Director>()`. Call `Play()` to start or resume, `Pause()`
to hold or `Stop()` to rewind. Read `IsPlaying` to check playback. Assign `Time`
in seconds to sample a position without replaying one-shot sounds.
