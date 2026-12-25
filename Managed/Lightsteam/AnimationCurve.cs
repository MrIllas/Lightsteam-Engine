using System.Text.Json.Serialization;

namespace Lightsteam;

[JsonConverter(typeof(JsonStringEnumConverter<WrapMode>))]
public enum WrapMode { Clamp, Loop, PingPong }

[Usage("Tangents are slopes in value per unit of time.")]
public readonly record struct Keyframe(float Time, float Value, float InTangent = 0, float OutTangent = 0);

[Usage("Keys stay sorted by time. Two keys at the same time make a step.")]
public sealed class AnimationCurve
{
	Keyframe[] keys = [];

	public AnimationCurve() { }
	public AnimationCurve(params Keyframe[] keys) => Keys = keys;

	// Copies in both directions, so a caller cannot break the order of the keys.
	public Keyframe[] Keys
	{
		get => [.. keys];
		set
		{
			ArgumentNullException.ThrowIfNull(value);
			foreach (var key in value)
			{
				Check(key);
			}
			keys = [.. value.OrderBy(key => key.Time)];
		}
	}
	public WrapMode PreWrapMode { get; set; }
	public WrapMode PostWrapMode { get; set; }
	[JsonIgnore] public int Length => keys.Length;

	public static AnimationCurve Constant(float timeStart, float timeEnd, float value) =>
		new(new Keyframe(timeStart, value), new Keyframe(timeEnd, value));
	public static AnimationCurve Linear(float timeStart, float valueStart, float timeEnd, float valueEnd)
	{
		float slope = Slope(new(timeStart, valueStart), new(timeEnd, valueEnd));
		return new(new Keyframe(timeStart, valueStart, slope, slope), new Keyframe(timeEnd, valueEnd, slope, slope));
	}
	public static AnimationCurve EaseInOut(float timeStart, float valueStart, float timeEnd, float valueEnd) =>
		new(new Keyframe(timeStart, valueStart), new Keyframe(timeEnd, valueEnd));

	public int AddKey(float time, float value)
	{
		int index = AddKey(new Keyframe(time, value));
		SmoothTangents(index);
		return index;
	}
	public int AddKey(Keyframe key)
	{
		Check(key);
		int index = After(key.Time);
		keys = [.. keys[..index], key, .. keys[index..]];
		return index;
	}
	public int MoveKey(int index, Keyframe key)
	{
		Check(key);
		RemoveKey(index);
		return AddKey(key);
	}
	public void RemoveKey(int index)
	{
		CheckIndex(index);
		keys = [.. keys[..index], .. keys[(index + 1)..]];
	}
	public void SmoothTangents(int index)
	{
		CheckIndex(index);
		var key = keys[index];
		bool first = index == 0, last = index == keys.Length - 1;
		float before = first ? 0 : Slope(keys[index - 1], key);
		float after = last ? 0 : Slope(key, keys[index + 1]);
		float slope = first ? after : last ? before : (before + after) / 2;
		keys[index] = key with { InTangent = slope, OutTangent = slope };
	}

	public float Evaluate(float time)
	{
		if (keys.Length == 0)
			return 0;
		time = Wrap(time);
		int next = After(time);
		if (next == 0)
			return keys[0].Value;
		if (next == keys.Length)
			return keys[^1].Value;
		var a = keys[next - 1];
		var b = keys[next];
		// Cubic Hermite interpolation. After() never returns two keys at the same time.
		float span = b.Time - a.Time;
		float t = (time - a.Time) / span;
		float rest = 1 - t;
		return (1 + 2 * t) * rest * rest * a.Value + t * rest * rest * span * a.OutTangent +
			t * t * (3 - 2 * t) * b.Value - t * t * rest * span * b.InTangent;
	}

	float Wrap(float time)
	{
		float start = keys[0].Time, span = keys[^1].Time - start;
		var mode = time < start ? PreWrapMode : time > start + span ? PostWrapMode : WrapMode.Clamp;
		if (mode == WrapMode.Loop)
			return start + Mathf.Repeat(time - start, span);
		if (mode == WrapMode.PingPong)
			return start + Mathf.PingPong(time - start, span);
		return time;
	}
	// The index of the first key later than time.
	int After(float time)
	{
		int low = 0, high = keys.Length;
		while (low < high)
		{
			int middle = (low + high) / 2;
			if (keys[middle].Time <= time)
				low = middle + 1;
			else
				high = middle;
		}
		return low;
	}
	static float Slope(Keyframe a, Keyframe b) => a.Time == b.Time ? 0 : (b.Value - a.Value) / (b.Time - a.Time);
	static void Check(Keyframe key)
	{
		if (!float.IsFinite(key.Time) || !float.IsFinite(key.Value) || !float.IsFinite(key.InTangent) || !float.IsFinite(key.OutTangent))
			throw new ArgumentException("Expected a finite key.");
	}
	void CheckIndex(int index)
	{
		if (index < 0 || index >= keys.Length)
			throw new ArgumentOutOfRangeException(nameof(index));
	}
}
