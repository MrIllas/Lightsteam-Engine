using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

public sealed class AudioClip : Resource
{
	internal AudioClip(string id) : base(id) { }
	public static new AudioClip Find(string id) => string.IsNullOrEmpty(id) ? null : Resource.Find(id) as AudioClip;
}

public sealed class AudioPlaylist : Resource
{
	internal AudioPlaylist(string id) : base(id) { }
	public static new AudioPlaylist Find(string id) => string.IsNullOrEmpty(id) ? null : Resource.Find(id) as AudioPlaylist;
}

public enum AudioTimeMode { Default, World, Game, PauseOnly }
public enum AudioRolloff { Logarithmic, Linear, Custom }
public enum AudioEasing { Linear, Smooth, EaseIn, EaseOut }

public sealed class AudioEffect
{
	[JsonPropertyName("type")] public string Type { get; set; } = "Low Pass";
	[JsonPropertyName("bypass")] public bool Bypass { get; set; }
	[JsonPropertyName("mix")] public float Mix { get; set; } = 1;
	[JsonPropertyName("frequency")] public float Frequency { get; set; } = 1000;
	[JsonPropertyName("delay")] public float Delay { get; set; } = .25f;
	[JsonPropertyName("feedback")] public float Feedback { get; set; } = .4f;
	[JsonPropertyName("drive")] public float Drive { get; set; } = 2;
	[JsonPropertyName("threshold")] public float Threshold { get; set; } = .5f;
	[JsonPropertyName("ratio")] public float Ratio { get; set; } = 4;
}

[Usage("Attach one or more sources to an object. Assign Clip before Play or pass a clip to PlayOneShot.")]
public sealed class AudioSource : Component
{
	public override bool enabled
	{
		get => Entries.IsEnabled(this);
		set => Entries.Set(this, "enabled", value);
	}
	public AudioClip Clip
	{
		get => AudioClip.Find(Entries.Get<string>(this, "clip"));
		set => Entries.Set(this, "clip", value?.Id ?? "");
	}
	public AudioTimeMode TimeMode
	{
		get => Enum.Parse<AudioTimeMode>(Entries.Get<string>(this, "timeMode"));
		set => Entries.Set(this, "timeMode", value.ToString());
	}
	public AudioRolloff Rolloff
	{
		get => Enum.Parse<AudioRolloff>(Entries.Get<string>(this, "rolloff"));
		set => Entries.Set(this, "rolloff", value.ToString());
	}
	public string Output
	{
		get => Entries.Get<string>(this, "output");
		set => Entries.Set(this, "output", value);
	}
	public bool PlayOnAwake
	{
		get => Entries.Get<bool>(this, "playOnAwake");
		set => Entries.Set(this, "playOnAwake", value);
	}
	public bool Loop
	{
		get => Entries.Get<bool>(this, "loop");
		set => Entries.Set(this, "loop", value);
	}
	public bool Mute
	{
		get => Entries.Get<bool>(this, "mute");
		set => Entries.Set(this, "mute", value);
	}
	public int Priority
	{
		get => Entries.Get<int>(this, "priority");
		set => Entries.Set(this, "priority", value);
	}
	public float Volume
	{
		get => Entries.Get<float>(this, "volume");
		set => Entries.Set(this, "volume", value);
	}
	public float Pitch
	{
		get => Entries.Get<float>(this, "pitch");
		set => Entries.Set(this, "pitch", value);
	}
	public float Pan
	{
		get => Entries.Get<float>(this, "pan");
		set => Entries.Set(this, "pan", value);
	}
	public float SpatialBlend
	{
		get => Entries.Get<float>(this, "spatialBlend");
		set => Entries.Set(this, "spatialBlend", value);
	}
	public float Doppler
	{
		get => Entries.Get<float>(this, "doppler");
		set => Entries.Set(this, "doppler", value);
	}
	public float Spread
	{
		get => Entries.Get<float>(this, "spread");
		set => Entries.Set(this, "spread", value);
	}
	public float MinDistance
	{
		get => Entries.Get<float>(this, "minDistance");
		set => Entries.Set(this, "minDistance", value);
	}
	public float MaxDistance
	{
		get => Entries.Get<float>(this, "maxDistance");
		set => Entries.Set(this, "maxDistance", value);
	}
	public float InnerAngle
	{
		get => Entries.Get<float>(this, "innerAngle");
		set => Entries.Set(this, "innerAngle", value);
	}
	public float OuterAngle
	{
		get => Entries.Get<float>(this, "outerAngle");
		set => Entries.Set(this, "outerAngle", value);
	}
	public float OuterGain
	{
		get => Entries.Get<float>(this, "outerGain");
		set => Entries.Set(this, "outerGain", value);
	}
	public AudioEffect[] Effects
	{
		get => Entries.Get<AudioEffect[]>(this, "effects");
		set => Entries.Set(this, "effects", value);
	}
	public float[][] Curve
	{
		get => Entries.Get<float[][]>(this, "curve");
		set => Entries.Set(this, "curve", value);
	}

	JsonNode Run(string action, JsonObject args = null)
	{
		args ??= [];
		args["id"] = token;
		return Call("audio", gameObject.Id, action, args);
	}

	public bool IsPlaying => (bool)Run("state")["playing"];
	public bool IsPaused => (bool)Run("state")["paused"];
	public double Time
	{
		get => Run("state")["time"].Deserialize<double>();
		set => Run("seek", new JsonObject { ["seconds"] = value });
	}
	public void Play() => Run("play");
	public void PlayOneShot(AudioClip clip, float volume = 1) =>
		Run("shot", new JsonObject { ["clip"] = clip.Id, ["volume"] = volume });
	public void Pause() => Run("pause");
	public void Resume() => Run("resume");
	public void Stop() => Run("stop");
	public event Action OnPlay
	{
		add => UI.Events.Change(token, nameof(OnPlay), value, true);
		remove => UI.Events.Change(token, nameof(OnPlay), value, false);
	}
	public event Action OnPause
	{
		add => UI.Events.Change(token, nameof(OnPause), value, true);
		remove => UI.Events.Change(token, nameof(OnPause), value, false);
	}
	public event Action OnResume
	{
		add => UI.Events.Change(token, nameof(OnResume), value, true);
		remove => UI.Events.Change(token, nameof(OnResume), value, false);
	}
	public event Action OnStop
	{
		add => UI.Events.Change(token, nameof(OnStop), value, true);
		remove => UI.Events.Change(token, nameof(OnStop), value, false);
	}
	public event Action OnFinished
	{
		add => UI.Events.Change(token, nameof(OnFinished), value, true);
		remove => UI.Events.Change(token, nameof(OnFinished), value, false);
	}
	public event Action OnLoop
	{
		add => UI.Events.Change(token, nameof(OnLoop), value, true);
		remove => UI.Events.Change(token, nameof(OnLoop), value, false);
	}
}

public sealed class AudioListener : Component
{
	public bool OverrideCamera
	{
		get => (bool)Audio.Settings(this, true)["overrideCamera"];
		set => Audio.Settings(this, true, new JsonObject { ["overrideCamera"] = value });
	}
}

public sealed class MusicPlayer : Component
{
	T Get<T>(string name) => Audio.Settings(this, false)[name].Deserialize<T>();
	void Set<T>(string name, T value) => Audio.Settings(this, false, new JsonObject { [name] = JsonSerializer.SerializeToNode(value) });
	public AudioClip Clip
	{
		get => AudioClip.Find(Get<string>("clip"));
		set => Audio.Settings(this, false, new JsonObject { ["clip"] = value?.Id ?? "", ["playlist"] = "" });
	}
	public AudioPlaylist Playlist
	{
		get => AudioPlaylist.Find(Get<string>("playlist"));
		set => Audio.Settings(this, false, new JsonObject { ["playlist"] = value?.Id ?? "", ["clip"] = "" });
	}
	public bool PlayOnAwake
	{
		get => Get<bool>("playOnAwake");
		set => Set("playOnAwake", value);
	}
	public bool Persistent
	{
		get => Get<bool>("persistent");
		set => Set("persistent", value);
	}
	public bool Loop
	{
		get => Get<bool>("loop");
		set => Set("loop", value);
	}
	public float Volume
	{
		get => Get<float>("volume");
		set => Set("volume", value);
	}
	public float Fade
	{
		get => Get<float>("fade");
		set => Set("fade", value);
	}
	public void Play(bool restart = false) => Call("audio", gameObject.Id, "playPlayer",
		new JsonObject { ["restart"] = restart });
	public void Stop(float fade = 0) => Music.Stop(fade);
}

[Usage("Static audio controls. PlayAtPoint continues after the object that started it is destroyed.")]
public static class Audio
{
	internal static JsonNode Settings(Component part, bool listener, JsonObject patch = null)
	{
		JsonObject args = new() { ["token"] = part.token, ["listener"] = listener };
		if (patch != null) args["patch"] = patch;
		return Call("audio", part.gameObject.Id, "settings", args);
	}
	internal static JsonNode Run(string action, object args = null) =>
		Call("audio", "", action, args == null ? new JsonObject() : JsonSerializer.SerializeToNode(args));
	internal static void Dispatch()
	{
		if (Call("audio", "", "events") is not JsonArray events) return;
		foreach (var item in events)
		{
			var bindings = new JsonArray();
			if (item["binding"] is JsonObject binding && binding.ContainsKey("method"))
			{
				var copy = binding.DeepClone();
				copy["event"] = (string)item["event"];
				bindings.Add(copy);
			}
			var route = new JsonObject { ["id"] = (string)item["owner"], ["token"] = (string)item["id"], ["bindings"] = bindings };
			UI.Events.Deliver(new JsonObject { ["event"] = (string)item["event"], ["source"] = (string)item["owner"],
				["route"] = new JsonArray(route), ["action"] = false });
		}
	}
	public static void PlayAtPoint(AudioClip clip, Vector3 position, float volume = 1) =>
		Run("point", new { clip = clip.Id, position, volume, spatialBlend = 1 });
	public static void PlayOneShot(AudioClip clip, float volume = 1, string output = "SFX") =>
		Run("point", new { clip = clip.Id, output, volume });
	public static void SavePreferences() => Run("preference", new { action = "save" });
	public static void LoadPreferences() => Run("preference", new { action = "load" });
	public static void ResetPreferences() => Run("preference", new { action = "reset" });
}

[Usage("Static session music player. Persistent music survives scene changes. Fades and seeks use seconds.")]
public static class Music
{
	public static AudioClip Current => AudioClip.Find((string)Audio.Run("state")["clip"]);
	public static bool IsPlaying => (bool)Audio.Run("state")["playing"];
	public static bool IsPaused => (bool)Audio.Run("state")["paused"];
	public static int Track => (int)Audio.Run("state")["track"];
	public static double Length => Audio.Run("state")["length"].Deserialize<double>();
	public static double Time
	{
		get => Audio.Run("state")["time"].Deserialize<double>();
		set => Audio.Run("seek", new { seconds = value });
	}
	public static void Play(AudioClip clip, bool loop = true, bool persistent = true, bool restart = false, float fade = -1) =>
		Audio.Run("playMusic", new { clip = clip.Id, loop, persistent, restart, fade });
	public static void Play(AudioPlaylist playlist, bool persistent = true, bool restart = false, float fade = -1) =>
		Audio.Run("playMusic", new { playlist = playlist.Id, persistent, restart, fade });
	public static void CrossFade(AudioClip clip, float seconds = 2) => Play(clip, fade: seconds);
	public static void Pause() => Audio.Run("pause");
	public static void Resume() => Audio.Run("resume");
	public static void Stop(float fade = 0) => Audio.Run("stop", new { fade });
	public static void Next(float fade = -1) => Audio.Run("next", new { fade });
	public static void Previous(float fade = -1) => Audio.Run("previous", new { fade });
	public static event Action OnPlay
	{
		add => UI.Events.Change("Music", nameof(OnPlay), value, true);
		remove => UI.Events.Change("Music", nameof(OnPlay), value, false);
	}
	public static event Action OnPause
	{
		add => UI.Events.Change("Music", nameof(OnPause), value, true);
		remove => UI.Events.Change("Music", nameof(OnPause), value, false);
	}
	public static event Action OnResume
	{
		add => UI.Events.Change("Music", nameof(OnResume), value, true);
		remove => UI.Events.Change("Music", nameof(OnResume), value, false);
	}
	public static event Action OnStop
	{
		add => UI.Events.Change("Music", nameof(OnStop), value, true);
		remove => UI.Events.Change("Music", nameof(OnStop), value, false);
	}
	public static event Action OnFinished
	{
		add => UI.Events.Change("Music", nameof(OnFinished), value, true);
		remove => UI.Events.Change("Music", nameof(OnFinished), value, false);
	}
	public static event Action OnLoop
	{
		add => UI.Events.Change("Music", nameof(OnLoop), value, true);
		remove => UI.Events.Change("Music", nameof(OnLoop), value, false);
	}
	public static event Action OnTrackChanged
	{
		add => UI.Events.Change("Music", nameof(OnTrackChanged), value, true);
		remove => UI.Events.Change("Music", nameof(OnTrackChanged), value, false);
	}
	public static event Action OnPlaylistFinished
	{
		add => UI.Events.Change("Music", nameof(OnPlaylistFinished), value, true);
		remove => UI.Events.Change("Music", nameof(OnPlaylistFinished), value, false);
	}
}

public sealed class AudioMixerGroup
{
	internal AudioMixerGroup(string name) { Id = (string)Audio.Run("group", new { name })["id"]; }
	public string Id { get; }
	JsonNode Read() => Audio.Run("group", new { name = Id });
	void Edit(object patch) => Audio.Run("group", new { name = Id, patch });
	public string Name => (string)Read()["name"];
	public float Volume
	{
		get => (float)Read()["level"];
		set => Audio.Run("group", new { name = Id, level = value });
	}
	public float Gain { get => (float)Read()["volume"]; set => Edit(new { volume = value }); }
	public bool Mute { get => (bool)Read()["mute"]; set => Edit(new { mute = value }); }
	public bool Solo { get => (bool)Read()["solo"]; set => Edit(new { solo = value }); }
	public AudioEffect[] Effects
	{
		get => Read()["effects"].Deserialize<AudioEffect[]>();
		set => Edit(new { effects = value });
	}
}

[Usage("Control mixer groups by name or ID. Player volume multipliers are independent of snapshot gain.")]
public static class AudioMixer
{
	public static AudioMixerGroup Group(string name) => new(name);
	public static float GetVolume(string name) => Group(name).Volume;
	public static void SetVolume(string name, float volume) => Group(name).Volume = volume;
	public static void TransitionTo(string name, float seconds = 0, AudioEasing easing = AudioEasing.Smooth) =>
		Audio.Run("snapshot", new { name, seconds, curve = easing.ToString() });
}
