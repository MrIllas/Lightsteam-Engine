"""Import local Vault fixtures into fresh, editable Standard 3D projects."""
import argparse
from importlib import import_module
from pathlib import Path
import os
import shutil
import struct

import numpy as np
from PIL import Image

from Lightsteam import InitialScene, Node, Read, Run, Save
from Lighting import Attach, RefreshPlayer
from Player import Compile, repo
from Run import Record, Repeat, SaveFrames
from Scenes import Fixtures, Identifier


def Prepare(project, module, vault, runner):
	name = module.__name__
	assets = project / "Assets"
	assets.mkdir(exist_ok=True, parents=True)
	scenePath = f"Assets/Scenes/{name}.sc"
	Save(project / "project.lightsteam", dict(format=1, name=name, engineVersion="0.4.1"))
	Save(project / "BuildSettings.json", dict(game=dict(product=name, gameId=Identifier(name),
		width=1920, height=1080, vsync=False, compressed=False, scenes=[scenePath]), output="Builds"))
	Save(project / scenePath, dict(GameObjects=InitialScene()))
	shutil.copytree(runner.parent / "Resources", project / "Resources", dirs_exist_ok=True)
	shutil.copy2(runner.parent / "Resources/Defaults/config.xml", project / "Resources")
	shutil.copy2(runner.parent / "Resources/Defaults/imgui.ini", project)
	for key, path in module.Models.items():
		shutil.copy2(vault / path, assets / (key + ".fbx"))
	settings = {}
	textures = {}
	for key, (color, normal, extra) in module.Materials.items():
		for prop, path in dict(albedo=color, normalMap=normal, **extra).items():
			if not isinstance(path, (str, Path)):
				continue
			if path in textures:
				if prop == "albedo" and extra.get("cutoff"):
					settings[textures[path]] = dict(AlphaCutoff=extra["cutoff"])
				continue
			texture = assets / (key + "_" + prop + ".png")
			textures[path] = texture
			with Image.open(vault / path) as image:
				# Preserve alpha and cap the working texture set at 2K for 1080p.
				image.thumbnail((2048, 2048), Image.Resampling.LANCZOS)
				image.save(texture, compress_level=1)
			if prop == "normalMap":
				settings[texture] = dict(Linear=True, NormalMap=True)
			elif prop == "albedo" and extra.get("cutoff"):
				settings[texture] = dict(AlphaCutoff=extra["cutoff"])
	if getattr(module, "Panorama", None):
		source = vault / module.Panorama
		if source.suffix.lower() == ".hdr":
			panorama = assets / "Day.hdr"
			shutil.copy2(source, panorama)
		else:
			panorama = assets / "Horizon.png"
			with Image.open(source) as image:
				image.thumbnail((2048, 1024), Image.Resampling.LANCZOS)
				image.save(panorama)
			settings[panorama] = dict(PrefilterEnvironment=True)
		Save(assets / "Day.skybox", {})
	Run([runner, "--vulkan-smoke"], project, "import.log")
	for path, values in settings.items():
		meta = path.with_suffix(".png.meta")
		data = Read(meta)
		data.update(values)
		Save(meta, data)
		os.utime(path)
	if getattr(module, "Panorama", None):
		settings = dict(panorama=Read(assets / (panorama.name + ".meta"))["UUID"],
			irradianceIntensity=.45, specularIntensity=.8, exposure=.75)
		settings.update(getattr(module, "Sky", {}))
		Save(assets / "Day.skybox", settings)
	for key, (color, normal, extra) in module.Materials.items():
		props = dict(color=[1, 1, 1, 1], roughness=.72, metallic=0)
		for prop, value in dict(albedo=color, normalMap=normal, **extra).items():
			if isinstance(value, (str, Path)):
				props[prop] = Read(textures[value].with_suffix(".png.meta"))["UUID"]
			elif value is not None:
				props[prop] = value
		Save(assets / (key + ".material"), dict(Format=2, Name=key, UUID=Identifier(key),
			Shader="Lightsteam/PBR", Properties=props, State={"Cull": "Off"} if props.get("cutoff") else {}))
	Run([runner, "--vulkan-smoke"], project, "materials.log")


def LoadModel(project, key, bindings):
	assets = project / "Assets"
	model = Read(assets / (key + ".fbx.meta"))
	parts = []
	points = []
	# These static Vault sets store submeshes in one shared local frame.
	for index, name in enumerate(bindings):
		if not name:
			continue
		mesh = model["Model Meshes"][index]
		data = (project / mesh["Project Path"]).read_bytes()
		_, _, stride, indices, vertices = struct.unpack_from("<5I", data)
		points.append(np.ndarray((vertices, 3), "<f4", buffer=data, offset=20 + indices*4, strides=(stride, 4)))
		parts.append({"Type": 2, "Model Uuid": model["UUID"], "Mesh Uuid": mesh["Uuid"],
			"Material Uuid": Read(assets / (name + ".material.meta"))["UUID"], "Normals": 0, "Normals_Magnitude": .25})
	points = np.concatenate(points)
	low, high = points.min(0), points.max(0)
	print(key, np.round(high - low, 5))
	center = (low + high) / 2
	center[1] = low[1]
	return parts, (-center).tolist()


def Create(project, module):
	scene = InitialScene()
	root = scene[0]["UUID"]
	camera = scene[1]["Components"][1]["Camera"]
	camera.update(overrideQuality=True, ambientOcclusion=2, occlusionRadius=.45, occlusionSamples=12,
		overridePost=True, toneMap=True, clearFlags=1)
	if getattr(module, "Panorama", None):
		camera.update(skybox=Read(project / "Assets/Day.skybox.meta")["UUID"])
	else:
		camera.update(daylight=1)
	models = {key: LoadModel(project, key, names) for key, names in module.Bindings.items()}

	def Place(modelName, x, y, z, yaw=0, scale=1, pitch=0, roll=0):
		parts, offset = models[modelName]
		name = f"{modelName} {len(scene):03}"
		if isinstance(scale, (int, float)):
			scale = [scale] * 3
		group = Node(root, name, [x, y, z], scale, {}, [pitch, yaw, roll])
		group["Components"].pop()
		scene.append(group)
		for index, part in enumerate(parts):
			scene.append(Node(group["UUID"], f"{name} part {index+1}", offset, [1]*3, part))
		return group

	def Point(x, y, z, color, intensity, radius):
		component = dict(Type=8, Light=dict(type="Point", intensity=intensity, range=radius, color=color))
		light = Node(root, f"Lamp {len(scene)}", [x, y, z], [1]*3, component)
		scene.append(light)
		return light

	module.Build(scene, Place, Point)
	path = project / f"Assets/Scenes/{module.__name__}.sc"
	Attach(project, path, scene, generated=True)
	Save(path, dict(GameObjects=scene))
	return scene


def Main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("scene", choices=["Courtyard", "Interior"])
	parser.add_argument("project", type=Path)
	parser.add_argument("--vault", type=Path, default=Path.home() / "Documents/Lightsteam/Vault/Vault Ready")
	parser.add_argument("--build", type=Path, default=repo / "Tests/Build")
	parser.add_argument("--driver", type=Path)
	parser.add_argument("--preview", action="store_true")
	parser.add_argument("--export", action="store_true", help="Export another complete loose player for the generated fixture.")
	parser.add_argument("--reuse", action="store_true", help="Update the generated scene only in a disposable work project.")
	parser.add_argument("--runs", type=int, default=1)
	args = parser.parse_args()
	module = import_module(args.scene)
	project = args.project.resolve()
	build = args.build.resolve()
	runner = build / "Release/x64/LightsteamTests.exe"
	if b"LIGHTSTEAM_BENCHMARK_IMPORT" not in runner.read_bytes():
		raise RuntimeError("The Release test build must support hidden benchmark import.")
	if not args.reuse:
		if project.exists() and any(project.iterdir()):
			raise FileExistsError(project)
		Prepare(project, module, args.vault, runner)
	elif not (project / "project.lightsteam").exists() or Read(project / "project.lightsteam")["name"] != args.scene:
		raise ValueError("Expected this scene's generated project.")
	scene = Create(project, module)
	if args.reuse and args.preview and not args.export:
		destination = max((project / "Builds").glob("*/Game_Data/GameConfig.json"),
			key=lambda path: path.stat().st_mtime).parents[1]
		relative = Path("Scenes") / (args.scene + ".sc")
		RefreshPlayer(project / "Assets" / relative, destination)
	else:
		Run([runner, "--vulkan-smoke"], project, "scenes.log")
		before = set((project / "Builds").glob("*/Game_Data/GameConfig.json"))
		Run([runner, "--build-game"], project, "build.log")
		(output,) = set((project / "Builds").glob("*/Game_Data/GameConfig.json")) - before
		destination = output.parents[1]
	driver = args.driver or Compile(project / "Native", build)
	shutil.copy2(driver, destination / "StandardPlayer.exe")
	fixture = Fixtures()
	fixture["scenes"] = [dict(name=args.scene, items=[])]
	if args.preview:
		fixture.update(samples=6, warmup=6, captures=[0])
	Save(destination / "Fixtures.json", fixture)
	Run([destination / "StandardPlayer.exe"], destination, "player.log")
	output = project / "Results"
	if args.preview:
		SaveFrames(output, fixture, destination, False)
	else:
		Record(output, fixture, destination, args.scene, scene=scene)
		Repeat(output, destination, args.scene, args.runs)
	print(output)


if __name__ == "__main__":
	Main()
