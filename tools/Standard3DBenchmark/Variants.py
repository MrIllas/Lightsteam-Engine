"""Build the Vault courtyard's additional Standard 3D verification views."""
import argparse
import base64
import math
import shutil
from copy import deepcopy
from pathlib import Path
import numpy as np
from PIL import Image

from Lightsteam import Node, Read, Run, Save
from Lighting import Attach
from Player import Compile, repo
from Run import Record, Repeat, SaveFrames
from Scenes import Fixtures, Identifier


def SurfaceGrid(assets):
	# A tessellated patch is the support for the engine water and mist shaders.
	# All environmental geometry and textures come from the Vault project.
	n = 96
	u, v = np.meshgrid(np.linspace(0, 1, n+1), np.linspace(0, 1, n+1))
	zero = np.zeros_like(u)
	p = np.stack((u-.5, zero, v-.5), axis=-1).astype("<f4")
	normal = np.stack((zero, zero+1, zero), axis=-1).astype("<f4")
	uv = np.stack((u, v), axis=-1).astype("<f4")
	origin = np.arange((n+1)**2).reshape(n+1, n+1)[:-1, :-1]
	indices = (origin[..., None] + [0, n+1, 1, 1, n+1, n+2]).astype("<u2")
	stream = bytearray()
	views = []
	accessors = []
	for data, kind in [(p, "VEC3"), (normal, "VEC3"), (uv, "VEC2"), (indices, "SCALAR")]:
		count = data.size if kind == "SCALAR" else data.size // data.shape[-1]
		accessors.append(dict(bufferView=len(views), componentType=5123 if kind == "SCALAR" else 5126,
			count=count, type=kind))
		views.append(dict(buffer=0, byteLength=data.nbytes, byteOffset=len(stream)))
		stream.extend(data.tobytes())
	accessors[0].update(min=[-.5, 0, -.5], max=[.5, 0, .5])
	primitive = dict(attributes=dict(POSITION=0, NORMAL=1, TEXCOORD_0=2), indices=3)
	uri = "data:application/octet-stream;base64," + base64.b64encode(stream).decode()
	Save(assets / "Surface.gltf", dict(asset=dict(version="2.0"), scene=0, scenes=[dict(nodes=[0])],
		nodes=[dict(mesh=0)], meshes=[dict(primitives=[primitive])], accessors=accessors,
		bufferViews=views, buffers=[dict(uri=uri, byteLength=len(stream))]))


def Prepare(project, source, vault, runner):
	if project.exists():
		raise FileExistsError("Choose a fresh destination " + str(project))
	project.mkdir(parents=True)
	assets = project / "Assets"
	shutil.copytree(source / "Assets", assets)
	shutil.copytree(source / "Project", project / "Project")
	Save(project / "project.lightsteam", dict(format=1, name="Temple", engineVersion="0.4.1"))
	Save(project / "BuildSettings.json", dict(game=dict(product="Temple", gameId=Identifier("Temple"),
		width=1920, height=1080, vsync=False, compressed=True, scenes=["Assets/Scenes/Courtyard.sc"]), output="Builds"))
	shutil.copytree(runner.parent / "Resources", project / "Resources")
	shutil.copy2(runner.parent / "Resources/Defaults/config.xml", project / "Resources")
	shutil.copy2(runner.parent / "Resources/Defaults/imgui.ini", project)
	for sourceFile in ("Breeze.shader", "Mist.shader"):
		shutil.copy2(Path(__file__).with_name(sourceFile), assets / sourceFile)
	text = (repo / "Source/ShaderSurfaces.h").read_text(encoding="utf-8-sig")
	water = text.split('waterTemplate = R"(', 1)[1].split(')";', 1)[0]
	(assets / "Water.shader").write_text(water.replace("Custom/NewShader", "Temple/Water"), encoding="utf-8")
	SurfaceGrid(assets)
	smoke = vault / "Eternal Temple/Eternal Temple/Textures/FX_Smoke_5x5_01.psd"
	with Image.open(smoke) as atlas:
		atlas.save(assets / "Mist.png")
	Run([runner, "--vulkan-smoke"], project, "import.log")

	def Asset(name):
		return Read(assets / (name + ".meta"))["UUID"]

	def Material(name, shader, properties, state=None):
		Save(assets / (name + ".material"), dict(Format=2, Name=name, UUID=Identifier("Temple." + name),
			Shader=shader, Properties=properties, State=state or {}))

	Material("Flood", Asset("Water.shader"), dict(color=[.04, .195, .21, .5], waveHeight=.035,
		wavelength=.145, waveSpeed=.012, distortion=.035, shoreFade=.15, roughness=.25,
		reflectionTint=[.57, .81, .89, 1]))
	Material("Mist", Asset("Mist.shader"), dict(albedo=Asset("Mist.png")))
	leaves = Read(assets / "Leaves.material")["Properties"]
	Material("Breeze", Asset("Breeze.shader"), dict(albedo=leaves["albedo"], cutoff=leaves["cutoff"]))
	architecture = Read(assets / "Architecture.material")["Properties"]
	Material("Paint", "Lightsteam/Cel", dict(albedo=architecture["albedo"], bands=4, highlight=.05))
	for name, metal, rough, tint in [("Bronze", 1, .085, [1, .76, .47, 1]), ("Pewter", .95, .53, [.83, .91, 1, 1])]:
		props = Read(assets / "Lantern.material")["Properties"]
		props.update(metallic=metal, roughness=rough, color=tint)
		Material(name, "Lightsteam/PBR", props)
	glass = Read(assets / "Lantern.material")["Properties"]
	glass.update(roughness=.12, color=[.64, .83, .91, .79])
	Material("SeaGlass", "Lightsteam/PBR", glass, dict(Blend="Alpha", ZWrite=False))
	Run([runner, "--vulkan-smoke"], project, "materials.log")

def Scenes(project, runner):
	assets = project / "Assets"
	base = Read(assets / "Scenes/Courtyard.sc")["GameObjects"]
	model = Read(assets / "Surface.gltf.meta")
	settings = Read(project / "BuildSettings.json")
	paths = []
	fixture = Fixtures()
	fixture["scenes"] = []

	def Material(name):
		return Read(assets / (name + ".material.meta"))["UUID"]

	for name in ("Water", "Stylized", "Reflections", "Motion", "Lights"):
		scene = deepcopy(base)
		root = scene[0]["UUID"]
		camera, view = scene[1]["Components"]
		options = view["Camera"]
		actors = []
		pan = 1

		def Surface(label, position, size, material, pitch=0):
			mesh = {"Type": 2, "Model Uuid": model["UUID"], "Mesh Uuid": model["Model Meshes"][0]["Uuid"],
				"Material Uuid": Material(material), "Normals": 0, "Normals_Magnitude": .25}
			scene.append(Node(root, label, position, size, mesh, [pitch, 0, 0]))

		def Replace(old, new):
			previous, replacement = Material(old), Material(new)
			for node in scene:
				for component in node["Components"]:
					if component.get("Material Uuid") == previous:
						component["Material Uuid"] = replacement

		if name == "Water":
			camera.update(Position=[-.35, 1.56, 6], Rotation=[-4, 0, 0])
			options.update(fogDensity=.012, saturation=1.12)
			Surface("Floodwater", [0, .28, -6], [14, 1, 28], "Flood")
			Replace("Lantern", "SeaGlass")
			for i in range(7):
				label = f"Drifting mist {i}"
				Surface(label, [-4.6 + i*1.45, .54, -3.1 - 2*math.cos(i)], [4, 1, 1.65], "Mist", -90)
				actors.append(dict(name=label, motion="Smoke"))
		if name in ("Motion", "Stylized"):
			Replace("Leaves", "Breeze")
			pan = 1.7
			if name == "Stylized":
				Replace("Architecture", "Paint")
				scene[2]["Components"][1]["Light"]["intensity"] *= .68
				options.update(saturation=1.12, contrast=1.05, outline=.35, outlineWidth=1)
			else:
				camera.update(Position=[1.6, 1.35, 5], Rotation=[6, 9, 0])
		if name == "Reflections":
			# Put neighboring metal finishes in the same direct and indirect light.
			camera.update(Position=[-.35, 1.18, 5.3], Rotation=[-3, 0, 0])
			pan = .7
			for i, node in enumerate([n for n in scene if n["Name"].startswith("Lantern_04 ") and " part " not in n["Name"]]):
				node["Components"][0].update(Position=[(i-2.5)*1.14 - .35, .005, .55 - abs(i-2.5)*.32], Scale=[65]*3)
				for child in scene:
					if child.get("Parent_UUID") == node["UUID"]:
						child["Components"][1]["Material Uuid"] = Material("Bronze" if i % 2 else "Pewter")
			options.update(fov=40, bloom=.045, exposure=.1)
		if name == "Lights":
			scene[2]["Components"][1]["Light"].update(intensity=.11)
			options.update(exposure=-1.85, fogDensity=.012, temperature=-.26)
			for i in range(96):
				x = (i%8 - 3.5) * 1.25
				z = 4 - 1.75*(i//8)
				tint = [1., .48, .16] if (i%8 < 4) else [.23, .62, 1.]
				light = dict(type="Point", intensity=2.1, range=2.5, color=tint)
				scene.append(Node(root, f"Fill {i}", [x, 1.25, z], [1]*3, dict(Type=8, Light=light)))
		path = "Assets/Scenes/" + name + ".sc"
		Attach(project, project / path, scene, generated=True)
		Save(project / path, dict(GameObjects=scene))
		paths.append(path)
		fixture["scenes"].append(dict(name=name, relative=True, pan=pan, items=actors))
	settings["game"]["scenes"] = paths
	Save(project / "BuildSettings.json", settings)
	Run([runner, "--vulkan-smoke"], project, "scenes.log")
	Run([runner, "--build-game"], project, "export.log")
	return fixture


def Main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("source", type=Path, help="Courtyard project produced by Vault.py")
	parser.add_argument("project", type=Path, help="Fresh working folder")
	parser.add_argument("--vault", type=Path, default=Path.home() / "Documents/Lightsteam/Vault/Vault Ready")
	parser.add_argument("--driver", type=Path)
	parser.add_argument("--preview", action="store_true")
	parser.add_argument("--runs", type=int, default=2)
	parser.add_argument("--resume", action="store_true", help="Rerun the same exported project")
	args = parser.parse_args()
	build = repo / "Tests/Build"
	runner = build / "Release/x64/LightsteamTests.exe"
	project = args.project.resolve()
	if not args.resume:
		Prepare(project, args.source.resolve(), args.vault, runner)
		Save(project / "Path.json", Scenes(project, runner))
	fixture = Read(project / "Path.json")
	(game,) = list((project / "Builds").glob("*/Game_Data/GameConfig.json"))
	player = game.parents[1]
	driver = args.driver or Compile(project / "Native", build)
	if args.preview:
		fixture.update(samples=6, warmup=6, captures=[0])
	shutil.copy2(driver, player / "StandardPlayer.exe")
	Save(player / "Fixtures.json", fixture)
	Run([player / "StandardPlayer.exe"], player, "player.log")
	output = project / "Results"
	if args.preview:
		SaveFrames(output, fixture, player, False)
	else:
		Record(output, fixture, player, "Temple")
		Repeat(output, player, "Temple", args.runs)
		reportFile = output / "Temple/Report.json"
		report = Read(reportFile)
		settings = report["settings"]
		for key in ("fov", "exposure", "directionalLight", "sunEulerXYZ"):
			settings.pop(key, None)
		settings["enhanced"] = True
		for row in report["timings"]:
			nodes = Read(project / ("Assets/Scenes/" + row["scene"] + ".sc"))["GameObjects"]
			row.update(camera=nodes[1]["Components"], sun=nodes[2]["Components"])
		Save(reportFile, report)
	print(output)


if __name__ == "__main__":
	Main()
