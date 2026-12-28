"""Add an editable, prepared-lighting comparison to a fresh copy of the Vault apothecary."""
from pathlib import Path
import argparse
import os
import shutil
import struct

import numpy as np
from PIL import Image

from Lightsteam import Read, Run, Save
from Lighting import Attach
from Player import Compile, repo
from Run import Record, Repeat, SaveFrames
from Scenes import Fixtures


def Irradiance(x, y, z):
	# Authored E/pi in linear RGB. Cool daylight spills in from the left and
	# the doorway. Warm indirect light comes from the shelves and counter.
	def Lobe(cx, cy, cz, width):
		return np.exp(-((x - cx)**2 + (y - cy)**2 + (z - cz)**2) / width)

	window = Lobe(-2.8, 1.2, .4, 5.2)
	door = Lobe(0., 1., -3.2, 4.)
	shelves = Lobe(2., .9, .45, 3.3)
	counter = Lobe(-.64, 1.15, .12, 1.4)
	return np.stack((
		.095 + .12*window + .36*door + .37*shelves + .22*counter,
		.080 + .21*window + .32*door + .14*shelves + .10*counter,
		.070 + .34*window + .27*door + .05*shelves + .04*counter
	), axis=-1)


def Prepare(source, project, runner):
	project.mkdir(parents=True, exist_ok=False)
	for folder in ("Assets", "Project", "Resources"):
		shutil.copytree(source / folder, project / folder)
	for filename in ("project.lightsteam", "BuildSettings.json", "imgui.ini"):
		shutil.copy2(source / filename, project)
	assets = project / "Assets"
	scene = Read(assets / "Scenes/Interior.sc")["GameObjects"]
	scene[0]["LightProbes"] = dict(origin=[-3.1, -.2, -3.1], spacing=[1.55, 1.5, 1.55], size=[5, 4, 9],
		samples=[Irradiance(-3.1 + 1.55*x, -.2 + 1.5*y, -3.1 + 1.55*z).round(5).tolist()
			for z in range(9) for y in range(4) for x in range(5)])

	# Two six-metre modules share the same mesh and material. Store their
	# different lighting in padded halves of one atlas with dedicated UVs.
	axis = np.linspace(-3, 3, 128)
	x, z = np.meshgrid(axis, axis[::-1])
	panels = []
	for offset in (0, 6):
		field = Irradiance(x, 0., z + offset)
		panels.append(np.pad(field, ((4, 4), (4, 4), (0, 0)), mode="edge"))
	atlas = assets / "PavingIrradiance.png"
	Image.fromarray(np.rint(255 * np.hstack(panels)).astype("uint8")).save(atlas)
	Run([runner, "--vulkan-smoke"], project, "atlas.log")
	metadata = atlas.with_suffix(".png.meta")
	texture = Read(metadata)
	texture.update(Linear=True, Mipmaps=False)
	Save(metadata, texture)
	os.utime(atlas)
	mesh = Read(assets / "Building_Floor_01.fbx.meta")["Model Meshes"][0]
	data = (project / mesh["Project Path"]).read_bytes()
	_, _, stride, indices, vertices = struct.unpack_from("<5I", data)
	points = np.ndarray((vertices, 3), "<f4", buffer=data, offset=20 + indices*4, strides=(stride, 4))
	if vertices != 4 or indices != 6 or np.ptp(points[:, 1]) > 1e-6:
		raise ValueError("Expected the original Vault floor mesh")
	uv = points[:, (0, 2)]
	uv = (uv - uv.min(0)) / np.ptp(uv, axis=0)
	for i, floor in enumerate([node for node in scene if node["Name"].startswith("Building_Floor_01 ")
			and " part " in node["Name"]][:2]):
		surface = floor["Components"][1]
		if surface["Mesh Uuid"] != mesh["Uuid"]:
			raise ValueError("Unexpected floor slot")
		surface["Lightmap"] = dict(atlas=texture["UUID"], uv=2, gain=1.,
			coordinates=uv.flatten().tolist(), transform=[128/272, 128/136, i*.5 + 4/272, 4/136])
	Attach(project, assets / "Scenes/Bounce.sc", scene, generated=True)
	Save(assets / "Scenes/Bounce.sc", dict(GameObjects=scene))
	settings = Read(project / "BuildSettings.json")
	settings["game"]["scenes"] = ["Assets/Scenes/Bounce.sc", "Assets/Scenes/Interior.sc"]
	Save(project / "BuildSettings.json", settings)
	Save(project / "project.lightsteam", dict(format=1, name="Apothecary lighting", engineVersion="0.4.1"))
	Run([runner, "--vulkan-smoke"], project, "scenes.log")
	Run([runner, "--build-game"], project, "export.log")
	return scene


def Main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("source", type=Path, help="Apothecary project from Vault.py Interior")
	parser.add_argument("project", type=Path, help="Fresh working folder")
	parser.add_argument("--runner", type=Path, default=repo / "Tests/Build/Release/x64/LightsteamTests.exe")
	parser.add_argument("--driver", type=Path)
	parser.add_argument("--runs", type=int, default=3)
	args = parser.parse_args()
	project = args.project.resolve()
	scene = Prepare(args.source.resolve(), project, args.runner.resolve())
	(game,) = list((project / "Builds").glob("*/Game_Data/GameConfig.json"))
	player = game.parents[1]
	driver = args.driver or Compile(project / "Native", repo / "Tests/Build")
	shutil.copy2(driver, player / "StandardPlayer.exe")
	output = project / "Results"
	fixture = Fixtures()
	fixture["scenes"] = [dict(name="Bounce", items=[])]
	Save(player / "Fixtures.json", fixture)
	Run([player / "StandardPlayer.exe"], player, "player.log")
	Record(output, fixture, player, "Bounce", scene=scene)
	Repeat(output, player, "Bounce", args.runs)
	fixture.update(samples=6, warmup=6, captures=[0])
	fixture["scenes"] = [dict(name="Irradiance", items=[], quality=dict(debugView=6)),
		dict(name="Original", items=[])]
	Save(player / "Fixtures.json", fixture)
	Run([player / "StandardPlayer.exe"], player, "debug.log")
	SaveFrames(output / "Bounce", fixture, player, False)
	print(output)


if __name__ == "__main__":
	Main()
