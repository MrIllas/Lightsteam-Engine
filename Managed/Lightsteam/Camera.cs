using System.Text.Json;
using System.Text.Json.Nodes;

namespace Lightsteam;

public enum CameraDebugView { Shaded, Depth, Normals, LightClusters, ShadowTiles, Occlusion, IndirectDiffuse }
public enum TexelProbeStatus { Disabled, NoDepth, Unsupported, NoStaticMeshes, Captured, Reused }
public enum PolyxReveal { Off, Target, Blocker }
public enum PolyxSnap { Automatic, Self, Parent, Root, Off }
public enum CameraProjection { Perspective, Orthographic }
public enum CameraAspect { Automatic, Widescreen16x9, Widescreen16x10, Standard4x3, Ultrawide21x9, Square, Custom }
public enum CameraClearFlags { SolidColor, Skybox, DepthOnly, DontClear }
public enum CameraRenderMode { MainOnly, Always, RenderTexture }

public sealed class RenderTexture : Texture
{
	internal RenderTexture(string id) : base(id) { }
	public static new RenderTexture Find(string id) => Resource.Find(id) as RenderTexture;
	[Usage("A project shader with #pragma generate. A generated texture owns its output. Set null to return it to cameras and UI.")]
	public Shader Generator
	{
		get => (string)NativeBridge.Call("renderTexture", Id, "generator") is { Length: > 0 } id ? new Shader(id) : null;
		set => NativeBridge.Call("renderTexture", Id, "generator", value?.Id ?? "");
	}
	[Usage("Finite scalar passed to the generator. A change requests a refresh even in Manual mode. Play overrides reset on Stop.")]
	public float Parameter
	{
		get => (float)NativeBridge.Call("renderTexture", Id, "parameter");
		set => NativeBridge.Call("renderTexture", Id, "parameter", value);
	}
}

public sealed class Skybox : Resource
{
	internal Skybox(string id) : base(id) { }
	public static new Skybox Find(string id) => Resource.Find(id) as Skybox;
	JsonNode Setting(string name, JsonNode value = null) => NativeBridge.Call("skybox", Id, name, value);
	public float IrradianceIntensity { get => (float)Setting("irradianceIntensity"); set => Setting("irradianceIntensity", value); }
	public float SpecularIntensity { get => (float)Setting("specularIntensity"); set => Setting("specularIntensity", value); }
	public float PrimaryProbeIntensity { get => (float)Setting("primaryIntensity"); set => Setting("primaryIntensity", value); }
	public float SecondaryProbeIntensity { get => (float)Setting("secondaryIntensity"); set => Setting("secondaryIntensity", value); }
}

public sealed partial class Camera
{
	JsonNode Setting(string name, JsonNode value = null) => Query("setting." + name, value);
	[Usage("Draw the scene's post-processing effects through this camera. On by default. See the PostProcessing class for the effects.")]
	public bool PostProcessing { get => (bool)Setting("postProcessing"); set => Setting("postProcessing", value); }
	[Usage("Use this camera's sky and daylight, without fog, instead of the scene's Lighting asset.")]
	public bool OverrideEnvironment { get => (bool)Setting("overrideEnvironment"); set => Setting("overrideEnvironment", value); }
	public bool PhysicalCamera { get => (bool)Setting("physicalCamera"); set => Setting("physicalCamera", value); }
	public float Aperture { get => (float)Setting("aperture"); set => Setting("aperture", value); }
	public float ShutterSeconds { get => (float)Setting("shutterSeconds"); set => Setting("shutterSeconds", value); }
	public float ISO { get => (float)Setting("iso"); set => Setting("iso", value); }
	public float EV100 => System.MathF.Log2(Aperture * Aperture * 100f / (ShutterSeconds * ISO));
	public bool AutoExposureActive => (bool)Query("autoExposureActive");
	public float Daylight { get => (float)Setting("daylight"); set => Setting("daylight", value); }
	public bool TemporalActive => (bool)Query("temporalActive");
	public bool MotionActive => (bool)Query("motionActive");
	public bool LutActive => (bool)Query("lutActive");
	public bool DepthOfFieldActive => (bool)Query("depthOfFieldActive");
	public bool DynamicActive => (bool)Query("dynamicActive");
	public void ResetMotion() => Query("resetMotion");
	public bool OcclusionActive => (bool)Query("occlusionActive");
	public bool EffectiveFxaa => (bool)Query("effectiveFxaa");
	public CameraDebugView DebugView { get => (CameraDebugView)(int)Setting("debugView"); set => Setting("debugView", (int)value); }
	public void ResetExposure() => Query("resetExposure");
	public int EffectiveSamples => (int)Query("effectiveSamples");
	JsonNode PolyxSetting(string name, JsonNode value = null) => Query("polyx." + name, value);
	public float PixelZoom { get => (float)PolyxSetting("pixelZoom"); set => PolyxSetting("pixelZoom", value); }
	[Usage("Snap motion and the orthographic lens to the pixel grid for this Polyx camera. On by default and independent of texel splatting.")]
	public bool PixelSnapping { get => (bool)PolyxSetting("pixelSnapping"); set => PolyxSetting("pixelSnapping", value); }
	public bool SmoothPan { get => (bool)PolyxSetting("smoothPan"); set => PolyxSetting("smoothPan", value); }
	public bool SnapDuringTurns { get => (bool)PolyxSetting("snapDuringTurns"); set => PolyxSetting("snapDuringTurns", value); }
	public float WallFade { get => (float)PolyxSetting("wallFade"); set => PolyxSetting("wallFade", value); }
	public int RevealMask { get => (int)PolyxSetting("revealMask"); set => PolyxSetting("revealMask", value); }
	public int WallMask { get => (int)PolyxSetting("wallMask"); set => PolyxSetting("wallMask", value); }
	public int PoseRate { get => (int)PolyxSetting("poseRate"); set => PolyxSetting("poseRate", value); }
	[Usage("On by default for both Polyx projections. Orthographic views keep snapping and Smooth Pan. Perspective views use full resolution.")]
	public bool TexelSplatting { get => (bool)PolyxSetting("texelSplatting"); set => PolyxSetting("texelSplatting", value); }
	public bool StandardStackFallback => (bool)Query("standardStack");
	public TexelProbeStatus ProbeStatus => (TexelProbeStatus)(int)Query("probeStatus");
	public Vector3 ProbeOrigin => Query("probeOrigin").Deserialize<Vector3>();
	public float WorldUnitsPerPixel => (float)Query("pixelSize");
	public float PixelScale => (float)Query("pixelScale");
	public Rect RasterCropUV => ReadRect(Query("crop"));
	public bool GridSnapped => (bool)Query("gridSnapped");
	public bool ReducedResolution => (bool)Query("reducedResolution");
	public int LogicalWidth => (int)Query("logicalWidth");
	public int LogicalHeight => (int)Query("logicalHeight");
	public int RasterWidth => (int)Query("rasterWidth");
	public int RasterHeight => (int)Query("rasterHeight");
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
	public Rect ContentRect => ReadRect(Query("contentRect"));
	public bool ContainsScreenPoint(Vector2 point) => ContentRect.Contains(point);
	public Vector2 ScreenToViewportPoint(Vector2 point)
	{
		var r = ContentRect;
		return new((point.X - r.X) / r.Width, (point.Y - r.Y) / r.Height);
	}
	public Vector2 ViewportToScreenPoint(Vector2 point)
	{
		var r = ContentRect;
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
	[Usage("Request the next rendered mesh at a screen point. A new request replaces the previous one. Returns false outside the camera or for an inactive view.")]
	public bool RequestVisualPick(Vector2 screenPoint) =>
		(bool)Query("requestVisualPick", new JsonArray(screenPoint.X, screenPoint.Y));

	[Usage("Consume one completed visual pick. Returns false while pending, or true with a null hit for a miss.")]
	public bool TryGetVisualPick(out GameObject hit)
	{
		var id = (string)Query("pollVisualPick");
		hit = string.IsNullOrEmpty(id) ? null : GameObject.FindById(id);
		return id != null;
	}

	public void Render() => Query("render");
}
