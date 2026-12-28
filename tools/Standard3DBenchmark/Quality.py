"""Measure single-setting changes on a separate copy of the loose Vault courtyard player."""
import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile

from Lightsteam import Read, Run, Save
from Player import Compile, repo
from Run import Driver, SaveFrames
from Scenes import Fixtures


def Measure(directory, results, driver, samples=600, warmup=120):
	data = directory / "Game_Data"
	nodes = Read(data / "Scenes/Courtyard.sc")["GameObjects"]
	key = nodes[0].get("Lighting")
	if key:
		lighting = data / Read(data / "ResourceDatabase.json")[key]["path"]
		environment = Read(lighting)
	else:
		environment = nodes[1]["Components"][1]["Camera"]
	if not environment.get("fogDensity"):
		raise ValueError("Expected the enhanced Courtyard scene")
	fixture = Fixtures()
	fixture.update(samples=samples, warmup=warmup, captures=[0, 30])
	shutil.copy2(driver, directory / "StandardPlayer.exe")
	measurements = []
	executable = hashlib.sha256(driver.read_bytes()).hexdigest()
	for name, quality in [
		("Native", {}),
		("NoAA", dict(samples=1, fxaa=False)),
		("FXAA", dict(samples=1, fxaa=True)),
		("MSAA2", dict(samples=2, fxaa=False)),
		("Scale75", dict(renderScale=.75)),
		("Shadow512", dict(shadowLimit=512, shadowRange=26)),
		("AO4", dict(occlusionSamples=4)),
		("AO8", dict(occlusionSamples=8)),
		("NoAO", dict(ambientOcclusion=0)),
		("NoBloom", dict(bloom=0)),
		("NoFog", dict(fogDensity=0)),
		("Repeat", {}),
	]:
		settings = dict(overrideQuality=True, samples=4, fxaa=False, renderScale=1.,
			ambientOcclusion=2., occlusionSamples=12, occlusionRadius=.45)
		settings.update(quality)
		if key:
			Save(lighting, dict(environment, fogDensity=settings.get("fogDensity", environment["fogDensity"])))
		fixture["scenes"] = [dict(name=name, items=[], quality=settings)]
		Save(directory / "Fixtures.json", fixture)
		Run([directory / "StandardPlayer.exe"], directory, "quality.log")
		row, = Read(directory / "Results.json")
		expected = [round(settings["renderScale"] * dimension) for dimension in (1920, 1080)]
		if row["raster"] != expected or row["fxaa"] != settings["fxaa"]:
			raise ValueError("Unexpected quality fallback in " + name)
		if row["ambientOcclusion"] != bool(settings["ambientOcclusion"]):
			raise ValueError("Unexpected occlusion state in " + name)
		if row["ambientOcclusion"] != ("occlusionDepth" in row["gpu"]) or "opaqueCopy" in row["gpu"]:
			raise ValueError("Unexpected prepass or copy in " + name)
		if "peakTextureBytes" in row:
			half = row["ambientOcclusion"] and settings["occlusionSamples"] <= 8
			if half != ("ambientOcclusion" in row["gpu"]):
				raise ValueError("Unexpected occlusion resolution in " + name)
			if ("bloom" in row["gpu"]) != bool(settings.get("bloom", nodes[1]["Components"][1]["Camera"].get("bloom"))):
				raise ValueError("Unexpected bloom pass in " + name)
		SaveFrames(results, fixture, directory, False)
		measurements.append(dict(quality=settings, **row))
		Save(results / "Report.json", dict(driver=Driver(), executableSha256=executable, timings=measurements))
		print(name, row["samplesAA"], row["frame"]["p95Ms"], flush=True)


def Main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("player", type=Path, help="Loose player exported from Vault.py Courtyard")
	parser.add_argument("results", type=Path)
	parser.add_argument("--driver", type=Path)
	parser.add_argument("--samples", type=int, default=600)
	parser.add_argument("--warmup", type=int, default=120)
	args = parser.parse_args()
	if min(args.samples, args.warmup) < 1:
		parser.error("Expected positive sample and warmup counts")
	results = args.results.resolve()
	results.mkdir(parents=True, exist_ok=False)
	with tempfile.TemporaryDirectory(prefix="Temple-Quality-") as work:
		current = Path(work)
		player = current / "Player"
		shutil.copytree(args.player, player, ignore=shutil.ignore_patterns("Frames", "*.log"))
		driver = args.driver or Compile(current / "Native", repo / "Tests/Build")
		Measure(player, results, driver, args.samples, args.warmup)


if __name__ == "__main__":
	Main()
