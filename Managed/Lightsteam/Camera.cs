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

public sealed class PostProcessingProfile : Resource
{
	internal PostProcessingProfile(string id) : base(id) { }
	public static new PostProcessingProfile Find(string id) => Resource.Find(id) as PostProcessingProfile;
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

public sealed record GradingVolume(Vector3 Center, float Radius = 5, float BlendDistance = 2, float Weight = 1,
	float Exposure = 0, float Temperature = 0, float Tint = 0, float Contrast = 1, float Saturation = 1, float LocalExposure = 0);

public sealed partial class Camera
{
	JsonNode Setting(string name, JsonNode value = null) => Query("setting." + name, value);
	[Usage("Use this post-processing asset instead of the active graphics profile default.")]
	public PostProcessingProfile PostProcessing
	{
		get => (string)Setting("profileAsset") is { Length: > 0 } id ? PostProcessingProfile.Find(id) : null;
		set => Setting("profileAsset", value?.Id ?? "");
	}
	[Usage("Use this camera's sky, daylight and fog instead of the scene's Lighting asset.")]
	public bool OverrideEnvironment { get => (bool)Setting("overrideEnvironment"); set => Setting("overrideEnvironment", value); }
	[Usage("Replace shared grading, ink, palette and effects with this camera's settings.")]
	public bool OverridePost { get => (bool)Setting("overridePost"); set => Setting("overridePost", value); }
	public bool AutoExposure { get => (bool)Setting("autoExposure"); set => Setting("autoExposure", value); }
	public bool PhysicalCamera { get => (bool)Setting("physicalCamera"); set => Setting("physicalCamera", value); }
	public float Aperture { get => (float)Setting("aperture"); set => Setting("aperture", value); }
	public float ShutterSeconds { get => (float)Setting("shutterSeconds"); set => Setting("shutterSeconds", value); }
	public float ISO { get => (float)Setting("iso"); set => Setting("iso", value); }
	public float EV100 => System.MathF.Log2(Aperture * Aperture * 100f / (ShutterSeconds * ISO));
	public float AdaptationRate { get => (float)Setting("adaptationRate"); set => Setting("adaptationRate", value); }
	public bool AutoExposureActive => (bool)Query("autoExposureActive");
	public float Daylight { get => (float)Setting("daylight"); set => Setting("daylight", value); }
	public float LocalExposure { get => (float)Setting("localExposure"); set => Setting("localExposure", value); }
	public float DepthOfField { get => (float)Setting("depthOfField"); set => Setting("depthOfField", value); }
	public float FocusDistance { get => (float)Setting("focusDistance"); set => Setting("focusDistance", value); }
	public float MotionBlur { get => (float)Setting("motionBlur"); set => Setting("motionBlur", value); }
	public float Grain { get => (float)Setting("grain"); set => Setting("grain", value); }
	public float LensDistortion { get => (float)Setting("lensDistortion"); set => Setting("lensDistortion", value); }
	public float ChromaticAberration { get => (float)Setting("chromaticAberration"); set => Setting("chromaticAberration", value); }
	public float LutStrength { get => (float)Setting("lutStrength"); set => Setting("lutStrength", value); }
	public bool TemporalActive => (bool)Query("temporalActive");
	public bool MotionActive => (bool)Query("motionActive");
	public bool LutActive => (bool)Query("lutActive");
	public bool DepthOfFieldActive => (bool)Query("depthOfFieldActive");
	public bool DynamicActive => (bool)Query("dynamicActive");
	public void ResetMotion() => Query("resetMotion");
	public Color Lift { get => ReadRgb(Setting("lift")); set => Setting("lift", WriteRgb(value)); }
	public Color Gamma { get => ReadRgb(Setting("gamma")); set => Setting("gamma", WriteRgb(value)); }
	public Color Gain { get => ReadRgb(Setting("gain")); set => Setting("gain", WriteRgb(value)); }
	public Texture GradingLut
	{
		get => (string)Setting("gradingLut") is { Length: > 0 } id ? Texture.Find(id) : null;
		set => Setting("gradingLut", value?.Id ?? "");
	}
	public GradingVolume[] GradingVolumes
	{
		get
		{
			var entries = Setting("gradingVolumes").AsArray();
			var result = new GradingVolume[entries.Count];
			for (int i = 0; i < entries.Count; ++i)
			{
				var v = entries[i];
				var center = v["center"];
				result[i] = new GradingVolume(new Vector3((float)center[0], (float)center[1], (float)center[2]),
					(float)v["radius"], (float)v["blendDistance"], (float)v["weight"], (float)v["exposure"],
					(float)v["temperature"], (float)v["tint"], (float)v["contrast"], (float)v["saturation"], (float)v["localExposure"]);
			}
			return result;
		}
		set
		{
			var entries = new JsonArray();
			foreach (var v in value ?? System.Array.Empty<GradingVolume>())
			{
				entries.Add(new JsonObject
				{
					["center"] = new JsonArray(v.Center.X, v.Center.Y, v.Center.Z),
					["radius"] = v.Radius, ["blendDistance"] = v.BlendDistance, ["weight"] = v.Weight,
					["exposure"] = v.Exposure, ["temperature"] = v.Temperature, ["tint"] = v.Tint,
					["contrast"] = v.Contrast, ["saturation"] = v.Saturation, ["localExposure"] = v.LocalExposure
				});
			}
			Setting("gradingVolumes", entries);
		}
	}
	public bool OcclusionActive => (bool)Query("occlusionActive");
	public bool EffectiveFxaa => (bool)Query("effectiveFxaa");
	public CameraDebugView DebugView { get => (CameraDebugView)(int)Setting("debugView"); set => Setting("debugView", (int)value); }
	public float Temperature { get => (float)Setting("temperature"); set => Setting("temperature", value); }
	public float Tint { get => (float)Setting("tint"); set => Setting("tint", value); }
	public float FogDensity { get => (float)Setting("fogDensity"); set => Setting("fogDensity", value); }
	public float FogHeight { get => (float)Setting("fogHeight"); set => Setting("fogHeight", value); }
	public float FogFalloff { get => (float)Setting("fogFalloff"); set => Setting("fogFalloff", value); }
	public Color FogColor { get => ReadRgb(Setting("fogColor")); set => Setting("fogColor", WriteRgb(value)); }
	public void ResetExposure() => Query("resetExposure");
	public float Exposure { get => (float)Setting("exposure"); set => Setting("exposure", value); }
	public bool ToneMap { get => (bool)Setting("toneMap"); set => Setting("toneMap", value); }
	public int EffectiveSamples => (int)Query("effectiveSamples");
	public float Bloom { get => (float)Setting("bloom"); set => Setting("bloom", value); }
	public float BloomThreshold { get => (float)Setting("bloomThreshold"); set => Setting("bloomThreshold", value); }
	public float Saturation { get => (float)Setting("saturation"); set => Setting("saturation", value); }
	public float Contrast { get => (float)Setting("contrast"); set => Setting("contrast", value); }
	public float Vignette { get => (float)Setting("vignette"); set => Setting("vignette", value); }
	public float Outline { get => (float)Setting("outline"); set => Setting("outline", value); }
	[Usage("When Outline is enabled, draw creases where surface normals differ by 1 to 180 degrees. Zero switches crease lines off.")]
	public float Crease { get => (float)Setting("crease"); set => Setting("crease", value); }
	[Usage("Line width from 1 to 4 pixels of the camera grid. Requires Outline above zero.")]
	public int OutlineWidth { get => (int)Setting("outlineWidth"); set => Setting("outlineWidth", value); }
	static Color ReadRgb(JsonNode rgb) => new((float)rgb[0], (float)rgb[1], (float)rgb[2]);
	static JsonArray WriteRgb(Color c) => new(c.R, c.G, c.B);

	[Usage("Default sRGB line color on meshes that inherit camera ink. Outline controls opacity.")]
	public Color InkColor
	{
		get => ReadRgb(Setting("inkColor"));
		set => Setting("inkColor", WriteRgb(value));
	}

	[Usage("Color levels per channel in all pipelines. Zero keeps full color. Valid reductions range from 2 to 256.")]
	public int ColorLevels { get => (int)Setting("colorLevels"); set => Setting("colorLevels", value); }

	[Usage("Up to 16 sRGB colors. A palette overrides ColorLevels. Assign null or an empty array to clear it. Alpha is ignored.")]
	public Color[] Palette
	{
		get
		{
			var entries = Setting("palette").AsArray();
			var result = new Color[entries.Count];
			for (int i = 0; i < result.Length; ++i) result[i] = ReadRgb(entries[i]);
			return result;
		}
		set
		{
			var entries = new JsonArray();
			if (value != null)
			{
				foreach (var color in value) entries.Add(WriteRgb(color));
			}
			Setting("palette", entries);
		}
	}

	[Usage("Ordered dithering strength from 0 to 1 for ColorLevels or Palette. Zero turns it off.")]
	public float Dither { get => (float)Setting("dither"); set => Setting("dither", value); }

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
	[Usage("A full-screen material applied to linear scene color before the camera grade. Set to null to disable.")]
	public Material PostMaterial
	{
		get => (string)Setting("postMaterial") is { Length: > 0 } id ? Material.Find(id) : null;
		set => Setting("postMaterial", value?.Id ?? "");
	}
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
