using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using UnityEditor;
using UnityEditor.Build.Reporting;
using UnityEditor.SceneManagement;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;
using UnityEngine.SceneManagement;
using Object = UnityEngine.Object;

public static class ReferenceBuild
{
	static T Asset<T>(string name) where T : Object
	{
		var asset = AssetDatabase.LoadAssetAtPath<T>("Assets/" + name);
		if (!asset) throw new InvalidDataException("Missing reference asset " + name);
		return asset;
	}

	static T Save<T>(T asset, string name) where T : Object
	{
		string path = "Assets/Generated/" + name;
		AssetDatabase.CreateAsset(asset, path);
		return asset;
	}

	static Color ColorOf(float[] values)
	{
		return new Color(values[0], values[1], values[2], values[3]);
	}

	static Material MakeMaterial(Geometry item)
	{
		bool bands = item.kind == "Bands" || item.kind == "Cel";
		var material = new Material(Shader.Find(bands ? "Reference/Bands" : "Universal Render Pipeline/Lit"));
		material.SetColor("_BaseColor", ColorOf(item.color));
		if (bands)
		{
			material.SetFloat("_Cel", item.kind == "Cel" ? 1 : 0);
			return material;
		}
		material.SetFloat("_Smoothness", 1 - item.rough);
		material.SetFloat("_Metallic", item.metal);
		if (item.kind == "Leaf" || item.kind == "Smoke")
		{
			material.SetTexture("_BaseMap", Asset<Texture2D>(item.kind + ".png"));
			material.SetFloat("_Cull", (float)CullMode.Off);
			material.doubleSidedGI = true;
		}
		if (item.kind == "Leaf")
		{
			material.SetFloat("_AlphaClip", 1);
			material.SetFloat("_Cutoff", .5f);
			material.EnableKeyword("_ALPHATEST_ON");
			material.renderQueue = (int)RenderQueue.AlphaTest;
		}
		if (item.color[3] < 1)
		{
			material.SetFloat("_Surface", 1);
			material.EnableKeyword("_SURFACE_TYPE_TRANSPARENT");
			material.SetFloat("_SrcBlend", (float)BlendMode.SrcAlpha);
			material.SetFloat("_DstBlend", (float)BlendMode.OneMinusSrcAlpha);
			material.SetFloat("_ZWrite", 0);
			material.SetOverrideTag("RenderType", "Transparent");
			material.SetShaderPassEnabled("ShadowCaster", false);
			material.renderQueue = (int)RenderQueue.Transparent;
		}
		return material;
	}

	static void Populate(Reference runner, Fixture fixture)
	{
		var smoke = new List<Transform>();
		var materials = new Dictionary<string, Material>();
		runner.worlds = new GameObject[fixture.scenes.Length];
		for (int i = 0; i < fixture.scenes.Length; ++i)
		{
			var description = fixture.scenes[i];
			var world = new GameObject(description.name);
			runner.worlds[i] = world;
			foreach (var item in description.items)
			{
				var node = new GameObject(item.name);
				node.transform.SetParent(world.transform);
				node.transform.position = new Vector3(item.pos[0], item.pos[1], -item.pos[2]);
				node.transform.localScale = new Vector3(item.scale[0], item.scale[1], item.scale[2]);
				if (item.shape == "point")
				{
					var light = node.AddComponent<Light>();
					light.type = LightType.Point;
					light.color = ColorOf(item.color);
					light.range = 2.25f;
					light.intensity = 2 / Mathf.PI;
					continue;
				}
				if (item.shape == "Ember")
				{
					runner.actor = node.transform;
					runner.actor.rotation = Quaternion.Euler(0, 180, 0);
					runner.character = Object.Instantiate(Asset<GameObject>("Run.fbx"), node.transform);
					runner.run = AssetDatabase.LoadAllAssetsAtPath("Assets/Run.fbx").OfType<AnimationClip>()
						.First(clip => !clip.name.StartsWith("__preview__"));
					foreach (var animation in runner.character.GetComponentsInChildren<Animator>()) animation.enabled = false;
					foreach (var animation in runner.character.GetComponentsInChildren<Animation>()) animation.enabled = false;
					var skin = new Material(Shader.Find("Universal Render Pipeline/Lit"));
					skin.SetTexture("_BaseMap", Asset<Texture2D>("Ember_Diffuse.png"));
					skin.SetFloat("_Smoothness", .4f);
					Save(skin, "Ember.mat");
					foreach (var mesh in runner.character.GetComponentsInChildren<Renderer>()) mesh.sharedMaterial = skin;
					continue;
				}
				if (item.motion == "Move") runner.ball = node.transform;
				if (item.motion == "Smoke") smoke.Add(node.transform);
				var shape = Asset<GameObject>(item.shape + ".fbx").GetComponentInChildren<MeshFilter>().sharedMesh;
				if (item.shape == "quad" && shape.normals[0].z > 0) node.transform.rotation = Quaternion.Euler(0, 180, 0);
				node.transform.localScale = Vector3.Scale(node.transform.localScale, new Vector3(
					1 / shape.bounds.size.x, 1 / shape.bounds.size.y, item.shape == "quad" ? 1 : 1 / shape.bounds.size.z));
				node.AddComponent<MeshFilter>().sharedMesh = shape;
				var renderer = node.AddComponent<MeshRenderer>();
				string key = item.kind + "/" + string.Join(",", item.color) + "/" + item.metal + "/" + item.rough;
				if (!materials.ContainsKey(key))
					materials[key] = Save(MakeMaterial(item), "Surface" + materials.Count + ".mat");
				renderer.sharedMaterial = materials[key];
				if (item.color[3] < 1) renderer.shadowCastingMode = ShadowCastingMode.Off;
			}
			world.SetActive(i == 0);
		}
		runner.smoke = smoke.ToArray();
	}

	public static void Create()
	{
		AssetDatabase.Refresh();
		var model = (ModelImporter)AssetImporter.GetAtPath("Assets/Run.fbx");
		model.animationType = ModelImporterAnimationType.Legacy;
		model.SaveAndReimport();
		if (!AssetDatabase.IsValidFolder("Assets/Generated")) AssetDatabase.CreateFolder("Assets", "Generated");
		var data = ScriptableObject.CreateInstance<UniversalRendererData>();
		data.renderingMode = RenderingMode.ForwardPlus;
		Save(data, "Renderer.asset");
		var urp = UniversalRenderPipelineAsset.Create(data);
		urp.mainLightShadowmapResolution = 2048;
		urp.shadowDistance = 24;
		urp.shadowCascadeCount = 3;
		urp.msaaSampleCount = 4;
		urp.renderScale = 1;
		urp.supportsHDR = true;
		Save(urp, "Universal.asset");
		GraphicsSettings.defaultRenderPipeline = urp;
		QualitySettings.renderPipeline = urp;
		QualitySettings.vSyncCount = 0;
		PlayerSettings.colorSpace = ColorSpace.Linear;
		PlayerSettings.defaultScreenWidth = 1920;
		PlayerSettings.defaultScreenHeight = 1080;
		PlayerSettings.fullScreenMode = FullScreenMode.Windowed;
		PlayerSettings.SetGraphicsAPIs(BuildTarget.StandaloneWindows64, new[] { GraphicsDeviceType.Vulkan });
		var scene = EditorSceneManager.NewScene(NewSceneSetup.EmptyScene, NewSceneMode.Single);
		var driver = new GameObject("Reference");
		var runner = driver.AddComponent<Reference>();
		runner.fixture = Asset<TextAsset>("Fixtures.json");
		runner.pipeline = UnityEditor.PackageManager.PackageInfo.FindForAssembly(typeof(UniversalRenderPipeline).Assembly).version;
		runner.renderingMode = data.renderingMode.ToString();
		var view = new GameObject("Main Camera").AddComponent<Camera>();
		view.enabled = false;
		view.fieldOfView = 40;
		view.nearClipPlane = .1f;
		view.farClipPlane = 60;
		view.allowMSAA = true;
		view.aspect = 1920f / 1080;
		view.GetUniversalAdditionalCameraData().renderPostProcessing = false;
		view.transform.SetPositionAndRotation(new Vector3(0, 2.85f, -8), Quaternion.Euler(11, 0, 0));
		runner.view = view;

		var sun = new GameObject("Sun").AddComponent<Light>();
		sun.type = LightType.Directional;
		sun.shadows = LightShadows.Soft;
		sun.color = new Color(1, .94f, .85f);
		sun.intensity = 2.4f / Mathf.PI;
		float x = Mathf.Deg2Rad * 50, y = Mathf.Deg2Rad * -30;
		sun.transform.rotation = Quaternion.LookRotation(new Vector3(Mathf.Sin(y),
			-Mathf.Sin(x)*Mathf.Cos(y), -Mathf.Cos(y)*Mathf.Cos(x)));
		RenderSettings.sun = sun;
		var importer = (TextureImporter)AssetImporter.GetAtPath("Assets/Sky.png");
		importer.textureShape = TextureImporterShape.TextureCube;
		importer.generateCubemap = TextureImporterGenerateCubemap.Cylindrical;
		var skySettings = new TextureImporterSettings();
		importer.ReadTextureSettings(skySettings);
		skySettings.cubemapConvolution = TextureImporterCubemapConvolution.Specular;
		importer.SetTextureSettings(skySettings);
		importer.SaveAndReimport();
		var sky = new Material(Shader.Find("Skybox/Cubemap"));
		sky.SetTexture("_Tex", Asset<Cubemap>("Sky.png"));
		RenderSettings.skybox = Save(sky, "Sky.mat");
		RenderSettings.defaultReflectionMode = DefaultReflectionMode.Custom;
		RenderSettings.customReflectionTexture = Asset<Cubemap>("Sky.png");
		RenderSettings.ambientMode = AmbientMode.Trilight;
		RenderSettings.ambientSkyColor = new Color(.36f, .43f, .52f);
		RenderSettings.ambientEquatorColor = new Color(.274f, .3f, .335f);
		RenderSettings.ambientGroundColor = new Color(.208f, .208f, .208f);
		Populate(runner, JsonUtility.FromJson<Fixture>(runner.fixture.text));
		AssetDatabase.SaveAssets();
		EditorSceneManager.SaveScene(scene, "Assets/Reference.unity");
		var report = BuildPipeline.BuildPlayer(new BuildPlayerOptions
		{
			scenes = new[] { "Assets/Reference.unity" }, target = BuildTarget.StandaloneWindows64,
			locationPathName = "Build/Reference.exe", options = BuildOptions.None
		});
		if (report.summary.result != BuildResult.Succeeded) throw new Exception("Reference player build failed");
	}
}
