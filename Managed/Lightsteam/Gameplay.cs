using System.Text.Json;
using System.Text.Json.Nodes;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

[AttributeUsage(AttributeTargets.Class)]
public sealed class SceneIconAttribute(string path) : Attribute
{
	public string Path => path;
}

[AttributeUsage(AttributeTargets.Field)] public sealed class HeaderAttribute(string text) : Attribute { public string Text => text; }
[AttributeUsage(AttributeTargets.Field)] public sealed class TooltipAttribute(string text) : Attribute { public string Text => text; }
[AttributeUsage(AttributeTargets.Field)] public sealed class RangeAttribute(double min, double max) : Attribute { public double Min => min; public double Max => max; }
[AttributeUsage(AttributeTargets.Field)] public sealed class SerializeFieldAttribute : Attribute;
[AttributeUsage(AttributeTargets.Field)] public sealed class HideInInspectorAttribute : Attribute;
[AttributeUsage(AttributeTargets.All)] public sealed class UsageAttribute(string text) : Attribute { public string Text => text; }

public readonly partial record struct Vector2(float X, float Y)
{
	public static Vector2 operator +(Vector2 a, Vector2 b) => new(a.X + b.X, a.Y + b.Y);
	public static Vector2 operator -(Vector2 a, Vector2 b) => new(a.X - b.X, a.Y - b.Y);
	public static Vector2 operator *(Vector2 a, float b) => new(a.X * b, a.Y * b);
}
public readonly partial record struct Vector3(float X, float Y, float Z)
{
	public static Vector3 Forward => new(0, 0, 1);
	public static Vector3 Up => new(0, 1, 0);
	public static Vector3 Right => new(1, 0, 0);
	public static Vector3 Zero => default;
	public static Vector3 operator +(Vector3 a, Vector3 b) => new(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
	public static Vector3 operator -(Vector3 a, Vector3 b) => new(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
	public static Vector3 operator *(Vector3 a, float b) => new(a.X * b, a.Y * b, a.Z * b);
	public static Vector3 operator *(float b, Vector3 a) => a * b;
	public static Vector3 operator /(Vector3 a, float b) => a * (1 / b);
	public float Length() => MathF.Sqrt(Dot(this, this));
	public Vector3 Normalized() => Length() is > 0 and var length ? this / length : default;
	public static float Dot(Vector3 a, Vector3 b) => a.X * b.X + a.Y * b.Y + a.Z * b.Z;
	public static Vector3 Cross(Vector3 a, Vector3 b) => new(a.Y * b.Z - a.Z * b.Y, a.Z * b.X - a.X * b.Z, a.X * b.Y - a.Y * b.X);
}
public readonly partial record struct Vector4(float X, float Y, float Z, float W);
public readonly partial record struct Quaternion(float X, float Y, float Z, float W)
{
	public static Quaternion Identity => new(0, 0, 0, 1);
	public static Quaternion AngleAxis(float degrees, Vector3 axis)
	{
		if (axis == Vector3.Zero)
			return Identity;
		float a = degrees * MathF.PI / 360;
		var v = axis.Normalized() * MathF.Sin(a);
		return new(v.X, v.Y, v.Z, MathF.Cos(a));
	}
	public static Quaternion operator *(Quaternion a, Quaternion b)
	{
		var q = new System.Numerics.Quaternion(a.X, a.Y, a.Z, a.W) * new System.Numerics.Quaternion(b.X, b.Y, b.Z, b.W);
		return new(q.X, q.Y, q.Z, q.W);
	}
}
public readonly partial record struct Color(float R, float G, float B, float A = 1);
public static partial class Mathf
{
	public static float Clamp(float x, float min, float max) => Math.Clamp(x, min, max);
	public static float Lerp(float a, float b, float t) => a + (b - a) * t;
}

public abstract partial class Component
{
	internal GameObject owner;
	internal string Kind => this is Behaviour ? "Script" : GetType().Name;
	internal string token;
	public GameObject gameObject => IsValid ? owner : throw new ObjectDisposedException(Kind);
	public Transform transform => this is Behaviour { removed: false } && owner != null ? owner.transform : gameObject.transform;
	public virtual bool enabled
	{
		get => gameObject.Read<bool>("enabled", Kind);
		set => gameObject.Write("enabled", value, Kind);
	}
}

public abstract partial class Behaviour : Component
{
	internal Action update, fixedUpdate, worldUpdate, worldLateUpdate, lateUpdate;
	internal bool pendingAwake, removed, on, active, started, failed, hasGizmos, gizmoFailed, hasGameGizmos, gameGizmoFailed;
	public string InstanceId { get; internal set; }
	public override bool enabled
	{
		get { _ = gameObject; return on; }
		set { _ = gameObject; on = value; }
	}
	public virtual void Awake() { }
	public virtual void OnEnable() { }
	public virtual void Start() { }
	public virtual void FixedUpdate() { }
	public virtual void Update() { }
	public virtual void WorldUpdate() { }
	public virtual void WorldLateUpdate() { }
	public virtual void LateUpdate() { }
	public virtual void OnDrawGizmos() { }
	public virtual void OnDrawGizmosSelected() { }
	public virtual void OnDrawGameGizmos() { }
	public virtual void OnDisable() { }
	public virtual void OnDestroy() { }
	public virtual void OnApplicationQuit() { }
}

[Usage("Valid only in the owning scene on the engine thread. Structural edits commit after LateUpdate.")]
public sealed partial class GameObject
{
	internal GameObject(string id) { Id = id; }
	readonly long generation = Session.Generation;
	public string Id { get; }
	internal void Check()
	{
		if (!IsValid)
		{
			throw new ObjectDisposedException("GameObject " + Id);
		}
	}
	internal T Read<T>(string op, string key = "") { Check(); return Call(op, Id, key).Deserialize<T>(); }
	internal void Write<T>(string op, T value, string key = "")
	{
		Check();
		var data = JsonSerializer.SerializeToNode(value);
		if (!Session.StageTransform(Id, op, data))
			Call(op, Id, key, data);
	}
	internal static GameObject From(string id) => string.IsNullOrEmpty(id) ? null : new(id);
	public static GameObject Create(string name = "GameObject") => From((string)Call("create", "", name));
	public static GameObject Find(string name) => From((string)Call("find", "", name));
	public static GameObject FindById(string id) => (bool)Call("exists", id) ? From(id) : null;
	public void Destroy() { Check(); Call("destroy", Id); }
	public bool Active { get => Read<bool>("active"); set => Write("active", value); }
	public string Name { get => Read<string>("name"); set => Write("name", value); }
	public GameObject Parent
	{
		get => From(Read<string>("parent"));
		set { value?.Check(); Write("parent", value?.Id ?? ""); }
	}
	public GameObject[] Children { get { Check(); return ObjectList("children", Id); } }
	Transform cachedTransform;
	public Transform transform { get { Check(); return (Transform)Resolve(typeof(Transform)); } }
	public T GetComponent<T>() where T : Component => typeof(T) == typeof(Transform) ? (T)(Component)transform : GetComponents<T>().FirstOrDefault();
	public T[] GetComponents<T>() where T : Component
	{
		Check();
		if (typeof(T) == typeof(Component))
		{
			var components = new List<Component>();
			foreach (var t in NativeTypes)
			{
				if (Resolve(t) is Component native)
					components.Add(native);
			}
			components.AddRange(GetComponents<Behaviour>());
			components.AddRange(Entries.All(this, typeof(Collider)));
			components.AddRange(Entries.All(this, typeof(Joint)));
			components.AddRange(Entries.All(this, typeof(AudioSource)));
			return components.Cast<T>().ToArray();
		}
		if (Entries.Contains(typeof(T)))
			return Entries.All(this, typeof(T)).Cast<T>().ToArray();
		if (typeof(Behaviour).IsAssignableFrom(typeof(T)))
		{
			return Session.Live.Where(b => b.owner.Id == Id).OfType<T>().ToArray();
		}
		return Resolve(typeof(T)) is T c ? [c] : [];
	}
	internal static readonly Type[] NativeTypes = [typeof(Transform), typeof(MeshRenderer), typeof(Camera), typeof(Light), typeof(Rigidbody),
		typeof(AudioListener), typeof(MusicPlayer), typeof(Animator), typeof(Director), typeof(ParticleEmitter),
		typeof(UI.Canvas),
		typeof(UI.CanvasScaler),
		typeof(UI.RectTransform),
		typeof(UI.CanvasGroup),
		typeof(UI.RectMask),
		typeof(UI.Mask),
		typeof(UI.Image),
		typeof(UI.Text),
		typeof(UI.Shape),
		typeof(UI.Outline),
		typeof(UI.Shadow),
		typeof(UI.Gradient),
		typeof(UI.Button),
		typeof(UI.Toggle),
		typeof(UI.ToggleGroup),
		typeof(UI.Slider),
		typeof(UI.ProgressBar),
		typeof(UI.Scrollbar),
		typeof(UI.ScrollView),
		typeof(UI.InputField),
		typeof(UI.Dropdown),
		typeof(UI.Tooltip),
		typeof(UI.Draggable),
		typeof(UI.DropTarget),
		typeof(UI.LayoutGroup),
		typeof(UI.GridLayoutGroup),
		typeof(UI.LayoutElement),
		typeof(UI.ContentSizeFitter),
		typeof(UI.AspectRatioFitter),
		typeof(UI.SafeArea),
		typeof(UI.Billboard),
		typeof(UI.WorldAnchor),
		typeof(UI.UISurface),
		typeof(UI.DistanceScaler),
		typeof(UI.ListView)];
	internal Component Resolve(Type t)
	{
		if (Entries.Contains(t))
			return Entries.All(this, t).FirstOrDefault();
		if (!NativeTypes.Contains(t))
			return null;
		if (t == typeof(Transform) && cachedTransform != null)
			return cachedTransform;
		var token = (string)Call("componentId", Id, t.Name);
		if (string.IsNullOrEmpty(token))
			return null;
		var c = (Component)Activator.CreateInstance(t);
		c.owner = this;
		c.token = token;
		if (c is Transform spatial)
			cachedTransform = spatial;
		return c;
	}
}

[Usage("Right +X, up +Y, forward +Z. Position in metres. Every node uses local EulerAngles in degrees, applied Z then X then Y as in Quaternion.Euler.")]
public sealed partial class Transform : Component
{
	unsafe T Read<T>(int property, string op) where T : unmanaged
	{
		if (Session.Preview)
			return gameObject.Read<T>(op);
		T result = default;
		if (owner == null || Native->Pose(owner.Handle, property, 0, (float*)&result) != 1)
		{
			throw new ObjectDisposedException(nameof(Transform));
		}
		return result;
	}
	unsafe void Write<T>(int property, string op, T value) where T : unmanaged
	{
		if (Session.Preview)
		{
			gameObject.Write(op, value);
			return;
		}
		var data = (float*)&value;
		for (int i = 0; i < sizeof(T) / sizeof(float); i++)
		{
			if (!float.IsFinite(data[i]))
				throw new ArgumentException("Expected a finite transform.");
		}
		switch (owner == null ? 0 : Native->Pose(owner.Handle, property, 1, data))
		{
			case 1:
				return;
			case -1:
				throw new InvalidOperationException("Singular parent transform");
			case -2:
				throw new InvalidOperationException("Zero rotation");
			default:
				throw new ObjectDisposedException(nameof(Transform));
		}
	}
	public Matrix4x4 LocalToWorldMatrix => Session.Preview ? Matrix4x4.Read(Call("localToWorld", gameObject.Id)) :
		Matrix4x4.FromNative(Read<System.Numerics.Matrix4x4>(6, "localToWorld"));
	public Vector3 LocalPosition { get => Read<Vector3>(0, "position"); set => Write(0, "position", value); }
	public Vector3 EulerAngles { get => Read<Vector3>(1, "euler"); set => Write(1, "euler", value); }
	public Vector3 LocalScale { get => Read<Vector3>(2, "scale"); set => Write(2, "scale", value); }
	public Vector3 Position { get => Read<Vector3>(3, "world"); set => Write(3, "world", value); }
	public Quaternion LocalRotation { get => Read<Quaternion>(4, "rotation"); set => Write(4, "rotation", value); }
	public Quaternion Rotation { get => Read<Quaternion>(5, "orientation"); set => Write(5, "orientation", value); }
	public void Translate(Vector3 delta) => Position += delta;
	public void Rotate(Vector3 degrees) => EulerAngles += degrees;
}
[Usage("Cameras look along local +Z, with +X to the right. Use transform.LookAt for a world target.")]
public sealed partial class Camera : Component
{
	public static Camera Main => Call("mainCamera") is JsonArray pair ? new Camera { owner = new GameObject((string)pair[0]), token = (string)pair[1] } : null;
	public void MakeMain() => Call("camera", gameObject.Id);
	[Usage("Vertical degrees, 1 to 179")]
	public float FieldOfView { get => gameObject.Read<float>("fov"); set => gameObject.Write("fov", value); }
}
public partial class Resource
{
	internal Resource(string id) { Id = id; }
	public string Id { get; }
	// Two references to the same asset are equal, even from different calls.
	public override bool Equals(object other) => other is Resource resource && resource.Id == Id;
	public override int GetHashCode() => Id.GetHashCode();
	public static bool operator ==(Resource a, Resource b) => a is null ? b is null : a.Equals(b);
	public static bool operator !=(Resource a, Resource b) => !(a == b);
	public static Resource Find(string id) => FromType(id, (int)Call("resource", id));
	internal static Resource FromType(string id, int type) => type switch
	{
		-1 => null, 0 => new Texture(id), 1 => new Mesh(id), 4 => new Shader(id), 5 => new Material(id),
		11 => new Prefab(id), 12 => new Skybox(id), 13 => new RenderTexture(id), 19 => new AudioClip(id),
		20 => new AudioPlaylist(id), 22 => new PostProcessingProfile(id), _ => new Resource(id)
	};
}
public sealed class Mesh : Resource
{
	internal Mesh(string id) : base(id) { }
	public static new Mesh Find(string id) => Resource.Find(id) as Mesh;
}
public class Texture : Resource
{
	internal Texture(string id) : base(id) { }
	public static new Texture Find(string id) => Resource.Find(id) as Texture;
}

[Usage("SDL physical scancodes")]
public enum Key
{
	A = 4, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
	D1 = 30, D2, D3, D4, D5, D6, D7, D8, D9, D0, Enter, Escape, Backspace, Tab, Space,
	Minus, Equals, LeftBracket, RightBracket, Backslash, Semicolon = 51, Apostrophe, Grave, Comma, Period, Slash, CapsLock,
	F1 = 58, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12, PrintScreen, ScrollLock, Pause, Insert, Home, PageUp, Delete, End, PageDown, Right, Left, Down, Up,
	LeftControl = 224, LeftShift, LeftAlt, LeftGui, RightControl, RightShift, RightAlt, RightGui
}
public enum MouseButton { Left = 1, Middle, Right, X1, X2 }
[Usage("Only the focused Game view receives input in the editor. Pointer values in window pixels.")]
public static partial class Input
{
	static int State(Key key) => Button((int)key, false);
	static int State(MouseButton key) => Button((int)key, true);
	public static bool GetKey(Key key) => State(key) is 1 or 2;
	public static bool GetKeyDown(Key key) => State(key) == 1;
	public static bool GetKeyUp(Key key) => State(key) == 3;
	public static bool GetMouseButton(MouseButton b) => State(b) is 1 or 2;
	public static bool GetMouseButtonDown(MouseButton b) => State(b) == 1;
	public static bool GetMouseButtonUp(MouseButton b) => State(b) == 3;
	public static Vector2 MousePosition => Mouse(false);
	public static Vector2 MouseDelta => Mouse(true);
	public static float Wheel => WheelDelta;
}
[Usage("Unscaled session seconds. Use for menus, input and cameras in Update, including during world pause.")]
public static class GameTime
{
	public static double Elapsed { get; internal set; }
	public static float DeltaTime { get; internal set; }
	public static int FrameCount => FrameNumber;
	public static bool IsPaused => (bool)Call("player", "", "paused");
}

[Usage("Simulation seconds shared with physics. Scale changes take effect next frame. WorldUpdate stops at zero speed.")]
public static class WorldTime
{
	public const float FixedDeltaTime = 1f / 60;
	public static double Elapsed { get; internal set; }
	public static float DeltaTime { get; internal set; }
	public static int FrameCount { get; internal set; }
	public static long FixedStepCount { get; internal set; }
	public static double DroppedTime { get; internal set; }
	public static bool IsPaused => Scale == 0;
	public static float Scale
	{
		get => (float)Call("time");
		set
		{
			if (!float.IsFinite(value)) throw new ArgumentOutOfRangeException(nameof(value));
			Call("time", "", "", value);
		}
	}

	public static void Pause() => Scale = 0;
	public static void Resume() => Call("time", "", "resume", true);
}

public static partial class Scene
{
	public static string Current => (string)Call("scene");
	public static void Load(string name) => Call("load", "", name);
	public static void Load(int index) => Call("load", "", "", index);
}
public static partial class Debug
{
	public static void Log(object value) => Call("log", "", "info", value?.ToString() ?? "null");
	public static void Success(object value) => Call("log", "", "success", value?.ToString() ?? "null");
	public static void Print(object value) => Call("log", "", "print", value?.ToString() ?? "null");
	public static void Warning(object value) => Call("log", "", "warning", value?.ToString() ?? "null");
	public static void Error(object value) => Call("log", "", "error", value?.ToString() ?? "null");
}
