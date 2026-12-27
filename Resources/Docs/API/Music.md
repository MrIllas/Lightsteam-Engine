# Music

**Namespace**  `Lightsteam`

One static music player per Play session. Assign an [AudioClip](Audio.md#audioclip) or [AudioPlaylist](Audio.md#audioplaylist) field before starting Play.

## Play

`Music.Play(AudioClip clip, bool loop = true, bool persistent = true, bool restart = false, float fade = -1)` starts a track. The playlist overload takes `AudioPlaylist playlist` followed by `persistent`, `restart` and `fade`. The playlist controls repeat and shuffle.

When another scene requests the same music, playback continues at its current position. Use `restart: true` to start over. Set `persistent: false` to end playback on scene exit. Transition lengths are in seconds. A negative fade inherits the track or project setting.

```csharp
using Lightsteam;

public sealed class LevelScore : Behaviour
{
	public AudioPlaylist exploration;
	public AudioClip battle;

	public override void Start()
	{
		Music.Play(exploration);
	}

	public void BeginBattle()
	{
		Music.CrossFade(battle, 1.5f);
	}
}
```

## CrossFade

`Music.CrossFade(AudioClip clip, float seconds = 2)` switches tracks with overlapping gain ramps.

## Next

`Music.Next(float fade = -1)` and `Music.Previous(float fade = -1)` follow the current play order. `Music.Track` gives the zero-based playlist index or -1 when stopped.

## Time

Read or assign `Music.Time` to get or seek the current playback position in seconds. `Length` is the duration, `Current` is the playing clip, and `IsPlaying` and `IsPaused` report transport state.

## Pause

`Music.Pause()` freezes playback. `Music.Resume()` continues. Music normally keeps playing when WorldTime pauses.

## Stop

`Music.Stop(float fade = 0)` stops immediately or fades out over the requested duration.

## Events

Subscribe to `OnPlay`, `OnPause`, `OnResume`, `OnStop`, `OnFinished`, `OnLoop`, `OnTrackChanged` and `OnPlaylistFinished`. Remove subscriptions when you no longer need them.

## MusicPlayer

A scene component controlling the same session player. Set `Clip` or `Playlist`, `PlayOnAwake`, `Persistent`, `Loop`, `Volume` and `Fade`. Call `Play(bool restart = false)` or `Stop(float fade = 0)`. For setup see [Music and playlists](../Editor/Audio-Mixer.md#music-and-playlists).
