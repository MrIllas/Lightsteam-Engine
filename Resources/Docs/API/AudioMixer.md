# AudioMixer

**Namespace**  `Lightsteam`

Controls the current mix. Author groups and snapshots in the [Audio Mixer](../Editor/Audio-Mixer.md).

## Group

`AudioMixer.Group(string name)` resolves a group ID or display name and returns an AudioMixerGroup. Built-in IDs are `Master`, `Music`, `SFX`, `UI`, `Ambience` and `Voice`. An unknown group or snapshot raises an error.

## AudioMixerGroup

Read `Name` and `Id`. Assign `Mute`, `Solo`, `Gain` or `Effects` to change this session's mix. `Volume` is the player multiplier applied to that gain. Use `Id` for a source's `Output` so renaming the group preserves routing.

## SetVolume

`AudioMixer.SetVolume(string name, float volume)` clamps the multiplier to 0 through 1. Query it with `AudioMixer.GetVolume(string name)`. Save preferences after the player confirms settings.

```csharp
AudioMixer.SetVolume("Music", .7f);
Audio.SavePreferences();
```

## TransitionTo

`AudioMixer.TransitionTo(string name, float seconds = 0, AudioEasing easing = AudioEasing.Smooth)` blends the current mix into a saved snapshot, retaining player multipliers. Easing choices are Linear, Smooth, EaseIn and EaseOut.

```csharp
AudioMixer.TransitionTo("Underwater", .35f, AudioEasing.EaseOut);
```

## AudioEffect

An ordered array of effects can be assigned to an AudioSource or group. Set `Type`, `Bypass` and the wet fraction `Mix`. Low Pass and High Pass use `Frequency` in Hz. Echo and Reverb use `Delay` in seconds and `Feedback`. Distortion uses `Drive`. Compressor uses `Threshold` and `Ratio`. Assign the array back after editing it.

```csharp
var group = AudioMixer.Group("Ambience");
group.Effects = new[] { new AudioEffect { Type = "Low Pass", Frequency = 800, Mix = .8f } };
```
