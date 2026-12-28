"""Build, capture or compare Standard 3D reference players in disposable directories."""
import argparse
import hashlib
import html
from itertools import combinations
import json
import shutil
import statistics
import subprocess
from pathlib import Path
from PIL import Image, ImageChops, ImageStat

import Lightsteam
from Player import repo


def Digest(value):
	return hashlib.sha256(json.dumps(value, sort_keys=True).encode()).hexdigest()


def Driver():
	if not shutil.which("nvidia-smi"):
		return "unavailable"
	return subprocess.check_output(["nvidia-smi", "--query-gpu=name,driver_version", "--format=csv,noheader"],
		text=True).strip()


def SaveFrames(destination, fixture, source, unity):
	destination.mkdir(exist_ok=True, parents=True)
	for scene in fixture["scenes"]:
		original = None
		for i in fixture["captures"]:
			name = scene["name"] + "-" + str(i)
			if unity:
				with Image.open(source / (name + ".png")) as data:
					frame = data.convert("RGB")
			else:
				data = (source / "Frames" / (name + ".rgba")).read_bytes()
				frame = Image.frombytes("RGBA", (1920, 1080), data).convert("RGB")
			if frame.size != (1920, 1080) or all(low == high for low, high in frame.getextrema()):
				raise ValueError("Invalid reference capture " + name)
			red, green, blue = frame.split()
			magenta = ImageChops.darker(ImageChops.darker(red, blue), ImageChops.invert(green))
			if magenta.histogram()[255] > 32:
				raise ValueError("Possible missing-shader fallback in " + name)
			if original is not None and i == 30 and frame.tobytes() == original.tobytes():
				raise ValueError("Static camera on " + name)
			if original is None:
				original = frame
			frame.save(destination / (name + ".png"))


def Record(destination, fixture, source, name, unity=False, scene=None):
	out = destination / name
	SaveFrames(out, fixture, source, unity)
	if unity:
		timings = [Lightsteam.Read(source / (scene["name"] + ".json")) for scene in fixture["scenes"]]
	else:
		timings = Lightsteam.Read(source / "Results.json")
	if [item["scene"] for item in timings] != [item["name"] for item in fixture["scenes"]]:
		raise ValueError("Timing reports are incomplete")
	for item in timings:
		stats = item.get("frame", item)
		if stats["samples"] != fixture["samples"] or item["warmup"] != fixture["warmup"] or stats["p95Ms"] <= 0:
			raise ValueError("Frame count differs for " + item["scene"])
		if item.get("msaa", item.get("samplesAA")) != 4:
			raise ValueError("MSAA4 unavailable for " + item["scene"])
		if unity and item.get("renderingMode") != "ForwardPlus":
			raise ValueError("Expected URP Forward+")
		if not unity and (item["validation"] or not item["offscreen"] or item["output"] != [1920, 1080]):
			raise ValueError("Expected uncapped, offscreen, native-resolution output")
		print(f"{name:10s} {item['scene']:12s} p95 {stats['p95Ms']:6.2f} ms   {item['fps']:7.1f} FPS")
	binary = source.parent / "Build/Reference.exe" if unity else source / "StandardPlayer.exe"
	settings = {"profile": "Standard 3D", "internal": [1920, 1080], "output": [1920, 1080], "msaa": 4,
		"fov": 40, "exposure": 0, "directionalLight": 2.4, "sunEulerXYZ": [50, -30, 0],
		"enhanced": name == "Enhanced", "camera": "perspective", "vsync": False}
	if not unity:
		settings["packed"] = Lightsteam.Read(source / "Game_Data/GameConfig.json").get("compressed")
	if scene:
		camera = scene[1]["Components"][1]["Camera"]
		sun = scene[2]["Components"]
		settings.update(fov=camera["fov"], exposure=camera.get("exposure", 0), cameraSettings=camera,
			directionalLight=sun[1]["Light"]["intensity"], sunEulerXYZ=sun[0]["Rotation"])
	Lightsteam.Save(out / "Report.json", dict(name=name, driver=Driver(), fixture=Digest(fixture), timings=timings,
		settings=settings, executableSha256=hashlib.sha256(binary.read_bytes()).hexdigest()))
	Lightsteam.Save(destination / "Fixtures.json", fixture)


def Repeat(destination, source, label, count):
	"""Report every steady-state rerun separately and keep the first visual sequence."""
	path = destination / label / "Report.json"
	report = Lightsteam.Read(path)
	measurements = []
	fixture = Lightsteam.Read(source / "Fixtures.json")

	def Frames():
		return {f"{entry['name']}-{i}": hashlib.sha256(
			(source / "Frames" / f"{entry['name']}-{i}.rgba").read_bytes()).hexdigest()
			for entry in fixture["scenes"] for i in fixture["captures"]}

	original = Frames()
	report["captureSha256"] = original
	report["changedCaptures"] = []
	for iteration in range(1, count):
		Lightsteam.Run([source / "StandardPlayer.exe"], source, f"player{iteration}.log")
		runs = Lightsteam.Read(source / "Results.json")
		if [item["scene"] for item in runs] != [item["scene"] for item in report["timings"]]:
			raise RuntimeError("Scene list changed between runs")
		changed = [key for key, value in Frames().items() if original[key] != value]
		report["changedCaptures"].append(changed)
		if changed:
			print(f"Run {iteration+1} changed frames: {', '.join(changed)}")
		measurements.append(runs)
	report["additionalRuns"] = measurements
	for index, item in enumerate(report["timings"]):
		times = [results[index]["frame"]["p95Ms"] for results in [report["timings"], *measurements]]
		item["p95RangeMs"] = [min(times), max(times)]
		item["medianP95Ms"] = statistics.median(times)
		print(f"{item['scene']:12s} p95 range {min(times):.2f}–{max(times):.2f} ms")
	Lightsteam.Save(path, report)


def Compare(destination, fixture):
	reports = []
	for name in ("URP", "Before", "After", "Enhanced"):
		path = destination / name / "Report.json"
		if path.exists():
			report = Lightsteam.Read(path)
			if report["fixture"] != Digest(fixture):
				raise ValueError("Incompatible fixture " + name)
			reports.append(report)
	if not reports:
		raise ValueError("No matching Report.json found")
	names = [r["name"] for r in reports]
	rows = []
	values = []
	for sceneIndex, scene in enumerate(fixture["scenes"]):
		title = scene["name"]
		cells = []
		for report in reports:
			entry = report["timings"][sceneIndex]
			stats = entry.get("frame", entry)
			label = report["name"]
			timing = f"{entry.get('medianP95Ms', stats['p95Ms']):.2f} ms p95"
			if "p95RangeMs" in entry:
				low, high = entry["p95RangeMs"]
				timing += f" · range {low:.2f}–{high:.2f} ms"
			cells.append(f"""<div><b>{label}</b>
				<span>{timing}</span>
				<a href="{label}/{title}-0.png"><img alt="{label} {title}" src="{label}/{title}-0.png"></a></div>""")
		rows.append(f"<h2>{title}</h2><section>{''.join(cells)}</section>")
		for i in fixture["captures"]:
			frame = title + "-" + str(i) + ".png"
			for first, second in combinations(names, 2):
				with Image.open(destination / first / frame) as a, Image.open(destination / second / frame) as b:
					stats = ImageStat.Stat(ImageChops.difference(a, b))
					values.append(dict(scene=title, frame=i, left=first, right=second, rgbMeanAbsoluteError=stats.mean))
	Lightsteam.Save(destination / "Comparisons.json", values)
	controls = "".join(f'<button onclick="show({i})">{i}</button>' for i in fixture["captures"])
	details = " · ".join(f'<a href="{name}/Report.json">{name} timings</a>' for name in names)
	note = ("The URP camera render and Lightsteam application loop have different timing scopes. "
		"Lights is a separate stress test. Enhanced uses additional effects." if "URP" in names else
		"Before and After use the same camera settings. Enhanced adds ambient occlusion and height fog. "
		"Times show the median p95 across player runs and the range of p95 values.")
	page = f"""<!doctype html><meta charset="utf-8"><title>Standard 3D reference captures</title>
	<style>body{{background:#17191c;color:#eee;font:16px system-ui;margin:1.5em}}section{{display:flex;gap:12px}}
	div{{flex:1;min-width:0}}img{{display:block;width:100%;margin-top:.6em}}span{{color:#bec6cf;font-size:14px}}
	button{{margin:0 .25em;padding:.5em 1em}}a{{color:#addbff}}nav{{position:sticky;top:0;background:#17191c;padding:1em 0}}</style>
	<h1>Standard 3D · Native 1920 × 1080</h1><p>{html.escape(reports[0]['driver'])}</p>
	<p>Open any frame at full size. {note}</p>
	<p>{details} · <a href="Comparisons.json">Pixel comparisons</a> · <a href="Fixtures.json">Input paths</a></p>
	<nav>Frame {controls}</nav>{''.join(rows)}
	<script>function show(i){{for (const image of document.images){{image.src=image.src.replace(/-\\d+.png$/, '-'+i+'.png');
	image.parentElement.href=image.src}}}}</script>"""
	(destination / "Index.html").write_text(page, encoding="utf-8")


def Main():
	from Analytical import Export, Unity
	from Analytical.Geometry import Fixtures

	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("target", choices=["URP", "Before", "After", "Enhanced", "Compare"])
	parser.add_argument("workspace", type=Path, help="Short disposable directory shared across runs")
	parser.add_argument("--build", type=Path, default=repo / "Tests/Build", help="Private Release test build")
	parser.add_argument("--unity", type=Path, help="Path to Unity 6000.0 editor executable")
	parser.add_argument("--loose", action="store_true", help="Export loose assets for a separate verification run")
	parser.add_argument("--runs", type=int, default=2, help="Lightsteam player processes per build")
	args = parser.parse_args()
	if args.runs < 1:
		parser.error("--runs must be positive")
	workspace = args.workspace.resolve()
	fixture = Fixtures()
	output = workspace / "Results"
	if args.target == "Compare":
		Compare(output, fixture)
		return
	work = workspace / args.target
	if work.exists() or (output / args.target).exists():
		parser.error(f"Choose a fresh workspace for {args.target}. A previous run already exists.")
	if args.target == "URP" and (not args.unity or not args.unity.is_file()):
		parser.error("Specify an installed Unity editor executable with --unity")
	work.mkdir(parents=True)
	Lightsteam.Save(work / "Fixtures.json", fixture)
	if args.target == "URP":
		source = Unity.Measure(work / "Project", fixture, args.unity.resolve())
	else:
		source = Export.Measure(work / "Project", Fixtures(), args.build.resolve(), args.target == "Enhanced", args.loose)
	Record(output, fixture, source, args.target, args.target == "URP")
	if args.target != "URP" and args.runs > 1:
		Repeat(output, source, args.target, args.runs)
	Compare(output, fixture)
	print(output / "Index.html")


if __name__ == "__main__":
	Main()
