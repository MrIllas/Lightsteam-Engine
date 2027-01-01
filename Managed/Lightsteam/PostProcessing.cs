using System.Text.Json.Nodes;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

public sealed class PostProcessingProfile : Resource
{
	internal PostProcessingProfile(string id) : base(id) { }
	public static new PostProcessingProfile Find(string id) => Resource.Find(id) as PostProcessingProfile;
}

[Usage("The post-processing effects of the current scene. Cameras with PostProcessing enabled draw them. Scripts can switch and change the effects of the asset, but not add or remove them. Changes reset when Play ends.")]
public static class PostProcessing
{
	static JsonNode Scene(string key, JsonNode value = null) => Call("postProcessing", "", key, value);

	[Usage("The asset that holds the effects, or null when there is none. Assign another asset to replace every effect at once. Null returns to the project default.")]
	public static PostProcessingProfile Profile
	{
		get => (string)Scene("profile") is { Length: > 0 } id ? new PostProcessingProfile(id) : null;
		set => Scene("profile", value?.Id ?? "");
	}

	[Usage("Every effect in the asset, including those that are off. Full-screen materials are MaterialEffect.")]
	public static PostEffect[] Effects => Scene("effects").AsArray().Select(id => PostEffect.Create((string)id)).ToArray();

	[Usage("Finds an effect by its class. Returns false when the asset does not have it. Example: if (PostProcessing.TryGet(out Bloom bloom)) bloom.Intensity = 2;")]
	public static bool TryGet<T>(out T effect) where T : PostEffect
	{
		effect = Effects.OfType<T>().FirstOrDefault();
		return effect != null;
	}

	[Usage("Finds an effect by name, such as Bloom or the name of a full-screen material. Returns false when the asset does not have it.")]
	public static bool TryGet(string name, out PostEffect effect)
	{
		effect = Effects.FirstOrDefault(candidate => candidate.Name == name);
		return effect != null;
	}
}

[Usage("One effect of the scene's post-processing. Get it from PostProcessing.TryGet or PostProcessing.Effects.")]
public abstract class PostEffect
{
	readonly string id;
	private protected PostEffect(string id) { this.id = id; }

	public virtual string Name => id;
	[Usage("Whether the effect is drawn. Its values are kept while it is off.")]
	public bool Enabled { get => (bool)Setting("enabled"); set => Setting("enabled", value); }

	private protected JsonNode Setting(string key, JsonNode value = null) => Call("postProcessing", id, key, value);
	private protected float Number(string key) => (float)Setting(key);
	private protected static Color ReadRgb(JsonNode rgb) => new((float)rgb[0], (float)rgb[1], (float)rgb[2]);
	private protected static JsonArray WriteRgb(Color color) => new(color.R, color.G, color.B);

	// The IDs come from PostEffects.cpp. Anything else is a material.
	internal static PostEffect Create(string id) => id switch
	{
		"Exposure" => new Exposure(), "ToneMapping" => new ToneMapping(), "Bloom" => new Bloom(),
		"WhiteBalance" => new WhiteBalance(), "ColorAdjustments" => new ColorAdjustments(),
		"LiftGammaGain" => new LiftGammaGain(), "ColorLookup" => new ColorLookup(),
		"DepthOfField" => new DepthOfField(), "MotionBlur" => new MotionBlur(), "LensDistortion" => new LensDistortion(),
		"ChromaticAberration" => new ChromaticAberration(), "FilmGrain" => new FilmGrain(), "Vignette" => new Vignette(),
		"Outline" => new OutlineEffect(), "ColorReduction" => new ColorReduction(), _ => new MaterialEffect(id)
	};
}

[Usage("A full-screen material in the scene's post-processing. Its values belong to the material, so other scenes that use the material share them.")]
public sealed class MaterialEffect : PostEffect
{
	internal MaterialEffect(string id) : base(id) { Material = new Material(id); }
	public Material Material { get; }
	[Usage("Draw on the finished picture, after every built-in effect. While false it draws before them, on the unprocessed picture.")]
	public bool AfterGrading { get => (bool)Setting("afterGrading"); set => Setting("afterGrading", value); }
	public override string Name => Material.Name;
}

public sealed class Exposure : PostEffect
{
	internal Exposure() : base("Exposure") { }
	[Usage("From -16 to 16. Each stop doubles or halves the light. With Automatic it corrects the measured result.")]
	public float Stops { get => Number("stops"); set => Setting("stops", value); }
	[Usage("Measure the picture and adapt to bright and dark places.")]
	public bool Automatic { get => (bool)Setting("automatic"); set => Setting("automatic", value); }
	public float AdaptationRate { get => Number("adaptationRate"); set => Setting("adaptationRate", value); }
	[Usage("From 0 to 1. Lifts shadows and tames highlights in each part of the picture. Not available in Polyx.")]
	public float LocalExposure { get => Number("localExposure"); set => Setting("localExposure", value); }
}

[Usage("Fits bright light into what a screen can show. It has no values, only Enabled.")]
public sealed class ToneMapping : PostEffect
{
	internal ToneMapping() : base("ToneMapping") { }
}

public sealed class Bloom : PostEffect
{
	internal Bloom() : base("Bloom") { }
	[Usage("From 0 to 5.")]
	public float Intensity { get => Number("intensity"); set => Setting("intensity", value); }
	[Usage("Only light brighter than this glows.")]
	public float Threshold { get => Number("threshold"); set => Setting("threshold", value); }
}

public sealed class WhiteBalance : PostEffect
{
	internal WhiteBalance() : base("WhiteBalance") { }
	[Usage("From -1, cooler, to 1, warmer.")]
	public float Temperature { get => Number("temperature"); set => Setting("temperature", value); }
	[Usage("From -1, greener, to 1, more magenta.")]
	public float Tint { get => Number("tint"); set => Setting("tint", value); }
}

public sealed class ColorAdjustments : PostEffect
{
	internal ColorAdjustments() : base("ColorAdjustments") { }
	[Usage("Zero is black and white, one keeps the colors. Up to 2.")]
	public float Saturation { get => Number("saturation"); set => Setting("saturation", value); }
	[Usage("One keeps the contrast. From 0 to 2.")]
	public float Contrast { get => Number("contrast"); set => Setting("contrast", value); }
}

[Usage("Tints dark, middle and bright tones. Not available in Polyx.")]
public sealed class LiftGammaGain : PostEffect
{
	internal LiftGammaGain() : base("LiftGammaGain") { }
	public Color Lift { get => ReadRgb(Setting("lift")); set => Setting("lift", WriteRgb(value)); }
	public Color Gamma { get => ReadRgb(Setting("gamma")); set => Setting("gamma", WriteRgb(value)); }
	public Color Gain { get => ReadRgb(Setting("gain")); set => Setting("gain", WriteRgb(value)); }
}

[Usage("Recolors the picture with a horizontal lookup strip. Camera.LutActive tells whether the texture is valid. Not available in Polyx.")]
public sealed class ColorLookup : PostEffect
{
	internal ColorLookup() : base("ColorLookup") { }
	public Texture Texture
	{
		get => (string)Setting("texture") is { Length: > 0 } id ? Texture.Find(id) : null;
		set => Setting("texture", value?.Id ?? "");
	}
	public float Intensity { get => Number("intensity"); set => Setting("intensity", value); }
}

[Usage("Not available in Polyx.")]
public sealed class DepthOfField : PostEffect
{
	internal DepthOfField() : base("DepthOfField") { }
	public float Intensity { get => Number("intensity"); set => Setting("intensity", value); }
	[Usage("Metres from the camera to what stays sharp.")]
	public float FocusDistance { get => Number("focusDistance"); set => Setting("focusDistance", value); }
}

[Usage("Not available in Polyx.")]
public sealed class MotionBlur : PostEffect
{
	internal MotionBlur() : base("MotionBlur") { }
	public float Intensity { get => Number("intensity"); set => Setting("intensity", value); }
}

[Usage("Not available in Polyx.")]
public sealed class LensDistortion : PostEffect
{
	internal LensDistortion() : base("LensDistortion") { }
	[Usage("From -1 to 1.")]
	public float Intensity { get => Number("intensity"); set => Setting("intensity", value); }
}

[Usage("Not available in Polyx.")]
public sealed class ChromaticAberration : PostEffect
{
	internal ChromaticAberration() : base("ChromaticAberration") { }
	public float Intensity { get => Number("intensity"); set => Setting("intensity", value); }
}

[Usage("Not available in Polyx.")]
public sealed class FilmGrain : PostEffect
{
	internal FilmGrain() : base("FilmGrain") { }
	public float Intensity { get => Number("intensity"); set => Setting("intensity", value); }
}

public sealed class Vignette : PostEffect
{
	internal Vignette() : base("Vignette") { }
	public float Intensity { get => Number("intensity"); set => Setting("intensity", value); }
}

[Usage("The Outline effect. The class has a longer name because Lightsteam.UI.Outline is a UI component.")]
public sealed class OutlineEffect : PostEffect
{
	internal OutlineEffect() : base("Outline") { }
	public int LayerMask { get => (int)Setting("layerMask"); set => Setting("layerMask", value); }
	public float Opacity { get => Number("opacity"); set => Setting("opacity", value); }
	[Usage("Draw creases where surface normals differ by 1 to 180 degrees. Zero switches crease lines off.")]
	public float Crease { get => Number("crease"); set => Setting("crease", value); }
	[Usage("Line width from 1 to 4 pixels of the camera grid.")]
	public int Width { get => (int)Setting("width"); set => Setting("width", value); }
	[Usage("sRGB line color on meshes that use camera ink.")]
	public Color Color { get => ReadRgb(Setting("color")); set => Setting("color", WriteRgb(value)); }
}

public sealed class ColorReduction : PostEffect
{
	internal ColorReduction() : base("ColorReduction") { }
	[Usage("Color levels per channel. Zero keeps full color. Valid reductions range from 2 to 256.")]
	public int Levels { get => (int)Setting("levels"); set => Setting("levels", value); }
	[Usage("Up to 16 sRGB colors. A palette overrides Levels. Assign null or an empty array to clear it. Alpha is ignored.")]
	public Color[] Palette
	{
		get => Setting("palette").AsArray().Select(ReadRgb).ToArray();
		set => Setting("palette", new JsonArray((value ?? []).Select(color => (JsonNode)WriteRgb(color)).ToArray()));
	}
	[Usage("Ordered dithering strength from 0 to 1 for Levels or Palette. Zero turns it off.")]
	public float Dither { get => Number("dither"); set => Setting("dither", value); }
}
