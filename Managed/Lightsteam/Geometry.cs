using System.Text.Json.Serialization;

namespace Lightsteam;

public readonly record struct Plane
{
	public Vector3 Normal { get; }
	public float Distance { get; }

	public Plane(Vector3 normal, float distance)
	{
		Normal = normal.Normalized();
		Distance = distance;
	}
	public Plane(Vector3 normal, Vector3 point) : this(normal, 0) => Distance = -Vector3.Dot(Normal, point);
	public Plane(Vector3 a, Vector3 b, Vector3 c) : this(Vector3.Cross(b - a, c - a), a) { }

	public float GetDistanceToPoint(Vector3 point) => Vector3.Dot(Normal, point) + Distance;
	public bool GetSide(Vector3 point) => GetDistanceToPoint(point) > 0;
	public Vector3 ClosestPoint(Vector3 point) => point - Normal * GetDistanceToPoint(point);
	public Plane Flipped() => new(-Normal, -Distance);

	public bool IntersectRay(Ray ray) => IntersectRay(ray, out _);
	public bool IntersectRay(Ray ray, out float distance)
	{
		distance = 0;
		float approach = -Vector3.Dot(ray.Direction, Normal);
		if (MathF.Abs(approach) < 1e-6f)
			return false;
		float length = GetDistanceToPoint(ray.Origin) / approach;
		if (length < 0)
			return false;
		distance = length;
		return true;
	}
}

public readonly record struct Rect(float X, float Y, float Width, float Height)
{
	public Rect(Vector2 position, Vector2 size) : this(position.X, position.Y, size.X, size.Y) { }

	// The Inspector and scenes store the four components only.
	[JsonIgnore] public Vector2 Min => new(X, Y);
	[JsonIgnore] public Vector2 Max => new(X + Width, Y + Height);
	[JsonIgnore] public Vector2 Size => new(Width, Height);
	[JsonIgnore] public Vector2 Center => Min + Size * .5f;

	public static Rect FromMinMax(Vector2 min, Vector2 max) => new(min, max - min);
	public bool Contains(Vector2 point) => point.X >= X && point.Y >= Y && point.X < X + Width && point.Y < Y + Height;
	public bool Intersects(Rect other) => X < other.X + other.Width && other.X < X + Width &&
		Y < other.Y + other.Height && other.Y < Y + Height;
}

public readonly record struct Vector2Int(int X, int Y)
{
	public static Vector2Int Zero => default;
	public static Vector2Int One => new(1, 1);
	public static Vector2Int Up => new(0, 1);
	public static Vector2Int Down => new(0, -1);
	public static Vector2Int Left => new(-1, 0);
	public static Vector2Int Right => new(1, 0);
	public static implicit operator Vector2(Vector2Int v) => new(v.X, v.Y);
	public static explicit operator Vector3Int(Vector2Int v) => new(v.X, v.Y, 0);
	public static Vector2Int operator +(Vector2Int a, Vector2Int b) => new(a.X + b.X, a.Y + b.Y);
	public static Vector2Int operator -(Vector2Int a, Vector2Int b) => new(a.X - b.X, a.Y - b.Y);
	public static Vector2Int operator -(Vector2Int a) => new(-a.X, -a.Y);
	public static Vector2Int operator *(Vector2Int a, int b) => new(a.X * b, a.Y * b);
	public static Vector2Int operator *(int b, Vector2Int a) => a * b;
	public float Length() => MathF.Sqrt(LengthSquared());
	public long LengthSquared() => (long)X * X + (long)Y * Y;
	public static float Distance(Vector2Int a, Vector2Int b) => (a - b).Length();
	public static Vector2Int Min(Vector2Int a, Vector2Int b) => new(Math.Min(a.X, b.X), Math.Min(a.Y, b.Y));
	public static Vector2Int Max(Vector2Int a, Vector2Int b) => new(Math.Max(a.X, b.X), Math.Max(a.Y, b.Y));
	public static Vector2Int FloorToInt(Vector2 v) => new(Mathf.FloorToInt(v.X), Mathf.FloorToInt(v.Y));
	public static Vector2Int CeilToInt(Vector2 v) => new(Mathf.CeilToInt(v.X), Mathf.CeilToInt(v.Y));
	public static Vector2Int RoundToInt(Vector2 v) => new(Mathf.RoundToInt(v.X), Mathf.RoundToInt(v.Y));
}

public readonly record struct Vector3Int(int X, int Y, int Z)
{
	public static Vector3Int Zero => default;
	public static Vector3Int One => new(1, 1, 1);
	public static Vector3Int Up => new(0, 1, 0);
	public static Vector3Int Down => new(0, -1, 0);
	public static Vector3Int Left => new(-1, 0, 0);
	public static Vector3Int Right => new(1, 0, 0);
	public static Vector3Int Forward => new(0, 0, 1);
	public static Vector3Int Back => new(0, 0, -1);
	public static implicit operator Vector3(Vector3Int v) => new(v.X, v.Y, v.Z);
	public static explicit operator Vector2Int(Vector3Int v) => new(v.X, v.Y);
	public static Vector3Int operator +(Vector3Int a, Vector3Int b) => new(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
	public static Vector3Int operator -(Vector3Int a, Vector3Int b) => new(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
	public static Vector3Int operator -(Vector3Int a) => new(-a.X, -a.Y, -a.Z);
	public static Vector3Int operator *(Vector3Int a, int b) => new(a.X * b, a.Y * b, a.Z * b);
	public static Vector3Int operator *(int b, Vector3Int a) => a * b;
	public float Length() => MathF.Sqrt(LengthSquared());
	public long LengthSquared() => (long)X * X + (long)Y * Y + (long)Z * Z;
	public static float Distance(Vector3Int a, Vector3Int b) => (a - b).Length();
	public static Vector3Int Min(Vector3Int a, Vector3Int b) => new(Math.Min(a.X, b.X), Math.Min(a.Y, b.Y), Math.Min(a.Z, b.Z));
	public static Vector3Int Max(Vector3Int a, Vector3Int b) => new(Math.Max(a.X, b.X), Math.Max(a.Y, b.Y), Math.Max(a.Z, b.Z));
	public static Vector3Int FloorToInt(Vector3 v) => new(Mathf.FloorToInt(v.X), Mathf.FloorToInt(v.Y), Mathf.FloorToInt(v.Z));
	public static Vector3Int CeilToInt(Vector3 v) => new(Mathf.CeilToInt(v.X), Mathf.CeilToInt(v.Y), Mathf.CeilToInt(v.Z));
	public static Vector3Int RoundToInt(Vector3 v) => new(Mathf.RoundToInt(v.X), Mathf.RoundToInt(v.Y), Mathf.RoundToInt(v.Z));
}
