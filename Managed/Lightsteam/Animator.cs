using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

public readonly record struct AnimationEvent(
	[property: JsonPropertyName("name")] string Name,
	[property: JsonPropertyName("clip")] string Clip,
	[property: JsonPropertyName("time")] float Time,
	[property: JsonPropertyName("phase")] string Phase,
	[property: JsonPropertyName("data")] string Data);

public sealed class Animator : Component
{
	T Read<T>(string key, JsonNode value = null) => Call("animation", gameObject.Id, key, value).Deserialize<T>();
	void Write<T>(string key, T value) => gameObject.Write("animation", value, key);

	public string CurrentGroup => Read<string>("group");
	public float EvaluationMilliseconds => Read<float>("evaluationMs");
	public int SampledBones => Read<int>("sampledBones");
	public string CurrentClip => Read<string>("clip");
	public string[] Clips => Read<string[]>("clips");
	public bool IsPlaying => Read<bool>("playing");
	public float Length => Read<float>("length");
	public float Time { get => Read<float>("time"); set => Write("seek", value); }
	public float Speed { get => Read<float>("speed"); set => Write("speed", value); }
	public void Play(string clip, bool loop = true, float time = 0) => CrossFade(clip, 0, loop, time);
	public void CrossFade(string clip, float seconds, bool loop = true, float time = 0) =>
		Write("play", new { clip, fade = seconds, loop, time });
	public void Pause() => Write("pause", true);
	public void Resume() => Write("pause", false);
	public void Stop() { Pause(); Time = 0; }
	public void SetFloat(string name, float value) => Write("set", new { name, value });
	public void SetBool(string name, bool value) => SetFloat(name, value ? 1 : 0);
	public void SetInteger(string name, int value) => SetFloat(name, value);
	public void SetTrigger(string name) => SetBool(name, true);
	public void ResetTrigger(string name) => SetBool(name, false);
	public float GetFloat(string name) => Read<float>("parameter", name);
	public bool GetBool(string name) => GetFloat(name) != 0;
	public int GetInteger(string name) => (int)GetFloat(name);
	public Vector3 GetBonePosition(string name) => Read<Vector3>("bone", name);
	public void SetMorphWeight(string name, float value) => Write("shape", new { name, value });
	public float GetMorphWeight(string name) => Read<float>("morph", name);
	public void WarpTo(Vector3 target, float seconds) =>
		Write("warp", new { target = new[] { target.X, target.Y, target.Z }, seconds });
	public void SetRagdoll(float weight = 1, string bone = "", float drive = 0) => Write("ragdoll", new { weight, bone, drive });
	public void ApplyImpact(string bone, Vector3 impulse, float seconds = .35f) =>
		Write("impact", new { bone, impulse = new[] { impulse.X, impulse.Y, impulse.Z }, seconds });
	public void Recover(float seconds = .35f) => Write("recover", seconds);
	public void SetIKTarget(string bone, Vector3 position, float weight = 1, int length = 2) =>
		Write("ik", new { bone, target = new[] { position.X, position.Y, position.Z }, weight, length });
	public void SetLookAt(string bone, Vector3 position, float weight = 1) =>
		Write("ik", new { bone, target = new[] { position.X, position.Y, position.Z }, weight, kind = "LookAt" });
}

public abstract partial class Behaviour
{
	public virtual void OnAnimationEvent(AnimationEvent notification) { }
}

public sealed class Director : Component
{
	public float Time { get => gameObject.Read<float>("timeline", "time"); set => gameObject.Write("timeline", value, "seek"); }
	public bool IsPlaying => gameObject.Read<bool>("timeline", "playing");
	public void Play() => gameObject.Write("timeline", true, "play");
	public void Pause() => gameObject.Write("timeline", false, "play");
	public void Stop() { Pause(); Time = 0; }
}

public enum ParticleRenderMode { Solid, AlphaBillboard, AdditiveBillboard }

public sealed class ParticleEmitter : Component
{
	[Usage("Gets this emitter's private copy. Assign a surface or mesh material, or null for the default. Particle color multiplies its BaseColor. RenderMode controls blending and depth writing.")]
	public Material Material { get => ReadMaterial("own"); set => Assign(value); }
	[Usage("Gets the assigned particle material shared with other renderers. Changes affect all users until Play ends.")]
	public Material SharedMaterial { get => ReadMaterial("shared"); set => Assign(value); }

	Material ReadMaterial(string key)
	{
		var id = gameObject.Read<string>("particle", key);
		return string.IsNullOrEmpty(id) ? null : new(id);
	}

	void Assign(Material value) => gameObject.Write("particle", value?.Id ?? "", "shared");

	public ParticleRenderMode RenderMode
	{
		get => (ParticleRenderMode)gameObject.Read<int>("particle", "renderMode");
		set => gameObject.Write("particle", (int)value, "renderMode");
	}
	public int SortingLayer
	{
		get => gameObject.Read<int>("particle", "sortingLayer");
		set => gameObject.Write("particle", value, "sortingLayer");
	}
	public int SortingOrder
	{
		get => gameObject.Read<int>("particle", "sortingOrder");
		set => gameObject.Write("particle", value, "sortingOrder");
	}
	public float SoftDistance
	{
		get => gameObject.Read<float>("particle", "softDistance");
		set => gameObject.Write("particle", value, "softDistance");
	}
	public void Emit(int count = 0) => gameObject.Write("emit", count);
}
