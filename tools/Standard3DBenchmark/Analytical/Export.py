"""Export private analytical tests in their own project."""
import os
import shutil

from Analytical import Enhanced
from Analytical.Geometry import Textures
from Lightsteam import InitialScene, Node, Read, Run, Save
from Player import Compile, repo
from Scenes import Identifier


def Prepare(project, runner, enhanced):
	assets = project / "Assets"
	assets.mkdir(exist_ok=True, parents=True)
	Save(project / "project.lightsteam", dict(format=1, name="StandardFixture", engineVersion="0.4.1"))
	Save(project / "BuildSettings.json", dict(game=dict(product="StandardFixture", gameId=Identifier("Game"),
		width=1920, height=1080, vsync=False, compressed=True, scenes=["Assets/Scenes/Daylight.sc"]), output="Builds"))
	Save(assets / "Scenes/Daylight.sc", dict(GameObjects=InitialScene()))
	(assets / "Studio.skybox").write_text("{}")
	(assets / "Bands.shader").write_text('''Shader "Reference/Bands"
{
	Properties
	{
		color ("Color", Color) = (1, 1, 1, 1)
	}
	HLSLPROGRAM
	#pragma surface Shade
	#include "Lightsteam.hlsl"
	float4 color;
	float4 Shade(SurfaceInput input, LightingContext context)
	{
		float band = step(0.35, context.normalWS.y);
		return float4(color.rgb * lerp(0.26, 0.88, band), color.a);
	}
	ENDHLSL
}
''')
	Textures(assets)
	if enhanced:
		Enhanced.Prepare(assets)
	for name in ("cube.fbx", "uvSphere.fbx", "quad.fbx"):
		shutil.copy2(repo / "Resources/Meshes/Primitives" / name, assets)
	shutil.copy2(repo / "Resources/Ember/Ember.glb", assets)
	shutil.copytree(runner.parent / "Resources", project / "Resources", dirs_exist_ok=True)
	shutil.copy2(runner.parent / "Resources/Defaults/config.xml", project / "Resources")
	shutil.copy2(runner.parent / "Resources/Defaults/imgui.ini", project)
	Run([runner, "--vulkan-smoke"], project, "import.log")


def Create(project, fixture, runner, enhanced=False, loose=False):
	assets = project / "Assets"

	def Meta(name):
		return Read(assets / (name + ".meta"))

	def Asset(name):
		return Meta(name)["UUID"]

	Save(assets / "Studio.skybox", dict(panorama=Asset("Sky.png"), irradianceIntensity=.65, specularIntensity=1))
	settings = {"Sky.png": dict(PrefilterEnvironment=True), "Leaf.png": dict(AlphaCutoff=.5)}
	if enhanced:
		settings["DetailNormal.png"] = dict(Linear=True, NormalMap=True)
		settings["Bake.png"] = dict(Linear=True)
	for path, values in settings.items():
		data = Meta(path)
		data.update(values)
		Save(assets / (path + ".meta"), data)
		# Reimport with the new texture settings.
		os.utime(assets / path)
	Run([runner, "--vulkan-smoke"], project, "textures.log")
	if enhanced:
		Save(assets / "Mark.material", Enhanced.Mark(Asset))
	actor = Read(project / Meta("Ember.glb")["Project Filepath"])["Model"]
	materials = {}
	for scene in fixture["scenes"]:
		for item in scene["items"]:
			if item["shape"] in ("point", "Ember"):
				continue
			kind = item["kind"]
			key = (kind, tuple(item["color"]), item["metal"], item["rough"], item["name"].endswith("-000-PBR"))
			if key not in materials:
				props = dict(color=item["color"])
				state = {}
				shader = "Lightsteam/PBR"
				if kind == "Cel":
					shader = "Lightsteam/Cel"
				elif kind == "Bands":
					shader = Asset("Bands.shader")
				else:
					props.update(metallic=item["metal"], roughness=item["rough"])
				if kind == "Leaf":
					props.update(cutoff=.5, albedo=Asset("Leaf.png"))
				if kind == "Smoke":
					props["albedo"] = Asset("Smoke.png")
				if kind in ("Water", "Glass", "Smoke"):
					state.update(Blend="Alpha", ZWrite=False)
				if item["shape"] == "quad":
					state["Cull"] = "Off"
				if enhanced:
					shader = Enhanced.Material(item, shader, props, Asset)
				name = f"{kind}{len(materials)}"
				Save(assets / (name + ".material"), dict(Format=2, Name=name,
					UUID=Identifier(name), Shader=shader, Properties=props, State=state))
				materials[key] = name
			item["material"] = materials[key]
	Run([runner, "--vulkan-smoke"], project, "materials.log")
	paths = []
	for scene in fixture["scenes"]:
		objects = InitialScene()
		root = objects[0]["UUID"]
		camera = objects[1]["Components"][1]["Camera"]
		camera.update(skybox=Asset("Studio.skybox"), clearFlags=1)
		for item in scene["items"]:
			shape = item["shape"]
			if shape == "Ember":
				actor[0]["Name"] = item["name"]
				actor[0]["Parent_UUID"] = root
				actor[0]["Components"][0].update(Position=item["pos"], Scale=item["scale"])
				objects.extend(actor)
				continue
			if shape == "point":
				component = dict(Type=8, Light=dict(type="Point", intensity=2, range=2.25, color=item["color"][:3]))
			else:
				model = Meta(shape + ".fbx")
				component = {"Type": 2, "Model Uuid": model["UUID"], "Mesh Uuid": model["Model Meshes"][0]["Uuid"],
					"Material Uuid": Asset(item["material"] + ".material"), "Normals": 0, "Normals_Magnitude": .25}
			objects.append(Node(root, item["name"], item["pos"], item["scale"], component))
		if enhanced:
			Enhanced.ApplyScene(objects, scene["name"], Asset, Meta, Node)
		paths.append("Assets/Scenes/" + scene["name"] + ".sc")
		Save(project / paths[-1], dict(GameObjects=objects))
	settings = Read(project / "BuildSettings.json")
	settings["game"].update(scenes=paths, compressed=not loose)
	Save(project / "BuildSettings.json", settings)
	Run([runner, "--vulkan-smoke"], project, "scenes.log")
	Run([runner, "--build-game"], project, "build.log")
	data = list((project / "Builds").rglob("GameConfig.json"))
	if len(data) != 1:
		raise RuntimeError(f"Expected one player under {project / 'Builds'}")
	return data[0].parents[1]


def Measure(project, fixture, build, enhanced=False, loose=False):
	runner = build / "Release/x64/LightsteamTests.exe"
	driver = Compile(project.parent / "Native", build)
	Prepare(project, runner, enhanced)
	destination = Create(project, fixture, runner, enhanced, loose)
	shutil.copy2(driver, destination / "StandardPlayer.exe")
	Save(destination / "Fixtures.json", fixture)
	Run([destination / "StandardPlayer.exe"], destination, "player.log")
	return destination
