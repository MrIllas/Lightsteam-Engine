using System.Buffers.Text;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.Json.Serialization;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

public readonly record struct Ray
{
	public Vector3 Origin { get; }
	public Vector3 Direction { get; }

	public Ray(Vector3 origin, Vector3 direction)
	{
		Origin = origin;
		Direction = direction.Normalized();
	}

	public Vector3 GetPoint(float distance) => Origin + Direction * distance;
}

public readonly record struct Bounds(Vector3 Center, Vector3 Size)
{
	// The Inspector and scenes store the center and size only.
	[JsonIgnore] public Vector3 Extents => Size * .5f;
	[JsonIgnore] public Vector3 Min => Center - Extents;
	[JsonIgnore] public Vector3 Max => Center + Extents;

	public static Bounds FromMinMax(Vector3 min, Vector3 max) => new((min + max) * .5f, max - min);
	public Bounds Encapsulate(Vector3 point) => FromMinMax(Vector3.Min(Min, point), Vector3.Max(Max, point));
	public Bounds Encapsulate(Bounds other) => FromMinMax(Vector3.Min(Min, other.Min), Vector3.Max(Max, other.Max));
	public Bounds Expand(float amount) => Expand(new Vector3(amount, amount, amount));
	public Bounds Expand(Vector3 amount) => new(Center, Size + amount);
	public Vector3 ClosestPoint(Vector3 point) => Vector3.Min(Vector3.Max(point, Min), Max);
	public float Distance(Vector3 point) => Vector3.Distance(point, ClosestPoint(point));

	public bool Contains(Vector3 point)
	{
		var min = Min;
		var max = Max;
		return point.X >= min.X && point.Y >= min.Y && point.Z >= min.Z &&
			   point.X <= max.X && point.Y <= max.Y && point.Z <= max.Z;
	}

	public bool Intersects(Bounds other)
	{
		var a = Min;
		var b = Max;
		var c = other.Min;
		var d = other.Max;
		return a.X <= d.X && a.Y <= d.Y && a.Z <= d.Z && b.X >= c.X && b.Y >= c.Y && b.Z >= c.Z;
	}

	public bool IntersectRay(Ray ray) => IntersectRay(ray, out _);
	public bool IntersectRay(Ray ray, out float distance)
	{
		float near = 0, far = float.PositiveInfinity;
		bool Slab(float origin, float direction, float min, float max)
		{
			if (direction == 0)
				return origin >= min && origin <= max;
			float a = (min - origin) / direction, b = (max - origin) / direction;
			near = MathF.Max(near, MathF.Min(a, b));
			far = MathF.Min(far, MathF.Max(a, b));
			return near <= far;
		}

		var o = ray.Origin;
		var d = ray.Direction;
		var min = Min;
		var max = Max;
		bool hit = d != Vector3.Zero && Slab(o.X, d.X, min.X, max.X) && Slab(o.Y, d.Y, min.Y, max.Y) && Slab(o.Z, d.Z, min.Z, max.Z);
		distance = hit ? near : 0;
		return hit;
	}
}

public readonly record struct LayerMask(int Value)
{
	public static implicit operator int(LayerMask mask) => mask.Value;
	public static implicit operator LayerMask(int value) => new(value);
	public static int NameToLayer(string name) =>
		string.IsNullOrEmpty(name) ? -1 : Array.IndexOf(Session.Layers, name);
	public static string LayerToName(int layer) => (uint)layer < 32 ? Session.Layers[layer] : "";
	public static int GetMask(params string[] names)
	{
		var layers = Session.Layers;
		int mask = 0;
		foreach (var name in names)
		{
			var layer = Array.IndexOf(layers, name);
			if (layer >= 0 && !string.IsNullOrEmpty(name))
				mask |= 1 << layer;
		}
		return mask;
	}
}

public sealed partial class GameObject
{
	public int Layer { get => Read<int>("layer"); set => Write("layer", value); }
}

public sealed partial class MeshRenderer
{
	public Bounds Bounds => gameObject.Read<Bounds>("meshBounds");
}

// Colliders and joints are entries of a shared native component, so an object can hold several of them.
internal static class Entries
{
	static readonly Type[] types = [typeof(BoxCollider), typeof(SphereCollider), typeof(CapsuleCollider), typeof(MeshCollider), typeof(CharacterController),
		typeof(FixedJoint), typeof(HingeJoint), typeof(SliderJoint), typeof(DistanceJoint), typeof(BallJoint), typeof(AudioSource)];

	static string Operation(Type type) => type == typeof(AudioSource) ? "audioSource" : typeof(Joint).IsAssignableFrom(type) ? "joint" : "collider";
	internal static bool Contains(Type type) => type == typeof(AudioSource) || typeof(Collider).IsAssignableFrom(type) || typeof(Joint).IsAssignableFrom(type);

	internal static Component Create(string owner, string shape, string id)
	{
		var type = Array.Find(types, t => t.Name == shape) ?? throw new InvalidOperationException("Unknown component type.");
		var c = (Component)Activator.CreateInstance(type);
		c.owner = new GameObject(owner);
		c.token = id;
		return c;
	}
	static Component Bind(JsonNode node) => node == null ? null : Create((string)node["owner"], (string)node["shape"], (string)node["instanceId"]);

	internal static Component Add(GameObject owner, Type type) => Bind(Call(Operation(type) + "s", owner.Id, "", type.Name));
	internal static Component[] All(GameObject owner, Type type) =>
		Call(Operation(type) + "s", owner.Id).AsArray().Select(Bind).Where(type.IsInstanceOfType).ToArray();
	internal static Component Find(Type type, string id) =>
		string.IsNullOrEmpty(id) ? null : Bind(Call(type == typeof(AudioSource) ? "findAudioSource" : typeof(Joint).IsAssignableFrom(type) ? "findJoint" : "findCollider", "", id));
	internal static void Remove(Component c) => Call(Operation(c.GetType()), c.owner.Id, c.token, "remove");
	internal static bool IsAlive(Component c) => c.token != null && Call(Operation(c.GetType()) + "Enabled", c.owner.Id, c.token) != null;

	internal static bool IsEnabled(Component c)
	{
		c.owner?.Check();
		return c.token != null && Call(Operation(c.GetType()) + "Enabled", c.owner.Id, c.token) is JsonNode state ?
			(bool)state : throw new ObjectDisposedException(c.Kind);
	}
	internal static T Get<T>(Component c, string field)
	{
		c.owner?.Check();
		var data = c.token == null ? null : Call(Operation(c.GetType()), c.owner.Id, c.token);
		if (data == null)
			throw new ObjectDisposedException(c.Kind);
		return data[field].Deserialize<T>();
	}
	internal static void Set<T>(Component c, string field, T value)
	{
		c.owner?.Check();
		if (c.token == null)
			throw new ObjectDisposedException(c.Kind);
		Call(Operation(c.GetType()), c.owner.Id, c.token, new JsonObject { [field] = JsonSerializer.SerializeToNode(value) });
	}
}

public abstract class Collider : Component
{
	public string InstanceId => token;
	private protected T Get<T>(string field) => Entries.Get<T>(this, field);
	private protected void Set<T>(string field, T value) => Entries.Set(this, field, value);

	public override bool enabled { get => Entries.IsEnabled(this); set => Set("enabled", value); }
	public bool IsTrigger { get => Get<bool>("trigger"); set => Set("trigger", value); }
	[Usage("Two touching colliders combine their friction. 0 slides like ice.")]
	public float Friction { get => Get<float>("friction"); set => Set("friction", value); }
	[Usage("0 to 1. Two touching colliders use the larger value.")]
	public float Bounciness { get => Get<float>("bounciness"); set => Set("bounciness", value); }
	public Bounds Bounds => Get<Bounds>("bounds");
	[Usage("The nearest Rigidbody on this object or its parents. Null for a static collider.")]
	public Rigidbody AttachedRigidbody => gameObject.GetComponentInParent<Rigidbody>(true);
}

public sealed class BoxCollider : Collider
{
	public Vector3 Center { get => Get<Vector3>("center"); set => Set("center", value); }
	public Vector3 Size { get => Get<Vector3>("size"); set => Set("size", value); }
}

public sealed class SphereCollider : Collider
{
	public Vector3 Center { get => Get<Vector3>("center"); set => Set("center", value); }
	public float Radius { get => Get<float>("radius"); set => Set("radius", value); }
}

public sealed class CapsuleCollider : Collider
{
	public Vector3 Center { get => Get<Vector3>("center"); set => Set("center", value); }
	public float Radius { get => Get<float>("radius"); set => Set("radius", value); }
	public float Height { get => Get<float>("height"); set => Set("height", value); }
	public int Direction { get => Get<int>("direction"); set => Set("direction", value); }
}

public sealed class MeshCollider : Collider
{
	[Usage("Uses a simplified shape without holes. Bodies that move freely always use it.")]
	public bool Convex { get => Get<bool>("convex"); set => Set("convex", value); }
}

public enum QueryTriggerInteraction { UseGlobal, Ignore, Collide }
public enum RaycastTarget { Colliders, MeshBounds, MeshTriangles }

// Delay wrapper construction until inspection so writing a reusable hit array creates no managed garbage.
public readonly struct RaycastHit
{
	readonly struct Id
	{
		readonly Guid guid;
		readonly string custom;
		public unsafe Id(nint text)
		{
			var bytes = MemoryMarshal.CreateReadOnlySpanFromNullTerminated((byte*)text);
			if (bytes.Length != 36 || !Utf8Parser.TryParse(bytes, out guid, out int count) || count != 36 ||
				bytes.IndexOfAnyInRange((byte)'A', (byte)'F') >= 0)
			{
				custom = System.Text.Encoding.UTF8.GetString(bytes);
			}
		}
		public string Value => custom ?? guid.ToString();
	}

	readonly Id owner, collider;
	readonly long generation;
	public GameObject GameObject => generation == Session.Generation ? Lightsteam.GameObject.From(owner.Value) : null;
	public Transform Transform => GameObject?.transform;
	public Collider Collider => generation == Session.Generation ? (Collider)Entries.Find(typeof(Collider), collider.Value) : null;
	public Vector3 Point { get; }
	public Vector3 Normal { get; }
	public float Distance { get; }
	public int TriangleIndex { get; }
	public Vector2 TextureCoord { get; }

	internal RaycastHit(in RayResult hit)
	{
		generation = Session.Generation;
		owner = new(hit.Owner);
		collider = new(hit.Collider);
		TriangleIndex = hit.Triangle;
		Distance = hit.Distance;
		Point = hit.Point;
		Normal = hit.Normal;
		TextureCoord = hit.UV;
	}
}

internal static unsafe partial class NativeBridge
{
	[StructLayout(LayoutKind.Sequential)]
	internal struct RayQuery
	{
		public Vector3 Origin, Direction;
		public float Distance;
		public int Mask, Triggers, Target, Capacity;
	}
	[StructLayout(LayoutKind.Sequential)]
	internal struct RayResult
	{
		public nint Owner, Collider;
		public float Distance;
		public Vector3 Point, Normal;
		public Vector2 UV;
		public int Triangle;
	}

	[StructLayout(LayoutKind.Sequential)]
	internal struct ShapeQuery
	{
		public int Shape, Moves;
		public Vector3 Start, End, HalfExtents;
		public Quaternion Rotation;
		public float Radius;
		public Vector3 Direction;
		public float Distance;
		public int Mask, Triggers, Capacity;

		public static ShapeQuery Sphere(Vector3 center, float radius) => new() { Shape = 0, Start = center, End = center, Radius = CheckSize(radius) };
		public static ShapeQuery Box(Vector3 center, Vector3 halfExtents, Quaternion? rotation)
		{
			CheckSize(halfExtents.X);
			CheckSize(halfExtents.Y);
			CheckSize(halfExtents.Z);
			if (rotation == default(Quaternion))
				throw new ArgumentException("Zero rotation.");
			return new() { Shape = 1, Start = center, End = center, HalfExtents = halfExtents, Rotation = rotation ?? Quaternion.Identity };
		}
		public static ShapeQuery Capsule(Vector3 start, Vector3 end, float radius) => new() { Shape = 2, Start = start, End = end, Radius = CheckSize(radius) };

		static float CheckSize(float size) => size >= 0 && float.IsFinite(size) ? size :
			throw new ArgumentOutOfRangeException(nameof(size), "Expected a finite size of zero or more.");
	}

	// Consume this borrowed span before the next engine call.
	internal static ReadOnlySpan<RayResult> Overlap(ShapeQuery query, int layerMask, bool triggers, int capacity)
	{
		query.Moves = 0;
		return Run(query, layerMask, triggers, capacity);
	}

	// Consume this borrowed span before the next engine call.
	internal static ReadOnlySpan<RayResult> Sweep(ShapeQuery query, Vector3 direction, float distance, int layerMask, bool triggers, int capacity)
	{
		if (distance < 0 || direction == Vector3.Zero)
			return [];
		if (!float.IsFinite(direction.X + direction.Y + direction.Z) || float.IsNaN(distance))
			throw new ArgumentException("Expected a finite direction and valid maximum distance.");
		query.Moves = 1;
		query.Direction = direction.Normalized();
		query.Distance = MathF.Min(distance, float.MaxValue);
		return Run(query, layerMask, triggers, capacity);
	}

	static ReadOnlySpan<RayResult> Run(ShapeQuery query, int layerMask, bool triggers, int capacity)
	{
		var sum = query.Start + query.End;
		if (!float.IsFinite(sum.X + sum.Y + sum.Z))
			throw new ArgumentException("Expected a finite position.");
		if (layerMask == 0)
			return [];
		query.Mask = layerMask;
		query.Triggers = triggers ? 1 : 0;
		query.Capacity = capacity;
		RayResult* hits;
		int count = Native->Shape(&query, &hits);
		if (count < 0)
			throw new InvalidOperationException("Invalid physics query");
		return new(hits, count);
	}

	// Consume this borrowed span before the next engine call.
	internal static ReadOnlySpan<RayResult> Cast(Ray ray, float distance, int layerMask, bool triggers, RaycastTarget target, int capacity)
	{
		var table = Native;
		var o = ray.Origin;
		var d = ray.Direction;
		if (distance < 0 || d == Vector3.Zero || capacity == 0 || layerMask == 0)
			return [];
		if (!float.IsFinite(o.X + o.Y + o.Z) || !float.IsFinite(d.X + d.Y + d.Z) || float.IsNaN(distance))
		{
			throw new ArgumentException("Expected a finite ray and valid maximum distance.");
		}
		if ((uint)target > 2)
			throw new ArgumentOutOfRangeException(nameof(target));
		distance = MathF.Min(distance, float.MaxValue);
		var query = new RayQuery
		{
			Origin = o,
			Direction = d,
			Distance = distance,
			Mask = layerMask,
			Triggers = triggers ? 1 : 0,
			Target = (int)target,
			Capacity = capacity
		};
		RayResult* hits;
		int count = table->Cast(&query, &hits);
		if (count < 0)
			throw new InvalidOperationException("Invalid physics query");
		return new(hits, count);
	}
}

public static class Physics
{
	public const int IgnoreRaycastLayer = 1 << 2;
	public const int DefaultRaycastLayers = ~IgnoreRaycastLayer;
	public const int AllLayers = ~0;
	public static bool QueriesHitTriggers { get; set; } = true;

	static bool IncludeTriggers(QueryTriggerInteraction mode) => mode switch
	{
		QueryTriggerInteraction.UseGlobal => QueriesHitTriggers,
		QueryTriggerInteraction.Ignore => false,
		QueryTriggerInteraction.Collide => true,
		_ => throw new ArgumentOutOfRangeException(nameof(mode))
	};

	public static bool Raycast(Vector3 origin, Vector3 direction, float maxDistance = float.PositiveInfinity,
		int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal,
		RaycastTarget target = RaycastTarget.Colliders) =>
		Raycast(new Ray(origin, direction), out _, maxDistance, layerMask, queryTriggerInteraction, target);

	public static bool Raycast(Ray ray, float maxDistance = float.PositiveInfinity,
		int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal,
		RaycastTarget target = RaycastTarget.Colliders) =>
		Raycast(ray, out _, maxDistance, layerMask, queryTriggerInteraction, target);

	public static bool Raycast(Vector3 origin, Vector3 direction, out RaycastHit hitInfo, float maxDistance = float.PositiveInfinity,
		int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal,
		RaycastTarget target = RaycastTarget.Colliders) =>
		Raycast(new Ray(origin, direction), out hitInfo, maxDistance, layerMask, queryTriggerInteraction, target);

	public static bool Raycast(Ray ray, out RaycastHit hitInfo, float maxDistance = float.PositiveInfinity,
		int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal,
		RaycastTarget target = RaycastTarget.Colliders)
	{
		var data = Cast(ray, maxDistance, layerMask, IncludeTriggers(queryTriggerInteraction), target, 1);
		hitInfo = data.IsEmpty ? default : new RaycastHit(data[0]);
		return !data.IsEmpty;
	}

	public static RaycastHit[] RaycastAll(Vector3 origin, Vector3 direction, float maxDistance = float.PositiveInfinity,
		int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal,
		RaycastTarget target = RaycastTarget.Colliders) =>
		RaycastAll(new Ray(origin, direction), maxDistance, layerMask, queryTriggerInteraction, target);

	public static RaycastHit[] RaycastAll(Ray ray, float maxDistance = float.PositiveInfinity,
		int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal,
		RaycastTarget target = RaycastTarget.Colliders)
	{
		var data = Cast(ray, maxDistance, layerMask, IncludeTriggers(queryTriggerInteraction), target, int.MaxValue);
		var hits = new RaycastHit[data.Length];
		for (int i = 0; i < data.Length; ++i)
		{
			hits[i] = new(data[i]);
		}
		return hits;
	}

	public static int RaycastNonAlloc(Vector3 origin, Vector3 direction, RaycastHit[] results, float maxDistance = float.PositiveInfinity,
		int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal,
		RaycastTarget target = RaycastTarget.Colliders) =>
		RaycastNonAlloc(new Ray(origin, direction), results, maxDistance, layerMask, queryTriggerInteraction, target);

	public static int RaycastNonAlloc(Ray ray, RaycastHit[] results, float maxDistance = float.PositiveInfinity,
		int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal,
		RaycastTarget target = RaycastTarget.Colliders)
	{
		ArgumentNullException.ThrowIfNull(results);
		var data = Cast(ray, maxDistance, layerMask, IncludeTriggers(queryTriggerInteraction), target, results.Length);
		for (int i = 0; i < data.Length; ++i)
		{
			results[i] = new(data[i]);
		}
		return data.Length;
	}

	public static bool Linecast(Vector3 start, Vector3 end, int layerMask = DefaultRaycastLayers,
		QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders) =>
		Linecast(start, end, out _, layerMask, queryTriggerInteraction, target);

	public static bool Linecast(Vector3 start, Vector3 end, out RaycastHit hitInfo, int layerMask = DefaultRaycastLayers,
		QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal, RaycastTarget target = RaycastTarget.Colliders) =>
		Raycast(start, end - start, out hitInfo, (end - start).Length(), layerMask, queryTriggerInteraction, target);

	static bool First(ReadOnlySpan<RayResult> data, out RaycastHit hitInfo)
	{
		hitInfo = data.IsEmpty ? default : new RaycastHit(data[0]);
		return !data.IsEmpty;
	}

	static RaycastHit[] Copy(ReadOnlySpan<RayResult> data)
	{
		var hits = new RaycastHit[data.Length];
		for (int i = 0; i < data.Length; ++i)
		{
			hits[i] = new(data[i]);
		}
		return hits;
	}

	static Collider[] FindColliders(ReadOnlySpan<RayResult> data) => Copy(data).Select(hit => hit.Collider).ToArray();

	public static bool SphereCast(Vector3 origin, float radius, Vector3 direction, out RaycastHit hitInfo, float maxDistance = float.PositiveInfinity,
		int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal) =>
		First(Sweep(ShapeQuery.Sphere(origin, radius), direction, maxDistance, layerMask, IncludeTriggers(queryTriggerInteraction), 1), out hitInfo);

	public static RaycastHit[] SphereCastAll(Vector3 origin, float radius, Vector3 direction, float maxDistance = float.PositiveInfinity,
		int layerMask = DefaultRaycastLayers, QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal) =>
		Copy(Sweep(ShapeQuery.Sphere(origin, radius), direction, maxDistance, layerMask, IncludeTriggers(queryTriggerInteraction), int.MaxValue));

	public static bool BoxCast(Vector3 center, Vector3 halfExtents, Vector3 direction, out RaycastHit hitInfo, Quaternion? rotation = null,
		float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers,
		QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal) =>
		First(Sweep(ShapeQuery.Box(center, halfExtents, rotation), direction, maxDistance, layerMask, IncludeTriggers(queryTriggerInteraction), 1), out hitInfo);

	public static RaycastHit[] BoxCastAll(Vector3 center, Vector3 halfExtents, Vector3 direction, Quaternion? rotation = null,
		float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers,
		QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal) =>
		Copy(Sweep(ShapeQuery.Box(center, halfExtents, rotation), direction, maxDistance, layerMask, IncludeTriggers(queryTriggerInteraction), int.MaxValue));

	public static bool CapsuleCast(Vector3 point1, Vector3 point2, float radius, Vector3 direction, out RaycastHit hitInfo,
		float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers,
		QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal) =>
		First(Sweep(ShapeQuery.Capsule(point1, point2, radius), direction, maxDistance, layerMask, IncludeTriggers(queryTriggerInteraction), 1), out hitInfo);

	public static RaycastHit[] CapsuleCastAll(Vector3 point1, Vector3 point2, float radius, Vector3 direction,
		float maxDistance = float.PositiveInfinity, int layerMask = DefaultRaycastLayers,
		QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal) =>
		Copy(Sweep(ShapeQuery.Capsule(point1, point2, radius), direction, maxDistance, layerMask, IncludeTriggers(queryTriggerInteraction), int.MaxValue));

	public static Collider[] OverlapSphere(Vector3 center, float radius, int layerMask = AllLayers,
		QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal) =>
		FindColliders(Overlap(ShapeQuery.Sphere(center, radius), layerMask, IncludeTriggers(queryTriggerInteraction), int.MaxValue));

	public static Collider[] OverlapBox(Vector3 center, Vector3 halfExtents, Quaternion? rotation = null, int layerMask = AllLayers,
		QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal) =>
		FindColliders(Overlap(ShapeQuery.Box(center, halfExtents, rotation), layerMask, IncludeTriggers(queryTriggerInteraction), int.MaxValue));

	public static Collider[] OverlapCapsule(Vector3 point1, Vector3 point2, float radius, int layerMask = AllLayers,
		QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal) =>
		FindColliders(Overlap(ShapeQuery.Capsule(point1, point2, radius), layerMask, IncludeTriggers(queryTriggerInteraction), int.MaxValue));

	public static bool CheckSphere(Vector3 center, float radius, int layerMask = DefaultRaycastLayers,
		QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal) =>
		!Overlap(ShapeQuery.Sphere(center, radius), layerMask, IncludeTriggers(queryTriggerInteraction), 1).IsEmpty;

	public static bool CheckBox(Vector3 center, Vector3 halfExtents, Quaternion? rotation = null, int layerMask = DefaultRaycastLayers,
		QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal) =>
		!Overlap(ShapeQuery.Box(center, halfExtents, rotation), layerMask, IncludeTriggers(queryTriggerInteraction), 1).IsEmpty;

	public static bool CheckCapsule(Vector3 point1, Vector3 point2, float radius, int layerMask = DefaultRaycastLayers,
		QueryTriggerInteraction queryTriggerInteraction = QueryTriggerInteraction.UseGlobal) =>
		!Overlap(ShapeQuery.Capsule(point1, point2, radius), layerMask, IncludeTriggers(queryTriggerInteraction), 1).IsEmpty;

	[Usage("Metres per second squared. Project Settings sets the starting value, and changes last until Play ends.")]
	public static Vector3 Gravity { get => Call("gravity").Deserialize<Vector3>(); set => Call("gravity", value: JsonSerializer.SerializeToNode(value)); }

	[Usage("Changes last until Play ends.")]
	public static void IgnoreLayerCollision(int layer1, int layer2, bool ignore = true) => Call("ignoreLayers", value: new JsonArray(layer1, layer2, ignore));
	public static bool GetIgnoreLayerCollision(int layer1, int layer2) => (bool)Call("ignoreLayers", value: new JsonArray(layer1, layer2));
}
