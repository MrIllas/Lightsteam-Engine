# Audio

**Namespace**  `Lightsteam`

Static playback and player preferences. Assign [AudioClip](#audioclip) fields in the Inspector.

## PlayOneShot

`Audio.PlayOneShot(AudioClip clip, float volume = 1, string output = "SFX")` plays a 2D clip independently. Multiple calls overlap.

## PlayAtPoint

`Audio.PlayAtPoint(AudioClip clip, Vector3 position, float volume = 1)` plays at a fixed world position. It can finish after the object that triggered it is destroyed. For an effect that moves with an object use [AudioSource](AudioSource.md).

## AudioClip

A resource imported from WAV, Ogg Vorbis, MP3 or FLAC. Use `AudioClip.Find(id)` with the asset ID. The [Inspector](../Editor/Audio-Mixer.md#clips-and-loops) controls loading and loop points.

## AudioPlaylist

A `.playlist` resource. Use `AudioPlaylist.Find(id)` or assign a field in the Inspector. Pass the asset to [Music.Play](Music.md#play).

## SavePreferences

`Audio.SavePreferences()` writes player volume multipliers for this game to the current user's preference directory. Use [AudioMixer.SetVolume](AudioMixer.md#setvolume) when a player adjusts a slider.

## LoadPreferences

`Audio.LoadPreferences()` restores saved levels. Call it when your game starts. New groups default to full volume.

## ResetPreferences

`Audio.ResetPreferences()` clears the saved and current multipliers. Preview and isolated simulation leave player preferences untouched.
