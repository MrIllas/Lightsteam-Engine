using System.Globalization;
using N = System.Numerics;

namespace Lightsteam;

public readonly partial record struct Vector2
{
	public static Vector2 Zero => default;
	public static Vector2 One => new(1, 1);
	public static Vector2 Up => new(0, 1);
	public static Vector2 Down => new(0, -1);
	public static Vector2 Left => new(-1, 0);
	public static Vector2 Right => new(1, 0);
	public static explicit operator Vector2(Vector3 v) => new(v.X, v.Y);
	public static explicit operator Vector2(Vector4 v) => new(v.X, v.Y);
	public static Vector2 operator -(Vector2 a) => new(-a.X, -a.Y);
	public static Vector2 operator *(float b, Vector2 a) => a * b;
	public static Vector2 operator /(Vector2 a, float b) => a * (1 / b);
	public float Length() => MathF.Sqrt(Dot(this, this));
	public float LengthSquared() => Dot(this, this);
	public Vector2 Normalized() => Length() is > 0 and var length ? this / length : Zero;
	public static float Distance(Vector2 a, Vector2 b) => (a - b).Length();
	public static float Dot(Vector2 a, Vector2 b) => a.X * b.X + a.Y * b.Y;
	public static Vector2 Lerp(Vector2 a, Vector2 b, float t) => a + (b - a) * t;
	public static Vector2 MoveTowards(Vector2 current, Vector2 target, float maxDistanceDelta) =>
		(Vector2)Vector3.MoveTowards(current, target, maxDistanceDelta);
	public static Vector2 SmoothDamp(Vector2 current, Vector2 target, ref Vector2 currentVelocity, float smoothTime,
		float maxSpeed = Mathf.Infinity, float? deltaTime = null)
	{
		Vector3 velocity = currentVelocity;
		var result = Vector3.SmoothDamp(current, target, ref velocity, smoothTime, maxSpeed, deltaTime);
		currentVelocity = (Vector2)velocity;
		return (Vector2)result;
	}
	public static Vector2 ClampMagnitude(Vector2 vector, float maxLength) => (Vector2)Vector3.ClampMagnitude(vector, maxLength);
	public static Vector2 Reflect(Vector2 direction, Vector2 normal) => (Vector2)Vector3.Reflect(direction, normal);
	public static Vector2 Perpendicular(Vector2 direction) => new(-direction.Y, direction.X);
	public static float Angle(Vector2 from, Vector2 to) => MathF.Abs(SignedAngle(from, to));
	public static float SignedAngle(Vector2 from, Vector2 to) =>
		MathF.Atan2(from.X * to.Y - from.Y * to.X, Dot(from, to)) * Mathf.Rad2Deg;
}

public readonly partial record struct Vector3
{
	public static Vector3 One => new(1, 1, 1);
	public static Vector3 Down => -Up;
	public static Vector3 Left => -Right;
	public static Vector3 Back => -Forward;
	public static implicit operator Vector3(Vector2 v) => new(v.X, v.Y, 0);
	public static explicit operator Vector3(Vector4 v) => new(v.X, v.Y, v.Z);
	public static Vector3 operator -(Vector3 a) => new(-a.X, -a.Y, -a.Z);
	public float LengthSquared() => Dot(this, this);
	public static float Distance(Vector3 a, Vector3 b) => (a - b).Length();
	public static Vector3 Lerp(Vector3 a, Vector3 b, float t) => a + (b - a) * t;
	public static Vector3 MoveTowards(Vector3 current, Vector3 target, float maxDistanceDelta)
	{
		var offset = target - current;
		float length = offset.Length();
		return length == 0 || length <= maxDistanceDelta ? target : current + offset * (maxDistanceDelta / length);
	}
	public static Vector3 Reflect(Vector3 direction, Vector3 normal)
	{
		var n = normal.Normalized();
		return direction - 2 * Dot(direction, n) * n;
	}
	public static float Angle(Vector3 from, Vector3 to)
	{
		float length = from.Length() * to.Length();
		return length == 0 ? 0 : MathF.Acos(Math.Clamp(Dot(from, to) / length, -1, 1)) * 180 / MathF.PI;
	}
	public static float SignedAngle(Vector3 from, Vector3 to, Vector3 axis)
	{
		float angle = Separation(from, to);
		return Dot(axis, Cross(from, to)) < 0 ? -angle : angle;
	}
	public static Vector3 Min(Vector3 a, Vector3 b) => new(MathF.Min(a.X, b.X), MathF.Min(a.Y, b.Y), MathF.Min(a.Z, b.Z));
	public static Vector3 Max(Vector3 a, Vector3 b) => new(MathF.Max(a.X, b.X), MathF.Max(a.Y, b.Y), MathF.Max(a.Z, b.Z));
	public static Vector3 Scale(Vector3 a, Vector3 b) => new(a.X * b.X, a.Y * b.Y, a.Z * b.Z);
	public static Vector3 Project(Vector3 vector, Vector3 onNormal)
	{
		var n = onNormal.Normalized();
		return n * Dot(vector, n);
	}
	public static Vector3 ProjectOnPlane(Vector3 vector, Vector3 planeNormal) => vector - Project(vector, planeNormal);
	public static Vector3 ClampMagnitude(Vector3 vector, float maxLength)
	{
		float length = vector.Length();
		return length > maxLength ? vector * (MathF.Max(maxLength, 0) / length) : vector;
	}
	public static Vector3 SmoothDamp(Vector3 current, Vector3 target, ref Vector3 currentVelocity, float smoothTime,
		float maxSpeed = Mathf.Infinity, float? deltaTime = null)
	{
		float step = deltaTime ?? WorldTime.DeltaTime;
		if (step <= 0)
			return current;
		// A critically damped spring. The polynomial approximates e^x and stays stable for long steps.
		smoothTime = MathF.Max(smoothTime, .0001f);
		float frequency = 2 / smoothTime;
		float x = frequency * step;
		float decay = 1 / (1 + x + .48f * x * x + .235f * x * x * x);
		var offset = ClampMagnitude(current - target, maxSpeed * smoothTime);
		var goal = current - offset;
		var momentum = (currentVelocity + frequency * offset) * step;
		currentVelocity = (currentVelocity - frequency * momentum) * decay;
		var result = goal + (offset + momentum) * decay;
		if (Dot(target - current, result - target) > 0)
		{
			currentVelocity = Zero;
			return target;
		}
		return result;
	}
	public static Vector3 Slerp(Vector3 a, Vector3 b, float t)
	{
		if (a == Zero || b == Zero)
			return Lerp(a, b, t);
		var direction = Quaternion.AngleAxis(Separation(a, b) * t, RotationAxis(a, b)) * a.Normalized();
		return direction * Mathf.Lerp(a.Length(), b.Length(), t);
	}
	public static Vector3 RotateTowards(Vector3 current, Vector3 target, float maxDegreesDelta, float maxLengthDelta)
	{
		if (current == Zero || target == Zero)
			return MoveTowards(current, target, maxLengthDelta);
		float angle = Separation(current, target);
		float length = Mathf.MoveTowards(current.Length(), target.Length(), maxLengthDelta);
		if (angle <= maxDegreesDelta)
			return length == target.Length() ? target : target.Normalized() * length;
		return Quaternion.AngleAxis(MathF.Max(maxDegreesDelta, 0), RotationAxis(current, target)) * current.Normalized() * length;
	}

	// Unlike the arc cosine in Angle, this stays exact for nearly parallel directions.
	internal static float Separation(Vector3 from, Vector3 to)
	{
		from = from.Normalized();
		to = to.Normalized();
		return MathF.Atan2(Cross(from, to).Length(), Dot(from, to)) * Mathf.Rad2Deg;
	}
	// Parallel directions have no unique axis. Any perpendicular one turns them correctly.
	internal static Vector3 RotationAxis(Vector3 from, Vector3 to)
	{
		from = from.Normalized();
		var axis = Cross(from, to.Normalized());
		if (axis.LengthSquared() < 1e-12f)
			axis = Cross(from, MathF.Abs(from.X) < .9f ? Right : Up);
		return axis.Normalized();
	}
}

public readonly partial record struct Vector4
{
	public Vector4(Vector3 xyz, float w) : this(xyz.X, xyz.Y, xyz.Z, w) { }
	public static Vector4 Zero => default;
	public static Vector4 One => new(1, 1, 1, 1);
	public static explicit operator Vector4(Vector2 v) => new(v.X, v.Y, 0, 0);
	public static explicit operator Vector4(Vector3 v) => new(v, 0);
	public static Vector4 operator +(Vector4 a, Vector4 b) => new(a.X + b.X, a.Y + b.Y, a.Z + b.Z, a.W + b.W);
	public static Vector4 operator -(Vector4 a, Vector4 b) => new(a.X - b.X, a.Y - b.Y, a.Z - b.Z, a.W - b.W);
	public static Vector4 operator -(Vector4 a) => new(-a.X, -a.Y, -a.Z, -a.W);
	public static Vector4 operator *(Vector4 a, float b) => new(a.X * b, a.Y * b, a.Z * b, a.W * b);
	public static Vector4 operator *(float b, Vector4 a) => a * b;
	public static Vector4 operator /(Vector4 a, float b) => a * (1 / b);
	public float Length() => MathF.Sqrt(Dot(this, this));
	public static float Dot(Vector4 a, Vector4 b) => a.X * b.X + a.Y * b.Y + a.Z * b.Z + a.W * b.W;
	public static Vector4 Lerp(Vector4 a, Vector4 b, float t) => a + (b - a) * t;
}

public readonly partial record struct Quaternion
{
	N.Quaternion Unit()
	{
		var q = new N.Quaternion(X, Y, Z, W);
		return q.LengthSquared() > 0 ? N.Quaternion.Normalize(q) : N.Quaternion.Identity;
	}
	static Quaternion From(N.Quaternion q) => new(q.X, q.Y, q.Z, q.W);
	[Usage("Degrees applied Z, then X, then Y. Positive X pitches down and positive Y turns right from +Z.")]
	public static Quaternion Euler(float x, float y, float z) =>
		AngleAxis(y, Vector3.Up) * AngleAxis(x, Vector3.Right) * AngleAxis(z, Vector3.Forward);
	public static Quaternion Euler(Vector3 degrees) => Euler(degrees.X, degrees.Y, degrees.Z);
	public static Quaternion Inverse(Quaternion q) => From(N.Quaternion.Inverse(new(q.X, q.Y, q.Z, q.W)));
	public static Quaternion Lerp(Quaternion a, Quaternion b, float t) => From(N.Quaternion.Lerp(a.Unit(), b.Unit(), t));
	public static Quaternion Slerp(Quaternion a, Quaternion b, float t) => From(N.Quaternion.Slerp(a.Unit(), b.Unit(), t));
	public static Vector3 operator *(Quaternion q, Vector3 v)
	{
		var p = N.Vector3.Transform(new N.Vector3(v.X, v.Y, v.Z), q.Unit());
		return new(p.X, p.Y, p.Z);
	}
	public static Quaternion LookRotation(Vector3 forward) => LookRotation(forward, Vector3.Up);
	public static Quaternion LookRotation(Vector3 forward, Vector3 upwards)
	{
		var z = forward.Normalized();
		if (z == Vector3.Zero)
			return Identity;
		var x = Vector3.Cross(upwards, z);
		if (x.Length() < 1e-6f)
		{
			var up = Vector3.Up;
			if (MathF.Abs(z.Y) >= .99f)
				up = z.Y < 0 ? Vector3.Forward : Vector3.Back;
			x = Vector3.Cross(up, z);
		}
		x = x.Normalized();
		var y = Vector3.Cross(z, x);
		return From(N.Quaternion.CreateFromRotationMatrix(new N.Matrix4x4(
			x.X, x.Y, x.Z, 0, y.X, y.Y, y.Z, 0, z.X, z.Y, z.Z, 0, 0, 0, 0, 1)));
	}
	public Quaternion Normalized() => From(Unit());
	public static float Dot(Quaternion a, Quaternion b) => a.X * b.X + a.Y * b.Y + a.Z * b.Z + a.W * b.W;
	public static float Angle(Quaternion a, Quaternion b)
	{
		(Inverse(a.Normalized()) * b.Normalized()).ToAngleAxis(out float degrees, out _);
		return degrees;
	}
	public static Quaternion RotateTowards(Quaternion from, Quaternion to, float maxDegreesDelta)
	{
		float angle = Angle(from, to);
		return angle <= maxDegreesDelta ? to : Slerp(from, to, MathF.Max(maxDegreesDelta, 0) / angle);
	}
	public static Quaternion FromToRotation(Vector3 from, Vector3 to) => from == Vector3.Zero || to == Vector3.Zero ? Identity :
		AngleAxis(Vector3.Separation(from, to), Vector3.RotationAxis(from, to));
	public void ToAngleAxis(out float degrees, out Vector3 axis)
	{
		var q = Unit();
		// q and -q are the same rotation. A nonnegative W gives the shorter turn.
		if (q.W < 0)
			q = -q;
		var v = new Vector3(q.X, q.Y, q.Z);
		degrees = 2 * MathF.Atan2(v.Length(), q.W) * Mathf.Rad2Deg;
		axis = v == Vector3.Zero ? Vector3.Right : v.Normalized();
	}
	[Usage("Degrees for Quaternion.Euler. At a vertical pitch, yaw includes the roll and Z is zero.")]
	public Vector3 ToEulerAngles()
	{
		// Keep the small horizontal components of the forward axis accurate near vertical pitch.
		var q = Unit();
		double x = q.X, y = q.Y, z = q.Z, w = q.W;
		double forwardX = 2 * (x * z + w * y);
		double forwardY = 2 * (y * z - w * x);
		double forwardZ = w * w + z * z - x * x - y * y;
		double horizontal = Math.Sqrt(forwardX * forwardX + forwardZ * forwardZ);
		if (horizontal < 1e-6)
		{
			// Yaw and roll share an axis here. Recover the combined turn from the right axis.
			double yaw = Math.Atan2(2 * (w * y - x * z), w * w + x * x - y * y - z * z);
			return new Vector3(forwardY < 0 ? 90 : -90, (float)yaw * Mathf.Rad2Deg, 0);
		}
		return new Vector3(
			(float)Math.Atan2(-forwardY, horizontal),
			(float)Math.Atan2(forwardX, forwardZ),
			(float)Math.Atan2(2 * (x * y + w * z), w * w + y * y - x * x - z * z)) * Mathf.Rad2Deg;
	}
}

public readonly partial struct Matrix4x4
{
	public Matrix4x4 Inverse => N.Matrix4x4.Invert(value, out var inverse) ? new(inverse) :
		throw new InvalidOperationException("Cannot invert a singular matrix.");
	public Matrix4x4 Transpose => new(N.Matrix4x4.Transpose(value));
	public Vector3 TransformDirection(Vector3 direction)
	{
		var p = N.Vector3.TransformNormal(new(direction.X, direction.Y, direction.Z), value);
		return new(p.X, p.Y, p.Z);
	}
	// Rows and columns follow the column-vector convention. System.Numerics stores the transpose.
	public float this[int row, int column] => value[column, row];
	public Vector4 GetRow(int row) => new(this[row, 0], this[row, 1], this[row, 2], this[row, 3]);
	public Vector4 GetColumn(int column) => new(this[0, column], this[1, column], this[2, column], this[3, column]);
	public float Determinant => value.GetDeterminant();
	public Vector3 Position => (Vector3)GetColumn(3);
	public Quaternion Rotation
	{
		get
		{
			var up = (Vector3)GetColumn(1);
			var forward = (Vector3)GetColumn(2);
			if (forward == Vector3.Zero)
				forward = Vector3.Cross((Vector3)GetColumn(0), up);
			return Quaternion.LookRotation(forward, up.Normalized());
		}
	}
	public Vector3 Scale
	{
		get
		{
			var right = (Vector3)GetColumn(0);
			var up = (Vector3)GetColumn(1);
			var forward = (Vector3)GetColumn(2);
			// A rotation cannot mirror, so X carries the sign.
			float sign = Vector3.Dot(Vector3.Cross(right, up), forward) < 0 ? -1 : 1;
			return new(sign * right.Length(), up.Length(), forward.Length());
		}
	}
	public static Vector4 operator *(Matrix4x4 m, Vector4 v)
	{
		var p = N.Vector4.Transform(new N.Vector4(v.X, v.Y, v.Z, v.W), m.value);
		return new(p.X, p.Y, p.Z, p.W);
	}
	// Both projections look along -Z with clip depth from -1 to 1, like Camera.ProjectionMatrix.
	public static Matrix4x4 Perspective(float fieldOfView, float aspect, float near, float far)
	{
		if (!(fieldOfView > 0 && fieldOfView < 180))
			throw new ArgumentOutOfRangeException(nameof(fieldOfView), "Expected an angle between 0 and 180 degrees.");
		if (!(aspect > 0))
			throw new ArgumentOutOfRangeException(nameof(aspect), "Expected a positive aspect ratio.");
		if (!(near > 0 && near < far))
			throw new ArgumentOutOfRangeException(nameof(near), "Expected 0 < near < far.");
		float height = 1 / MathF.Tan(fieldOfView * Mathf.Deg2Rad / 2);
		return new(new N.Matrix4x4(height / aspect, 0, 0, 0, 0, height, 0, 0,
			0, 0, (near + far) / (near - far), -1, 0, 0, 2 * near * far / (near - far), 0));
	}
	public static Matrix4x4 Orthographic(float width, float height, float near, float far)
	{
		if (!(width > 0))
			throw new ArgumentOutOfRangeException(nameof(width), "Expected a positive width.");
		if (!(height > 0))
			throw new ArgumentOutOfRangeException(nameof(height), "Expected a positive height.");
		if (!(near < far))
			throw new ArgumentOutOfRangeException(nameof(near), "Expected near < far.");
		return new(new N.Matrix4x4(2 / width, 0, 0, 0, 0, 2 / height, 0, 0,
			0, 0, 2 / (near - far), 0, 0, 0, (near + far) / (near - far), 1));
	}
}

public enum Space { World, Self }

public sealed partial class Transform
{
	public Vector3 Forward => Rotation * Vector3.Forward;
	public Vector3 Right => Rotation * Vector3.Right;
	public Vector3 Up => Rotation * Vector3.Up;
	public Vector3 TransformPoint(Vector3 point) => LocalToWorldMatrix.TransformPoint(point);
	public Vector3 InverseTransformPoint(Vector3 point) => LocalToWorldMatrix.Inverse.TransformPoint(point);
	public Vector3 TransformDirection(Vector3 direction) => Rotation * direction;
	public Vector3 InverseTransformDirection(Vector3 direction) => Quaternion.Inverse(Rotation) * direction;
	public Vector3 TransformVector(Vector3 vector) => LocalToWorldMatrix.TransformDirection(vector);
	public Vector3 InverseTransformVector(Vector3 vector) => WorldToLocalMatrix.TransformDirection(vector);
	public Matrix4x4 WorldToLocalMatrix => LocalToWorldMatrix.Inverse;
	public Vector3 WorldScale
	{
		get
		{
			var matrix = LocalToWorldMatrix;
			var rotation = Rotation;
			return new(Vector3.Dot(rotation * Vector3.Right, matrix.TransformDirection(Vector3.Right)),
				Vector3.Dot(rotation * Vector3.Up, matrix.TransformDirection(Vector3.Up)),
				Vector3.Dot(rotation * Vector3.Forward, matrix.TransformDirection(Vector3.Forward)));
		}
	}
	public void Translate(Vector3 delta, Space relativeTo) =>
		Position += relativeTo == Space.Self ? TransformDirection(delta) : delta;
	public void Rotate(Vector3 degrees, Space relativeTo)
	{
		var turn = Quaternion.Euler(degrees);
		if (relativeTo == Space.Self)
			LocalRotation *= turn;
		else
			Rotation = turn * Rotation;
	}
	public void LookAt(Vector3 target) => LookAt(target, Vector3.Up);
	public void LookAt(Vector3 target, Vector3 upwards)
	{
		var direction = target - Position;
		if (direction != Vector3.Zero)
			Rotation = Quaternion.LookRotation(direction, upwards);
	}
	public void RotateAround(Vector3 point, Vector3 axis, float degrees)
	{
		if (axis == Vector3.Zero)
			return;
		var q = Quaternion.AngleAxis(degrees, axis);
		Position = point + q * (Position - point);
		Rotation = q * Rotation;
	}
}

public readonly partial record struct Color
{
	public static Color Red => new(1, 0, 0);
	public static Color Green => new(0, 1, 0);
	public static Color Blue => new(0, 0, 1);
	public static Color White => new(1, 1, 1);
	public static Color Black => new(0, 0, 0);
	public static Color Clear => default;
	public static Color Yellow => new(1, 1, 0);
	public static Color Cyan => new(0, 1, 1);
	public static Color Magenta => new(1, 0, 1);
	public static Color Gray => new(.5f, .5f, .5f);
	public static implicit operator Vector4(Color c) => new(c.R, c.G, c.B, c.A);
	public static implicit operator Color(Vector4 v) => new(v.X, v.Y, v.Z, v.W);
	public static Color operator *(Color a, float b) => new(a.R * b, a.G * b, a.B * b, a.A * b);
	public static Color operator *(float b, Color a) => a * b;
	public static Color operator *(Color a, Color b) => new(a.R * b.R, a.G * b.G, a.B * b.B, a.A * b.A);
	public static Color Lerp(Color a, Color b, float t) => new(Mathf.Lerp(a.R, b.R, t),
		Mathf.Lerp(a.G, b.G, t), Mathf.Lerp(a.B, b.B, t), Mathf.Lerp(a.A, b.A, t));
	public static Color FromHsv(float hue, float saturation, float value, float alpha = 1)
	{
		float Channel(float offset)
		{
			float k = Mathf.Repeat(offset + hue * 6, 6);
			return value - value * saturation * Mathf.Clamp01(MathF.Min(k, 4 - k));
		}
		return new(Channel(5), Channel(3), Channel(1), alpha);
	}
	public void ToHsv(out float hue, out float saturation, out float value)
	{
		value = MathF.Max(R, MathF.Max(G, B));
		float range = value - MathF.Min(R, MathF.Min(G, B));
		saturation = value > 0 ? range / value : 0;
		if (range == 0)
			hue = 0;
		else if (value == R)
			hue = Mathf.Repeat((G - B) / range / 6, 1);
		else if (value == G)
			hue = ((B - R) / range + 2) / 6;
		else
			hue = ((R - G) / range + 4) / 6;
	}
	public static Color FromHex(string hex)
	{
		ArgumentNullException.ThrowIfNull(hex);
		var digits = hex.StartsWith('#') ? hex[1..] : hex;
		if (digits.Length == 6)
			digits += "FF";
		if (digits.Length != 8 || !uint.TryParse(digits, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out uint bits))
			throw new ArgumentException("Expected #RRGGBB or #RRGGBBAA.", nameof(hex));
		return new((bits >> 24) / 255f, (bits >> 16 & 255) / 255f, (bits >> 8 & 255) / 255f, (bits & 255) / 255f);
	}
	public string ToHex()
	{
		static int Byte(float channel) => (int)MathF.Round(Mathf.Clamp01(channel) * 255);
		return $"#{Byte(R):X2}{Byte(G):X2}{Byte(B):X2}{Byte(A):X2}";
	}
}

public static partial class Mathf
{
	public const float Infinity = float.PositiveInfinity;
	public const float PI = MathF.PI;
	public const float Deg2Rad = MathF.PI / 180;
	public const float Rad2Deg = 180 / MathF.PI;
	public static float Sin(float radians) => MathF.Sin(radians);
	public static float Cos(float radians) => MathF.Cos(radians);
	public static float Tan(float radians) => MathF.Tan(radians);
	public static float Asin(float value) => MathF.Asin(value);
	public static float Acos(float value) => MathF.Acos(value);
	public static float Atan(float value) => MathF.Atan(value);
	public static float Atan2(float y, float x) => MathF.Atan2(y, x);
	public static float Sqrt(float value) => MathF.Sqrt(value);
	public static float Pow(float value, float power) => MathF.Pow(value, power);
	public static float Abs(float value) => MathF.Abs(value);
	public static int Abs(int value) => Math.Abs(value);
	public static float Min(float a, float b) => MathF.Min(a, b);
	public static int Min(int a, int b) => Math.Min(a, b);
	public static float Max(float a, float b) => MathF.Max(a, b);
	public static int Max(int a, int b) => Math.Max(a, b);
	public static float Sign(float value) => value > 0 ? 1 : value < 0 ? -1 : 0;
	public static float Floor(float value) => MathF.Floor(value);
	public static float Ceil(float value) => MathF.Ceiling(value);
	public static float Round(float value) => MathF.Round(value);
	public static int FloorToInt(float value) => (int)MathF.Floor(value);
	public static int CeilToInt(float value) => (int)MathF.Ceiling(value);
	public static int RoundToInt(float value) => (int)MathF.Round(value);
	public static float InverseLerp(float a, float b, float value) => a == b ? 0 : (value - a) / (b - a);
	public static float Clamp01(float value) => Math.Clamp(value, 0, 1);
	public static float SmoothStep(float from, float to, float t)
	{
		t = Clamp01(t);
		return Lerp(from, to, t * t * (3 - 2 * t));
	}
	public static float MoveTowards(float current, float target, float maxDelta) =>
		MathF.Abs(target - current) <= maxDelta ? target : current + MathF.Sign(target - current) * maxDelta;
	public static float Repeat(float t, float length) => length > 0 ? t - MathF.Floor(t / length) * length : 0;
	public static float PingPong(float t, float length) => length - MathF.Abs(Repeat(t, 2 * length) - length);
	public static bool Approximately(float a, float b) => a == b || MathF.Abs(a - b) <
		MathF.Max(1e-6f * MathF.Max(MathF.Abs(a), MathF.Abs(b)), 8 * float.Epsilon);
	public static float SmoothDamp(float current, float target, ref float currentVelocity, float smoothTime,
		float maxSpeed = Infinity, float? deltaTime = null)
	{
		var velocity = new Vector3(currentVelocity, 0, 0);
		var result = Vector3.SmoothDamp(new(current, 0, 0), new(target, 0, 0), ref velocity, smoothTime, maxSpeed, deltaTime);
		currentVelocity = velocity.X;
		return result.X;
	}
	public static float DeltaAngle(float current, float target)
	{
		float delta = Repeat(target - current, 360);
		return delta > 180 ? delta - 360 : delta;
	}
	public static float LerpAngle(float a, float b, float t) => a + DeltaAngle(a, b) * t;
	public static float MoveTowardsAngle(float current, float target, float maxDelta)
	{
		float delta = DeltaAngle(current, target);
		return MathF.Abs(delta) <= maxDelta ? target : MoveTowards(current, current + delta, maxDelta);
	}
	public static float PerlinNoise(float x, float y)
	{
		static float Fade(float t) => t * t * t * (t * (t * 6 - 15) + 10);
		// The slope at a lattice corner, applied to the offset from that corner.
		static float Slope(int column, int row, float dx, float dy)
		{
			uint hash = unchecked((uint)column * 0x9E3779B1 ^ (uint)row * 0x85EBCA77);
			hash = unchecked((hash ^ hash >> 15) * 0xC2B2AE3D);
			hash ^= hash >> 13;
			const float diagonal = .70710678f;
			return (hash >> 28 & 7) switch
			{
				0 => dx,
				1 => -dx,
				2 => dy,
				3 => -dy,
				4 => (dx + dy) * diagonal,
				5 => (dx - dy) * diagonal,
				6 => (dy - dx) * diagonal,
				_ => -(dx + dy) * diagonal
			};
		}
		int column = FloorToInt(x), row = FloorToInt(y);
		int nextColumn = unchecked(column + 1), nextRow = unchecked(row + 1);
		float dx = x - MathF.Floor(x), dy = y - MathF.Floor(y);
		float low = Lerp(Slope(column, row, dx, dy), Slope(nextColumn, row, dx - 1, dy), Fade(dx));
		float high = Lerp(Slope(column, nextRow, dx, dy - 1), Slope(nextColumn, nextRow, dx - 1, dy - 1), Fade(dx));
		// Unit slopes keep the sum within the square root of one half.
		return Clamp01(.5f + Lerp(low, high, Fade(dy)) * .70710678f);
	}
}
