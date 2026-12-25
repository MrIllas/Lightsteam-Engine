namespace Lightsteam;

public static class Random
{
	// SplitMix64. One 64-bit counter is the whole state, so it can be saved and shared between threads.
	const ulong Increment = 0x9E3779B97F4A7C15;
	static ulong state = NewSeed();

	static ulong NewSeed() => (ulong)System.Random.Shared.NextInt64(long.MinValue, long.MaxValue);
	static ulong Next()
	{
		ulong bits = Interlocked.Add(ref state, Increment);
		bits = (bits ^ bits >> 30) * 0xBF58476D1CE4E5B9;
		bits = (bits ^ bits >> 27) * 0x94D049BB133111EB;
		return bits ^ bits >> 31;
	}
	// The editor keeps this assembly loaded, so a seed must not leak into the next Play.
	internal static void Reset() => State = NewSeed();

	public static ulong State { get => Interlocked.Read(ref state); set => Interlocked.Exchange(ref state, value); }
	public static void InitState(int seed) => State = (ulong)seed;
	public static float Value => (Next() >> 40) * (1f / (1 << 24));
	public static int Range(int min, int max)
	{
		ArgumentOutOfRangeException.ThrowIfGreaterThan(min, max);
		ulong span = (ulong)((long)max - min);
		return (int)(min + (long)Math.BigMul(Next(), span, out _));
	}
	public static float Range(float min, float max) => Mathf.Lerp(min, max, Value);
	public static Vector2 InsideUnitCircle
	{
		get
		{
			float angle = Value * MathF.Tau, radius = MathF.Sqrt(Value);
			return new(radius * MathF.Cos(angle), radius * MathF.Sin(angle));
		}
	}
	public static Vector3 OnUnitSphere
	{
		get
		{
			float z = Range(-1f, 1f), angle = Value * MathF.Tau, radius = MathF.Sqrt(1 - z * z);
			return new(radius * MathF.Cos(angle), radius * MathF.Sin(angle), z);
		}
	}
	public static Vector3 InsideUnitSphere => OnUnitSphere * MathF.Cbrt(Value);
	public static Quaternion Rotation
	{
		get
		{
			float split = Value, first = Value * MathF.Tau, second = Value * MathF.Tau;
			float a = MathF.Sqrt(1 - split), b = MathF.Sqrt(split);
			return new(a * MathF.Sin(first), a * MathF.Cos(first), b * MathF.Sin(second), b * MathF.Cos(second));
		}
	}
}
