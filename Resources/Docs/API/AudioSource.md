# AudioSource

**Namespace**  `Lightsteam`
**Inherits**  [Component](Component.md)

Attach one or more sources to an object. Use `gameObject.GetComponents<AudioSource>()` to access all of them. A new source plays 2D sound through SFX. Set `SpatialBlend` to 1 for 3D sound.

```csharp
using Lightsteam;

public sealed class Generator : Behaviour
{
	public AudioClip hum;
	public AudioClip impact;

	public override void Start()
	{
		var source = gameObject.AddComponent<AudioSource>();
		source.Clip = hum;
		source.Loop = true;
		source.SpatialBlend = 1;
		source.Output = "Ambience";
		source.Play();
		source.PlayOneShot(impact, .6f);
	}
}
```

## Play

`Play()` starts or restarts `Clip`. `PlayOnAwake` starts the assigned clip when the source becomes active. `Loop` uses the clip's loop region. `Time` reads or seeks in seconds. `IsPlaying` and `IsPaused` describe the main voice.

## PlayOneShot

`PlayOneShot(AudioClip clip, float volume = 1)` layers an attached sound without replacing the main voice. Disabling or destroying the source stops its sounds. For independent playback use [Audio](Audio.md).

## Pause

`Pause()` freezes the source and its one-shots. `Resume()` continues them. `Stop()` ends them. See [world time modes](../Editor/Audio-Mixer.md#position-and-time).

## Properties

| Member | Meaning |
| --- | --- |
| Output | Mixer group ID. Use `AudioMixer.Group(name).Id` for custom groups. |
| Mute, Volume, Pitch, Pan | Silence, linear gain, speed multiplier and stereo balance from -1 to 1 |
| Priority | 0 is most important, 255 least. Default 128. |
| TimeMode | `AudioTimeMode.Default`, `World`, `Game` or `PauseOnly` |
| MinDistance, MaxDistance | Attenuation limits in metres |
| Rolloff, Curve | `AudioRolloff.Linear`, `Logarithmic` or `Custom` with ordered pairs of normalized distance and gain |
| InnerAngle, OuterAngle, OuterGain | Cone angles in degrees and gain outside the cone |
| Spread, Doppler | Panning width in degrees and Doppler strength |
| Effects | Ordered [AudioEffect](AudioMixer.md#audioeffect) array |

## Events

`OnPlay`, `OnPause`, `OnResume`, `OnStop`, `OnFinished` and `OnLoop` are main-thread actions. Use `OnFinished` for natural completion and `OnStop` for interrupted playback. The Inspector can call a public parameterless method on the same object.

## AudioListener

An enabled listener supplies the position and orientation for 3D sounds. `OverrideCamera` prioritizes this listener over the game camera. See [listener selection](../Editor/Audio-Mixer.md#position-and-time).
