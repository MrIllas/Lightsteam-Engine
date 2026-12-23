using System.Collections.Concurrent;
using System.Text.Json.Nodes;
using static Lightsteam.NativeBridge;

namespace Lightsteam;

public enum BlendMode { Opaque, Alpha, Premultiplied, Additive, AlphaAdditive, Multiply }
public enum CullMode { Off, Front, Back }
public enum LightType { Directional, Point, Spot }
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

[Usage("A .shader asset or a built-in shader: Lightsteam/Lit or Lightsteam/Unlit. SetGlobal values reach every shader that uses the name without listing it in Properties. They reset when Play ends.")]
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

[Usage("Draws one mesh with one material.")]
public sealed partial class MeshRenderer : Component
{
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

[Usage("Lights every object that uses a lit shader. Shines along the transform's forward axis. A view uses at most 32 lights: directional lights first, then the nearest.")]
public sealed class Light : Component
{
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
	[Usage("Brightness. Point and spot lights reach this value at a distance of 1 and fall off with the square of the distance.")]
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
	[Usage("Light that reaches every surface from all directions.")]
	public static Color AmbientLight
	{
		get { var v = Call("ambient"); return new((float)v[0], (float)v[1], (float)v[2]); }
		set => Call("ambient", "", "", new JsonArray(value.R, value.G, value.B));
	}
}
