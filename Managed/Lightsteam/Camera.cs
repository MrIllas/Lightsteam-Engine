using System.Text.Json.Nodes;

namespace Lightsteam;

public enum CameraProjection { Perspective, Orthographic }
public enum CameraAspect { Automatic, Widescreen16x9, Widescreen16x10, Standard4x3, Ultrawide21x9, Square, Custom }
public enum CameraClearFlags { SolidColor, Skybox, DepthOnly, DontClear }
public enum CameraRenderMode { MainOnly, Always, RenderTexture }

public sealed class RenderTexture : Texture
{
	internal RenderTexture(string id) : base(id) { }
	public static new RenderTexture Find(string id) => Resource.Find(id) as RenderTexture;
}

public sealed class Skybox : Resource
{
	internal Skybox(string id) : base(id) { }
	public static new Skybox Find(string id) => Resource.Find(id) as Skybox;
}

public sealed partial class Camera
{
	JsonNode Setting(string name, JsonNode value = null) => Query("setting." + name, value);
	public CameraProjection Projection { get => (CameraProjection)(int)Setting("projection"); set => Setting("projection", (int)value); }
	public bool Orthographic
	{
		get => Projection == CameraProjection.Orthographic;
		set => Projection = value ? CameraProjection.Orthographic : CameraProjection.Perspective;
	}
	public float OrthographicSize { get => (float)Setting("orthographicSize"); set => Setting("orthographicSize", value); }
	public CameraAspect AspectMode { get => (CameraAspect)(int)Setting("aspectMode"); set => Setting("aspectMode", (int)value); }
	public float CustomAspect { get => (float)Setting("customAspect"); set => Setting("customAspect", value); }
	public CameraClearFlags ClearFlags { get => (CameraClearFlags)(int)Setting("clearFlags"); set => Setting("clearFlags", (int)value); }
	public CameraRenderMode RenderMode { get => (CameraRenderMode)(int)Setting("renderMode"); set => Setting("renderMode", (int)value); }
	public float Depth { get => (float)Setting("depth"); set => Setting("depth", value); }
	public int CullingMask { get => (int)Setting("cullingMask"); set => Setting("cullingMask", value); }
	public bool FrustumCulling { get => (bool)Setting("frustumCulling"); set => Setting("frustumCulling", value); }
	public Skybox Skybox
	{
		get => (string)Setting("skybox") is { Length: > 0 } id ? Skybox.Find(id) : null;
		set => Setting("skybox", value?.Id ?? "");
	}
	public RenderTexture TargetTexture
	{
		get => (string)Setting("targetTexture") is { Length: > 0 } id ? RenderTexture.Find(id) : null;
		set => Setting("targetTexture", value?.Id ?? "");
	}
	public Color BackgroundColor
	{
		get
		{
			var c = Setting("background");
			return new((float)c[0], (float)c[1], (float)c[2], (float)c[3]);
		}
		set => Setting("background", new JsonArray(value.R, value.G, value.B, value.A));
	}
	static Rect ReadRect(JsonNode r) => new((float)r[0], (float)r[1], (float)r[2], (float)r[3]);
	public Rect ViewportRect
	{
		get => ReadRect(Setting("viewport"));
		set => Setting("viewport", new JsonArray(value.X, value.Y, value.Width, value.Height));
	}
	public Rect PixelRect => ReadRect(Query("pixelRect"));
	public bool ContainsScreenPoint(Vector2 point) => PixelRect.Contains(point);
	public Vector2 ScreenToViewportPoint(Vector2 point)
	{
		var r = PixelRect;
		return new((point.X - r.X) / r.Width, (point.Y - r.Y) / r.Height);
	}
	public Vector2 ViewportToScreenPoint(Vector2 point)
	{
		var r = PixelRect;
		return new(r.X + point.X * r.Width, r.Y + point.Y * r.Height);
	}
	public Ray ViewportPointToRay(Vector2 point) => ScreenPointToRay(ViewportToScreenPoint(point));
	public Vector3 WorldToViewportPoint(Vector3 world)
	{
		var p = WorldToScreenPoint(world);
		var v = ScreenToViewportPoint(new(p.X, p.Y));
		return new(v.X, v.Y, p.Z);
	}
	public Vector3 ViewportToWorldPoint(Vector3 point) => ScreenToWorldPoint(ViewportToScreenPoint(new(point.X, point.Y)), point.Z);
	public void Render() => Query("render");
}
