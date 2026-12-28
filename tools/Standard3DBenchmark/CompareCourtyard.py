"""Compare two exported Release players on identical Vault geometry and camera settings."""
import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile

from Lightsteam import Read, Run, Save
from Run import Compare, Digest, Record, Repeat
from Scenes import Fixtures


scenePath = Path("Game_Data/Scenes/Courtyard.sc")


def CommonScene(scene, data=None):
	root = scene["GameObjects"][0]
	camera = scene["GameObjects"][1]["Components"][1]["Camera"]
	if root.get("Lighting"):
		if not data:
			raise ValueError("Supply the exported Game_Data directory for a scene-linked comparison")
		lighting = Read(data / Read(data / "ResourceDatabase.json")[root.pop("Lighting")]["path"])
		root["Ambient"] = lighting["ambient"]
		camera["skybox"] = lighting["skybox"]
	for key in ("overrideQuality", "ambientOcclusion", "occlusionRadius", "occlusionSamples",
		"daylight", "fogDensity", "fogHeight", "fogFalloff", "fogColor"):
		camera.pop(key, None)
	return scene


def Resources(root):
	data = root / "Game_Data"
	return {path.relative_to(data).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
		for folder in ("Meshes", "Materials", "Textures") for path in (data / folder).rglob("*") if path.is_file() and path.suffix != ".lighting"}


def Validate(before, current):
	common = CommonScene(Read(current / scenePath), current / "Game_Data")
	if common != Read(before / scenePath):
		raise ValueError("Both players must use the exact same scene with only AO, fog and daylight fields omitted in Before")
	if Resources(before) != Resources(current):
		raise ValueError("Meshes, materials or textures differ between exports")
	for source in (before, current):
		if not (source / "StandardPlayer.exe").is_file() or Read(source / "Game_Data/GameConfig.json")["compressed"]:
			raise ValueError("Expected loose data and a matching instrumented StandardPlayer.exe")
	return common


def Measure(before, current, destination, repeats):
	common = Validate(before, current)
	fixture = Fixtures()
	fixture["scenes"] = [dict(name="Courtyard", items=[], sceneDigest=Digest(common), assetsDigest=Digest(Resources(current)))]
	with tempfile.TemporaryDirectory(prefix="ls-compare-") as directory:
		after = Path(directory) / "After"
		shutil.copytree(current, after, ignore=shutil.ignore_patterns("Frames", "*.log"))
		Save(after / scenePath, common)
		for label, source in [("Before", before), ("After", after), ("Enhanced", current)]:
			Save(source / "Fixtures.json", fixture)
			Run([source / "StandardPlayer.exe"], source, "player.log")
			Record(destination, fixture, source, label, scene=Read(source / scenePath)["GameObjects"])
			Repeat(destination, source, label, repeats)
	Compare(destination, fixture)


if __name__ == "__main__":
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("before", type=Path)
	parser.add_argument("current", type=Path)
	parser.add_argument("output", type=Path)
	parser.add_argument("--runs", type=int, default=3)
	args = parser.parse_args()
	if args.runs < 1:
		parser.error("Expected at least one player run")
	Measure(args.before.resolve(), args.current.resolve(), args.output.resolve(), args.runs)
