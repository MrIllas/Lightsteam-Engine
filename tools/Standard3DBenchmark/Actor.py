"""Run a textured Vault walk cycle through the Eternal Temple courtyard gate."""

import argparse
from pathlib import Path
import shutil

from Lightsteam import Read, Run, Save
from Lighting import Attach, RefreshPlayer
from Player import Compile, repo
from Run import Record, Repeat, SaveFrames
from Scenes import Fixtures, Identifier


pack = Path("Quirky Series - Animals Mega Pack Vol 1/Quirky Series/Ultimate Pack Vol.1/Mega Pack Vol.1/Forest Vol.1")
scenePath = Path("Assets/Scenes/Courtyard.sc")


def Prepare(project, source, vault, runner):
	if project.exists() and any(project.iterdir()):
		raise FileExistsError(project)
	if b"LIGHTSTEAM_BENCHMARK_IMPORT" not in runner.read_bytes():
		raise RuntimeError("The Release test build must support hidden benchmark import.")
	project.mkdir(parents=True, exist_ok=True)
	shutil.copy2(source / "imgui.ini", project)
	for name in ("Assets", "Project", "Resources"):
		shutil.copytree(source / name, project / name)
	info = Read(source / "project.lightsteam")
	info["name"] = "Temple Fox"
	Save(project / "project.lightsteam", info)
	settings = Read(source / "BuildSettings.json")
	settings["game"].update(product="TempleFox", gameId=Identifier("TempleFox"), compressed=False)
	settings["output"] = "Builds"
	Save(project / "BuildSettings.json", settings)
	# The animation FBX includes its own matching skinned fox mesh and material.
	for name in ("Animations/Fox_Animations.fbx", "Textures/T_Fox.png"):
		shutil.copy2(vault / pack / name, project / "Assets")
	Run([runner, "--vulkan-smoke"], project, "fox-import.log")


def Doorway():
	# Hand-authored indirect E/pi samples at five distances along the road.
	# Keep both halves of the arch on the same sky lighting. The grid covers the
	# moving actor's bounds center, above the static base of the gate.
	slices = [
		[[.35, .39, .50], [.28, .34, .46], [.52, .57, .69], [.47, .54, .67]],
		[[.17, .18, .24], [.14, .16, .22], [.30, .32, .41], [.25, .28, .37]],
		[[.15, .12, .10], [.11, .13, .17], [.23, .23, .27], [.21, .24, .31]],
		[[.37, .22, .12], [.32, .22, .16], [.39, .33, .29], [.33, .32, .32]],
		[[.63, .42, .24], [.57, .36, .20], [.65, .56, .48], [.56, .50, .45]],
	]
	return dict(origin=[-1.6, .51, -21.2], spacing=[2.1, 1.0, 2], size=[2, 2, 5],
		samples=[sample for plane in slices for sample in plane])


def Scene(project, source):
	assets = project / "Assets"
	model = Read(assets / "Fox_Animations.fbx.meta")
	imported = Read(project / model["Project Filepath"])
	clip = next(c for c in imported["Animation"]["clips"] if c[0] == "Walk")
	palette = Read(assets / "T_Fox.png.meta")["UUID"]
	material = Read(assets / "Fox_Animations_Material_0.material")
	actor = imported["Model"]
	mesh = actor[1]["Components"][1]
	if material["Properties"].get("albedo") != palette or mesh["Material Uuid"] != material["UUID"] or mesh["Skin"] != 0:
		raise RuntimeError("Expected a skinned Quirky fox with the imported T_Fox palette.")

	scene = Read(source / scenePath)["GameObjects"]
	scene[0]["LightProbes"] = Doorway()
	scene[1]["Components"][0].update(Position=[1.03, 1.4, -10.6], Rotation=[-2.2, 15, 0])
	scene[1]["Components"][1]["Camera"]["fov"] = 47
	actor[0].update(Name="Fox", Parent_UUID=scene[0]["UUID"])
	actor[0]["Components"][0].update(Position=[-.55, -.012, -17.18], Scale=[1.75] * 3)
	actor[0]["Components"][1]["Animator"]["clip"] = "Walk"
	# Relocate the two foreground lanterns and their matching lights to the gate.
	for index, obj in enumerate(scene):
		if not obj["Name"].startswith("Lantern_04") or "part" in obj["Name"]:
			continue
		transform = obj["Components"][0]
		x, _, z = transform["Position"]
		if z != 1:
			continue
		x = -.5 + (1.6 if x > 0 else -1.6)
		transform.update(Position=[x, -.13, -14.13], Scale=[59] * 3)
		lamp = scene[index + 2]["Components"]
		lamp[0]["Position"] = [x, .9, -14.13]
		lamp[1]["Light"].update(intensity=4.5, range=3)
	scene.extend(actor)
	Attach(project, project / scenePath, scene, generated=True)
	Save(project / scenePath, dict(GameObjects=scene))
	return scene, clip[1]


def Motion(duration):
	fixture = Fixtures()
	actor = dict(name="Fox", motion="Walk", clip="Walk", distance=5.8, timeScale=duration)
	fixture["scenes"] = [dict(name="Fox", relative=True, pan=.56, items=[actor])]
	for index, pose in enumerate(fixture["poses"]):
		# Animator::Seek clamps to the clip length. Five strides over two seconds
		# keep this 0.417-second walk cycle close to its authored cadence.
		pose.update(walk=index / 120 - .5, time=index % 24 / 24, camera=index / 60 - 1)
	fixture["captures"] = [0, 18, 30, 54, 71, 87, 104, 119]
	return fixture


def Main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("source", type=Path, help="An existing editable Vault.py Courtyard project")
	parser.add_argument("project", type=Path, help="A fresh disposable folder for the fox scene")
	parser.add_argument("--vault", type=Path, default=Path.home() / "Documents/Lightsteam/Vault/Vault Ready")
	parser.add_argument("--build", type=Path, default=repo / "Tests/Build")
	parser.add_argument("--driver", type=Path)
	parser.add_argument("--reuse", action="store_true", help="Refresh the scene in an existing loose fox export.")
	parser.add_argument("--preview", action="store_true")
	parser.add_argument("--runs", type=int, default=3)
	args = parser.parse_args()
	source, project = args.source.resolve(), args.project.resolve()
	if source == project or project.is_relative_to(source) or Read(source / "project.lightsteam")["name"] != "Courtyard":
		parser.error("Choose a generated Courtyard source and an independent destination.")
	runner = args.build.resolve() / "Release/x64/LightsteamTests.exe"
	if not args.reuse:
		Prepare(project, source, args.vault, runner)
	elif Read(project / "project.lightsteam")["name"] != "Temple Fox":
		parser.error("Expected a disposable Temple Fox project.")
	scene, duration = Scene(project, source)
	player = project / "Builds/TempleFox"
	if not args.reuse:
		Run([runner, "--vulkan-smoke"], project, "scenes.log")
		Run([runner, "--build-game"], project, "build.log")
	else:
		RefreshPlayer(project / scenePath, player)
	driver = args.driver or Compile(project / "Native", args.build.resolve())
	shutil.copy2(driver, player / "StandardPlayer.exe")
	fixture = Motion(duration)
	if args.preview:
		fixture.update(samples=6, warmup=6)
	Save(player / "Fixtures.json", fixture)
	Run([player / "StandardPlayer.exe"], player, "fox.log")
	output = project / "Results"
	if args.preview:
		SaveFrames(output, fixture, player, False)
	else:
		Record(output, fixture, player, "Fox", scene=scene)
		Repeat(output, player, "Fox", args.runs)
	print(output)


if __name__ == "__main__":
	Main()
