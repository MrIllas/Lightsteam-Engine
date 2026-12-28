"""Exercise a loose Vault Courtyard player without modifying its files."""
import argparse
import hashlib
import math
import shutil
import struct
import tempfile
from copy import deepcopy
from pathlib import Path

import numpy as np

from Lightsteam import Node, Read, Run, Save
from Player import Compile, repo
from Run import Digest, Driver, SaveFrames
from Scenes import Fixtures, Identifier


def Variant(data, index, count):
	"""Vary a Vault plant's proportions, keeping tangent space, atlas UVs and index data."""
	tag, version, stride, indices, vertices = struct.unpack_from("<5I", data)
	offset = 20 + indices * 4
	if (tag, version, stride) != (0x484D534C, 2, 72) or len(data) != offset + vertices * stride + 28:
		raise ValueError("Expected a Lightsteam v2 mesh from the current Vault export")
	result = bytearray(data)
	values = np.ndarray((vertices, 18), "<f4", buffer=result, offset=offset)
	position = values[:, :3]
	low, high = position.min(0), position.max(0)
	center = (low + high) / 2
	center[1] = low[1]
	position -= center
	stretch = np.array([1 + .15 * math.sin(index), .65 + .6 * index / count, 1 + .2 * math.cos(index)])
	position *= stretch
	for vector, factor in [(values[:, 3:6], 1 / stretch), (values[:, 8:11], stretch)]:
		vector *= factor
		vector /= np.maximum(1e-8, np.linalg.norm(vector, axis=1, keepdims=True))
	if not np.isfinite(values).all():
		raise ValueError("Non-finite plant geometry")
	struct.pack_into("<6f", result, len(result) - 24, *position.min(0), *position.max(0))
	return result, indices // 3


def Populate(data, nodes, count):
	database = Read(data / "ResourceDatabase.json")
	plants = []
	for prefix in ["Grass_01 ", "Bush_01 "]:
		node = next(item for item in nodes if item["Name"].startswith(prefix) and " part " in item["Name"])
		mesh = node["Components"][1]
		resource = database[mesh["Mesh Uuid"]]
		plants.append((mesh, resource, (data / resource["path"]).read_bytes()))
	columns = math.ceil(math.sqrt(count))
	digests = set()
	triangles = 0
	for i in range(count):
		mesh, resource, source = plants[i % len(plants)]
		label = f"Vault plant {i}"
		key = Identifier(label + ".mesh")
		path = f"Meshes/{key}.mh"
		output, faces = Variant(source, i, count)
		triangles += faces
		digests.add(hashlib.sha256(output).digest())
		(data / path).write_bytes(output)
		database[key] = dict(resource, path=path, name=label)
		column = (i % columns + .5) / columns
		x = (column - .5) * 13 + (-1.25 if column < .5 else 1.25)
		z = 3.8 - 21 * (i // columns + .5) / math.ceil(count / columns)
		renderer = dict(mesh, **{"Mesh Uuid": key})
		nodes.append(Node(nodes[0]["UUID"], label, [x, -.27, z], [38 if i % 2 == 0 else 26] * 3,
			renderer, (0, i * 137 % 360, 0)))
	if len(digests) != count:
		raise ValueError("Duplicate mesh data in the dense geometry fixture")
	Save(data / "ResourceDatabase.json", database)
	return dict(uniqueMeshes=count, addedTriangles=triangles)


def Turnover(nodes):
	actors = []
	for i in range(32):
		x = (i % 8 - 3.5) * 1.15
		z = -.5 - 1.25 * (i // 8)
		label = f"Moving lamp {i}"
		light = dict(type="Point" if i % 8 == 3 else "Spot", intensity=2.3, range=4.5,
			color=[1, .57, .22] if i % 2 else [.25, .6, 1], shadows=True,
			shadowResolution=256, shadowDistance=30, spotAngle=82, innerSpotAngle=58)
		nodes.append(Node(nodes[0]["UUID"], label, [x, 2.45, z], [1] * 3, dict(Type=8, Light=light), (90, 0, 0)))
		actors.append(dict(name=label, motion="Orbit", distance=4, phase=math.tau * (i * 13 % 32) / 32))
	return actors


def CameraPath():
	fixture = Fixtures()
	for i, pose in enumerate(fixture["poses"]):
		angle = i * math.tau / len(fixture["poses"])
		pose.update(camera=1.6 * math.sin(angle), yaw=11 * math.sin(angle), travel=1.4 * (math.cos(angle) - 1))
		if i >= 60:
			pose["camera"] += 1.5
			pose["yaw"] -= 14
	return fixture


def Verify(row, name, samples, unique):
	if row["scene"] != name or row["output"] != [1920, 1080] or row["raster"] != row["output"]:
		raise ValueError("Unexpected scene or output resolution")
	if row["validation"] or not row["offscreen"] or row["samplesAA"] != 4 or not row["ambientOcclusion"]:
		raise ValueError("Unexpected render settings")
	if not row.get("peakTextureBytes") or not row.get("peakAttachmentBytes"):
		raise ValueError("Rebuild the private Release driver with image telemetry")
	timers = [row["frame"], row["cpuExcludingFence"]]
	timers.extend(row["gpu"][stage] for stage in ("graphics", "shadow", "occlusionDepth", "ambientOcclusion", "bloom"))
	if any(timer["samples"] != samples or timer["p95Ms"] <= 0 for timer in timers):
		raise ValueError("Missing or incomplete CPU/GPU timings for " + name)
	if name == "ShadowTurnover":
		atlas = row["shadowAtlas"]
		if atlas["frames"] != samples or not atlas["peakUnallocated"] or atlas["peakTiles"] > 16:
			raise ValueError("Missing shadow pressure or invalid atlas budget")
		if samples >= 120 and (atlas["changes"] < 5 or atlas["entries"] < 10):
			raise ValueError("Expected moving lights to replace shadow residents")
	if name == "DenseGeometry" and row["uniqueColorMeshes"]["min"] < unique // 2:
		raise ValueError("Too few unique meshes actually reached the color pass")


def Measure(args, player, executable):
	data = player / "Game_Data"
	path = data / "Scenes/Courtyard.sc"
	base = Read(path)
	manifest = Read(data / "GameConfig.json")
	if manifest["scenes"][0] != "Scenes/Courtyard.sc" or manifest.get("compressed"):
		raise ValueError("Expected an uncompressed Courtyard player exported by Vault.py")
	shutil.copy2(executable, player / "StandardPlayer.exe")
	report = dict(driver=Driver(), executableSha256=hashlib.sha256(executable.read_bytes()).hexdigest(),
		baseScene=Digest(base), runs=args.runs, warmup=args.warmup, samples=args.samples, timings=[])
	for name in ["Courtyard", "CameraTravel", "ShadowTurnover", "DenseGeometry"]:
		scene = deepcopy(base)
		nodes = scene["GameObjects"]
		fixture = Fixtures() if name == "Courtyard" else CameraPath()
		items = Turnover(nodes) if name == "ShadowTurnover" else []
		if name == "DenseGeometry":
			report["geometry"] = Populate(data, nodes, args.meshes)
		quality = dict(overrideQuality=True, ambientOcclusion=2, occlusionSamples=8, occlusionRadius=.45,
			samples=4, fxaa=False, renderScale=1, bloom=.09)
		fixture.update(frameSeries=True, warmup=args.warmup, samples=args.samples, captures=[0, 30, 59, 60, 90],
			scenes=[dict(name=name, items=items, relative=True, quality=quality)])
		Save(path, scene)
		Save(player / "Fixtures.json", fixture)
		Save(args.results / (name + ".json"), fixture)
		for run in range(args.runs):
			Run([player / "StandardPlayer.exe"], player, "stress.log")
			row, = Read(player / "Results.json")
			Verify(row, name, args.samples, args.meshes)
			if not run:
				SaveFrames(args.results, fixture, player, False)
			report["timings"].append(dict(run=run + 1, **row))
			Save(args.results / "Report.json", report)
			print(f"{name} {run + 1}  {row['fps']:.1f} FPS  p95 frame {row['frame']['p95Ms']:.2f} ms  "
				f"CPU excluding fence {row['cpuExcludingFence']['p95Ms']:.2f} ms  "
				f"GPU graphics {row['gpu']['graphics']['p95Ms']:.2f} ms  "
				f"textures {row['peakTextureBytes'] / 2**20:.1f} MiB  attachments {row['peakAttachmentBytes'] / 2**20:.1f} MiB",
				flush=True)


def Main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("player", type=Path, help="Loose Courtyard player exported by Vault.py")
	parser.add_argument("results", type=Path, help="Fresh report and capture folder")
	parser.add_argument("--driver", type=Path)
	parser.add_argument("--runs", type=int, default=1)
	parser.add_argument("--samples", type=int, default=600)
	parser.add_argument("--warmup", type=int, default=120)
	parser.add_argument("--meshes", type=int, default=512)
	args = parser.parse_args()
	if min(args.samples, args.warmup, args.runs, args.meshes) < 1:
		parser.error("Expected positive sample, warmup, run and mesh counts")
	args.results = args.results.resolve()
	args.results.mkdir(parents=True, exist_ok=False)
	with tempfile.TemporaryDirectory(prefix="Vault-Pressure-") as work:
		current = Path(work)
		player = current / "Player"
		shutil.copytree(args.player, player, ignore=shutil.ignore_patterns("Frames", "*.log"))
		driver = args.driver or Compile(current / "Native", repo / "Tests/Build")
		Measure(args, player, driver)


if __name__ == "__main__":
	Main()
