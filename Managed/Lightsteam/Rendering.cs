using System.Collections.Concurrent;
using System.Text.Json.Nodes;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

public enum BlendMode { Opaque, Alpha, Premultiplied, Additive, AlphaAdditive, Multiply }
public enum CullMode { Off, Front, Back }
public enum LightType { Directional, Point, Spot, Area }
public enum ShaderPropertyType { Float, Range, Int, Toggle, Color, Vector, Texture }

[Usage("One entry in the Properties block of a shader. Minimum and Maximum apply to Range.")]
public readonly record struct ShaderProperty(string Name, string Label, ShaderPropertyType Type, float Minimum, float Maximum);

// Packs values for materials and global shader properties.
internal static class ShaderData
{
	internal static JsonObject Pack(string kind, JsonNode value) => new() { ["kind"] = kind, ["value"] = value };
	internal static JsonArray Array(float x, float y, float z, float w) => new(x, y, z, w);
	internal static Vector4 Vector(JsonNode v) => new((float)v[0], (float)v[1], (float)v[2], (float)v[3]);
	internal static Color Color(JsonNode v) => new((float)v[0], (float)v[1], (float)v[2], (float)v[3]);
}

[Usage("A project shader or a built-in Lightsteam shader such as Lit, Unlit, PBR, Cel, Flat, MatCap or VertexLit. Use the full name, for example Lightsteam/PBR. SetGlobal values reach shaders that use the name without listing it in Properties. They reset when Play ends.")]
public sealed class Shader : Resource
{
	internal Shader(string id) : base(id) { }

	[Usage("Finds a shader by the name in its Shader \"Name\" line. Returns null when there is none.")]
	public static new Shader Find(string name)
	{
		var id = (string)Call("shaderFind", "", name);
		return string.IsNullOrEmpty(id) ? null : new(id);
	}
	public override string Name => (string)Call("shaderInfo", Id)["name"];
	public ShaderProperty[] Properties => Call("shaderInfo", Id)["properties"].AsArray().Select(p => new ShaderProperty(
		(string)p["Name"], (string)p["Label"], (string)p["Type"] == "2D" ? ShaderPropertyType.Texture : Enum.Parse<ShaderPropertyType>((string)p["Type"]),
		(float)p["Minimum"], (float)p["Maximum"])).ToArray();

	static readonly ConcurrentDictionary<string, int> ids = new();
	static readonly ConcurrentDictionary<int, string> names = new();
	[Usage("A number for a property name. It stays the same until the application closes. Do not save it.")]
	public static int PropertyToID(string name)
	{
		ArgumentException.ThrowIfNullOrEmpty(name);
		lock (ids)
		{
			if (ids.TryGetValue(name, out int id))
				return id;
			id = ids.Count + 1;
			names[id] = name;
			return ids[name] = id;
		}
	}
	internal static string NameOf(int id) => names.TryGetValue(id, out var name) ? name :
		throw new ArgumentException("Get the ID from Shader.PropertyToID.", nameof(id));

	static void Set(string name, string kind, JsonNode value) => Call("globalSet", "", name, ShaderData.Pack(kind, value));
	static JsonNode Get(string name, string kind) => Call("globalGet", "", kind + ":" + name);

	public static void SetGlobalFloat(string name, float value) => Set(name, "float", value);
	public static void SetGlobalInt(string name, int value) => Set(name, "int", value);
	public static void SetGlobalVector(string name, Vector4 value) => Set(name, "vector", ShaderData.Array(value.X, value.Y, value.Z, value.W));
	public static void SetGlobalColor(string name, Color value) => Set(name, "color", ShaderData.Array(value.R, value.G, value.B, value.A));
	public static void SetGlobalMatrix(string name, Matrix4x4 value) => Set(name, "matrix", value.Encode());
	public static void SetGlobalTexture(string name, Texture value) => Set(name, "texture", value?.Id ?? "");
	public static float GetGlobalFloat(string name) => (float)Get(name, "float");
	public static int GetGlobalInt(string name) => (int)Get(name, "int");
	public static Vector4 GetGlobalVector(string name) => ShaderData.Vector(Get(name, "vector"));
	public static Color GetGlobalColor(string name) => ShaderData.Color(Get(name, "color"));
	public static Matrix4x4 GetGlobalMatrix(string name) => Matrix4x4.Read(Get(name, "matrix"));
	public static Texture GetGlobalTexture(string name) => Texture.Find((string)Get(name, "texture"));

	public static void SetGlobalFloat(int nameID, float value) => SetGlobalFloat(NameOf(nameID), value);
	public static void SetGlobalInt(int nameID, int value) => SetGlobalInt(NameOf(nameID), value);
	public static void SetGlobalVector(int nameID, Vector4 value) => SetGlobalVector(NameOf(nameID), value);
	public static void SetGlobalColor(int nameID, Color value) => SetGlobalColor(NameOf(nameID), value);
	public static void SetGlobalMatrix(int nameID, Matrix4x4 value) => SetGlobalMatrix(NameOf(nameID), value);
	public static void SetGlobalTexture(int nameID, Texture value) => SetGlobalTexture(NameOf(nameID), value);
	public static float GetGlobalFloat(int nameID) => GetGlobalFloat(NameOf(nameID));
	public static int GetGlobalInt(int nameID) => GetGlobalInt(NameOf(nameID));
	public static Vector4 GetGlobalVector(int nameID) => GetGlobalVector(NameOf(nameID));
	public static Color GetGlobalColor(int nameID) => GetGlobalColor(NameOf(nameID));
	public static Matrix4x4 GetGlobalMatrix(int nameID) => GetGlobalMatrix(NameOf(nameID));
	public static Texture GetGlobalTexture(int nameID) => GetGlobalTexture(NameOf(nameID));
}

[Usage("A shader and its property values. Changes to an asset affect every renderer that shares it and reset when Play ends. Use new Material(...) or MeshRenderer.Material for a separate copy.")]
public sealed class Material : Resource
{
	internal Material(string id) : base(id) { }
	public Material(Shader shader) : base(Create(shader?.Id ?? throw new ArgumentNullException(nameof(shader)), "")) { }
	[Usage("Copies the shader, values and render state of another material.")]
	public Material(Material source) : base(Create("", source?.Id ?? throw new ArgumentNullException(nameof(source)))) { }
	static string Create(string shader, string source) =>
		(string)Call("materialCreate", "", "", new JsonObject { ["shader"] = shader, ["source"] = source });

	[Usage("Finds a material asset by its ID.")]
	public static new Material Find(string id) => Resource.Find(id) as Material;
	public override string Name => (string)Call("materialName", Id);
	public Shader Shader
	{
		get => new((string)Call("materialShader", Id));
		set => Call("materialShader", Id, "", value?.Id ?? throw new ArgumentNullException(nameof(value)));
	}
	[Usage("The shader property named color.")]
	public Color Color { get => GetColor("color"); set => SetColor("color", value); }
	[Usage("The shader property named albedo.")]
	public Texture MainTexture { get => GetTexture("albedo"); set => SetTexture("albedo", value); }

	[Usage("Overrides the Blend state from the shader. Every mode except Opaque draws after opaque objects, farthest first.")]
	public BlendMode Blend
	{
		get => Enum.Parse<BlendMode>((string)Call("materialState", Id, "blend"));
		set => Call("materialState", Id, "blend", value.ToString());
	}
	public CullMode Cull
	{
		get => Enum.Parse<CullMode>((string)Call("materialState", Id, "cull"));
		set => Call("materialState", Id, "cull", value.ToString());
	}
	public bool DepthWrite
	{
		get => (bool)Call("materialState", Id, "depthWrite");
		set => Call("materialState", Id, "depthWrite", value);
	}
	[Usage("Returns Blend, Cull and DepthWrite to the shader's values.")]
	public void ResetRenderState() => Call("materialState", Id, "reset", true);

	void Set(string name, string kind, JsonNode value) => Call("materialSet", Id, name, ShaderData.Pack(kind, value));
	JsonNode Get(string name, string kind) => Call("materialGet", Id, kind + ":" + name);

	public bool HasProperty(string name) => (bool)Call("materialHas", Id, name);
	[Usage("Returns one property to the shader's default.")]
	public void ResetProperty(string name) => Call("materialReset", Id, name, true);
	public void SetFloat(string name, float value) => Set(name, "float", value);
	public void SetInt(string name, int value) => Set(name, "int", value);
	public void SetVector(string name, Vector4 value) => Set(name, "vector", ShaderData.Array(value.X, value.Y, value.Z, value.W));
	public void SetColor(string name, Color value) => Set(name, "color", ShaderData.Array(value.R, value.G, value.B, value.A));
	[Usage("Matrices are not saved with the material.")]
	public void SetMatrix(string name, Matrix4x4 value) => Set(name, "matrix", value.Encode());
	public void SetTexture(string name, Texture value) => Set(name, "texture", value?.Id ?? "");
	public float GetFloat(string name) => (float)Get(name, "float");
	public int GetInt(string name) => (int)Get(name, "int");
	public Vector4 GetVector(string name) => ShaderData.Vector(Get(name, "vector"));
	public Color GetColor(string name) => ShaderData.Color(Get(name, "color"));
	public Matrix4x4 GetMatrix(string name) => Matrix4x4.Read(Get(name, "matrix"));
	public Texture GetTexture(string name) => Texture.Find((string)Get(name, "texture"));

	public bool HasProperty(int nameID) => HasProperty(Shader.NameOf(nameID));
	public void ResetProperty(int nameID) => ResetProperty(Shader.NameOf(nameID));
	public void SetFloat(int nameID, float value) => SetFloat(Shader.NameOf(nameID), value);
	public void SetInt(int nameID, int value) => SetInt(Shader.NameOf(nameID), value);
	public void SetVector(int nameID, Vector4 value) => SetVector(Shader.NameOf(nameID), value);
	public void SetColor(int nameID, Color value) => SetColor(Shader.NameOf(nameID), value);
	public void SetMatrix(int nameID, Matrix4x4 value) => SetMatrix(Shader.NameOf(nameID), value);
	public void SetTexture(int nameID, Texture value) => SetTexture(Shader.NameOf(nameID), value);
	public float GetFloat(int nameID) => GetFloat(Shader.NameOf(nameID));
	public int GetInt(int nameID) => GetInt(Shader.NameOf(nameID));
	public Vector4 GetVector(int nameID) => GetVector(Shader.NameOf(nameID));
	public Color GetColor(int nameID) => GetColor(Shader.NameOf(nameID));
	public Matrix4x4 GetMatrix(int nameID) => GetMatrix(Shader.NameOf(nameID));
	public Texture GetTexture(int nameID) => GetTexture(Shader.NameOf(nameID));

	[Usage("Releases a material created by a script. Assets cannot be destroyed.")]
	public void Destroy() => Call("materialDestroy", Id, "", true);
}

[Usage("Static mesh to use below a projected height in pixels. Polyx uses the logical pixel grid.")]
public readonly record struct MeshLod(Mesh Mesh, float Pixels);

public enum InkMode { Camera, Off, Black, White }

[Usage("Draws one mesh with one material.")]
public sealed partial class MeshRenderer : Component
{
	[Usage("Override a shader value for just this renderer without creating a material copy. ClearOverride restores the material value.")]
	public void SetFloat(string name, float value) => gameObject.Write("material", value, "override:float:" + name);
	public void SetInt(string name, int value) => gameObject.Write("material", value, "override:int:" + name);
	public void SetColor(string name, Color value) => gameObject.Write("material", ShaderData.Array(value.R, value.G, value.B, value.A), "override:color:" + name);
	public void SetVector(string name, Vector4 value) => gameObject.Write("material", ShaderData.Array(value.X, value.Y, value.Z, value.W), "override:vector:" + name);
	public void SetTexture(string name, Texture value) => gameObject.Write("material", value?.Id ?? "", "override:texture:" + name);
	public float GetFloat(string name) => gameObject.Read<float>("material", "override:float:" + name);
	public int GetInt(string name) => gameObject.Read<int>("material", "override:int:" + name);
	public Color GetColor(string name) => ShaderData.Color(gameObject.Read<JsonNode>("material", "override:color:" + name));
	public Vector4 GetVector(string name) => ShaderData.Vector(gameObject.Read<JsonNode>("material", "override:vector:" + name));
	public Texture GetTexture(string name) => Texture.Find(gameObject.Read<string>("material", "override:texture:" + name));
	public void ClearOverride(string name) => gameObject.Write("material", name, "clearOverrides");
	public void ClearOverrides() => gameObject.Write("material", "", "clearOverrides");

	public RenderProfile Profile
	{
		get => (RenderProfile)gameObject.Read<int>("material", "profile");
		set => gameObject.Write("material", RenderingProfile.CheckedValue(value), "profile");
	}
	[Usage("Transparent sorting layer from -32768 to 32767. Higher layers draw later.")]
	public int SortingLayer
	{
		get => gameObject.Read<int>("material", "sortingLayer");
		set => gameObject.Write("material", value, "sortingLayer");
	}
	[Usage("Transparent order within the layer. Ties use back-to-front distance.")]
	public int SortingOrder
	{
		get => gameObject.Read<int>("material", "sortingOrder");
		set => gameObject.Write("material", value, "sortingOrder");
	}
	[Usage("With Camera.Outline enabled, inherit the camera ink, omit this mesh or force black or white lines.")]
	public InkMode Ink
	{
		get => (InkMode)gameObject.Read<int>("material", "ink");
		set => gameObject.Write("material", (int)value, "ink");
	}
	public bool CastShadows { get => gameObject.Read<bool>("material", "castShadows"); set => gameObject.Write("material", value, "castShadows"); }
	public bool ReceiveShadows { get => gameObject.Read<bool>("material", "receiveShadows"); set => gameObject.Write("material", value, "receiveShadows"); }
	public bool PolyxStatic
	{
		get => gameObject.Read<bool>("material", "polyxStatic");
		set => gameObject.Write("material", value, "polyxStatic");
	}
	public PolyxReveal Reveal
	{
		get => (PolyxReveal)gameObject.Read<int>("material", "polyxReveal");
		set => gameObject.Write("material", (int)value, "polyxReveal");
	}
	public PolyxSnap PolyxSnap
	{
		get => (PolyxSnap)gameObject.Read<int>("material", "polyxSnap");
		set => gameObject.Write("material", (int)value, "polyxSnap");
	}
	public float PolyxYaw
	{
		get => gameObject.Read<float>("material", "polyxYaw");
		set => gameObject.Write("material", value, "polyxYaw");
	}
	[Usage("Set static mesh alternatives in descending pixel heights. Pass no levels to clear. The main mesh and collisions stay unchanged.")]
	public void SetLods(params MeshLod[] levels)
	{
		var data = new JsonArray();
		foreach (var level in levels)
		{
			data.Add(new JsonObject { ["mesh"] = level.Mesh?.Id ?? "", ["pixels"] = level.Pixels });
		}
		gameObject.Write("material", data, "lods");
	}
	public MeshLod[] GetLods()
	{
		var data = gameObject.Read<JsonArray>("material", "lods");
		var levels = new MeshLod[data.Count];
		for (int i = 0; i < levels.Length; ++i)
		{
			levels[i] = new(Lightsteam.Mesh.Find((string)data[i]["mesh"]), (float)data[i]["pixels"]);
		}
		return levels;
	}
	public Mesh Mesh
	{
		get => Lightsteam.Mesh.Find(gameObject.Read<string>("mesh"));
		set => gameObject.Write("mesh", value?.Id ?? "");
	}
	[Usage("This renderer's own copy, created on first use. Changes do not affect other objects. The copy is released with the renderer or when another material is assigned.")]
	public Material Material { get => Read("own"); set => Assign(value); }
	[Usage("The material shared with other renderers. Changes affect all of them until Play ends.")]
	public Material SharedMaterial { get => Read("shared"); set => Assign(value); }

	Material Read(string key)
	{
		var id = gameObject.Read<string>("material", key);
		return string.IsNullOrEmpty(id) ? null : new(id);
	}
	void Assign(Material material) => gameObject.Write("material", material?.Id ?? "", "shared");
}

[Usage("Directional and spot lights shine along the transform's forward axis. Surface shaders can use clustered lighting. VertexLit and lighting helpers without a context use up to 32 lights per view, prioritizing directional lights and then nearby lights.")]
public sealed class Light : Component
{
	public bool Shadows { get => gameObject.Read<bool>("light", "shadows"); set => gameObject.Write("light", value, "shadows"); }
	public float ShadowBias { get => gameObject.Read<float>("light", "shadowBias"); set => gameObject.Write("light", value, "shadowBias"); }
	public float ShadowStrength { get => gameObject.Read<float>("light", "shadowStrength"); set => gameObject.Write("light", value, "shadowStrength"); }
	public float ShadowNormalBias { get => gameObject.Read<float>("light", "shadowNormalBias"); set => gameObject.Write("light", value, "shadowNormalBias"); }
	public float ShadowDistance { get => gameObject.Read<float>("light", "shadowDistance"); set => gameObject.Write("light", value, "shadowDistance"); }
	public int ShadowResolution { get => gameObject.Read<int>("light", "shadowResolution"); set => gameObject.Write("light", value, "shadowResolution"); }
	public int ShadowMask { get => gameObject.Read<int>("light", "shadowMask"); set => gameObject.Write("light", value, "shadowMask"); }
	public bool ShadowFilter { get => gameObject.Read<bool>("light", "shadowFilter"); set => gameObject.Write("light", value, "shadowFilter"); }
	public LightType Type
	{
		get => Enum.Parse<LightType>(gameObject.Read<string>("light", "type"));
		set => gameObject.Write("light", value.ToString(), "type");
	}
	public Color Color
	{
		get { var v = gameObject.Read<float[]>("light", "color"); return new(v[0], v[1], v[2]); }
		set => gameObject.Write("light", new[] { value.R, value.G, value.B }, "color");
	}
	[Usage("Use lux for directional lights and lumens for local lights. One world unit is a metre.")]
	public bool PhysicalUnits { get => gameObject.Read<bool>("light", "physicalUnits"); set => gameObject.Write("light", value, "physicalUnits"); }
	[Usage("Color temperature in kelvin, 1000 to 40000. Zero disables the tint.")]
	public float Kelvin { get => gameObject.Read<float>("light", "kelvin"); set => gameObject.Write("light", value, "kelvin"); }
	public float Width { get => gameObject.Read<float>("light", "width"); set => gameObject.Write("light", value, "width"); }
	public float Height { get => gameObject.Read<float>("light", "height"); set => gameObject.Write("light", value, "height"); }
	[Usage("Brightness or physical intensity when PhysicalUnits is enabled.")]
	public float Intensity { get => gameObject.Read<float>("light", "intensity"); set => gameObject.Write("light", value, "intensity"); }
	[Usage("The distance where a point or spot light ends.")]
	public float Range { get => gameObject.Read<float>("light", "range"); set => gameObject.Write("light", value, "range"); }
	[Usage("Full cone angle in degrees, 1 to 179.")]
	public float SpotAngle { get => gameObject.Read<float>("light", "spotAngle"); set => gameObject.Write("light", value, "spotAngle"); }
	[Usage("The part of the cone with full brightness, in degrees.")]
	public float InnerSpotAngle { get => gameObject.Read<float>("light", "innerSpotAngle"); set => gameObject.Write("light", value, "innerSpotAngle"); }
}

[Usage("Lighting that belongs to the current scene.")]
public static class RenderSettings
{
	static JsonNode Environment(string key, JsonNode value = null) => Call("sceneLighting", "", key, value);
	static Color ReadColor(string key)
	{
		var v = Environment(key);
		return new((float)v[0], (float)v[1], (float)v[2]);
	}
	static void WriteColor(string key, Color value) => Environment(key, new JsonArray(value.R, value.G, value.B));

	public static bool HasLighting => (bool)Environment("linked");
	public static bool RayQueriesSupported => (bool)Environment("rayQueriesSupported");
	public static bool RayShadows { get => (bool)Environment("rayShadows"); set => Environment("rayShadows", value); }
	public static bool RayReflections { get => (bool)Environment("rayReflections"); set => Environment("rayReflections", value); }
	public static bool RayGI { get => (bool)Environment("rayGI"); set => Environment("rayGI", value); }
	public static bool RayHalfResolution { get => (bool)Environment("rayHalfResolution"); set => Environment("rayHalfResolution", value); }
	public static int RaySamples { get => (int)Environment("raySamples"); set => Environment("raySamples", value); }
	public static float RayDistance { get => (float)Environment("rayDistance"); set => Environment("rayDistance", value); }
	public static float RaySunAngle { get => (float)Environment("raySunAngle"); set => Environment("raySunAngle", value); }
	public static Skybox Skybox
	{
		get => (string)Environment("skybox") is { Length: > 0 } id ? Lightsteam.Skybox.Find(id) : null;
		set => Environment("skybox", value?.Id ?? "");
	}
	public static float Daylight { get => (float)Environment("daylight"); set => Environment("daylight", value); }
	public static bool FollowSun { get => (bool)Environment("followSun"); set => Environment("followSun", value); }
	public static float SkyRotation { get => (float)Environment("rotation"); set => Environment("rotation", value); }
	public static float SkyExposure { get => (float)Environment("exposure"); set => Environment("exposure", value); }
	public static Color SkyTint { get => ReadColor("tint"); set => WriteColor("tint", value); }
	public static float IrradianceIntensity { get => (float)Environment("irradianceIntensity"); set => Environment("irradianceIntensity", value); }
	public static float SpecularIntensity { get => (float)Environment("specularIntensity"); set => Environment("specularIntensity", value); }
	public static Color FogColor { get => ReadColor("fogColor"); set => WriteColor("fogColor", value); }
	public static float FogDensity { get => (float)Environment("fogDensity"); set => Environment("fogDensity", value); }
	public static float FogHeight { get => (float)Environment("fogHeight"); set => Environment("fogHeight", value); }
	public static float FogFalloff { get => (float)Environment("fogFalloff"); set => Environment("fogFalloff", value); }
	public static bool Atmosphere { get => (bool)Environment("atmosphere"); set => Environment("atmosphere", value); }
	public static float Turbidity { get => (float)Environment("turbidity"); set => Environment("turbidity", value); }
	public static bool Clouds { get => (bool)Environment("clouds"); set => Environment("clouds", value); }
	public static float CloudCoverage { get => (float)Environment("cloudCoverage"); set => Environment("cloudCoverage", value); }
	public static float CloudSpeed { get => (float)Environment("cloudSpeed"); set => Environment("cloudSpeed", value); }
	public static bool VolumetricClouds { get => (bool)Environment("volumetricClouds"); set => Environment("volumetricClouds", value); }
	public static float CloudHeight { get => (float)Environment("cloudHeight"); set => Environment("cloudHeight", value); }
	public static float CloudDepth { get => (float)Environment("cloudDepth"); set => Environment("cloudDepth", value); }
	public static float CloudShadows { get => (float)Environment("cloudShadows"); set => Environment("cloudShadows", value); }
	public static float AerialPerspective { get => (float)Environment("aerialPerspective"); set => Environment("aerialPerspective", value); }
	public static bool GIAdaptive { get => (bool)Environment("giAdaptive"); set => Environment("giAdaptive", value); }
	public static bool VolumetricFog { get => (bool)Environment("volumetricFog"); set => Environment("volumetricFog", value); }
	public static float VolumeDensity { get => (float)Environment("volumeDensity"); set => Environment("volumeDensity", value); }
	public static float VolumeDistance { get => (float)Environment("volumeDistance"); set => Environment("volumeDistance", value); }
	public static int VolumeSteps { get => (int)Environment("volumeSteps"); set => Environment("volumeSteps", value); }
	public static bool LightShafts { get => (bool)Environment("lightShafts"); set => Environment("lightShafts", value); }
	public static float ShaftStrength { get => (float)Environment("shaftStrength"); set => Environment("shaftStrength", value); }
	public static bool DynamicGI { get => (bool)Environment("dynamicGI"); set => Environment("dynamicGI", value); }
	public static float GISpacing { get => (float)Environment("giSpacing"); set => Environment("giSpacing", value); }
	public static float GIStrength { get => (float)Environment("giStrength"); set => Environment("giStrength", value); }
	public static int GIBudget { get => (int)Environment("giBudget"); set => Environment("giBudget", value); }
	public static Vector3 GICenter
	{
		get { var v = Environment("giCenter"); return new((float)v[0], (float)v[1], (float)v[2]); }
		set => Environment("giCenter", new JsonArray(value.X, value.Y, value.Z));
	}

	[Usage("Scene ambient color. Lit uses it directly. PBR uses it when the sky provides no diffuse lighting.")]
	public static Color AmbientLight
	{
		get { var v = Call("ambient"); return new((float)v[0], (float)v[1], (float)v[2]); }
		set => Call("ambient", "", "", new JsonArray(value.R, value.G, value.B));
	}
}
