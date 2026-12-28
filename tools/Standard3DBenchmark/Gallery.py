"""Write a local gallery of exported player frames. Does not publish any assets."""
from html import escape
from pathlib import Path
import argparse
import json
import statistics

from Lightsteam import Read


def Capture(folder, directory, name, title, caption, focus=0):
	entry = folder / directory
	if not (entry / "Report.json").is_file():
		project = "Room" if name == "Bounce" else ("Courtyard" if name == "Courtyard" else directory)
		directory = project + "/Results/" + ("Temple" if project == "Temple" else name)
		entry = folder / directory
	report = Read(entry / "Report.json")
	values = []
	for timing in [report["timings"], *report.get("additionalRuns", [])]:
		row = next(value for value in timing if value["scene"] == name)
		values.append(row)

	def Median(key):
		return statistics.median(key(row) for row in values)

	frames = sorted(int(path.stem.split("-")[-1]) for path in entry.glob(name + "-*.png"))
	if not frames or focus not in frames:
		raise ValueError("Missing frames for " + name)
	return dict(runs=len(values), name=name, title=title, caption=caption, path=directory + "/" + name + "-",
		report=directory + "/Report.json", frames=frames, focus=focus,
		fps=round(Median(lambda row: row["fps"]), 1), time=round(Median(lambda row: row["frame"]["p95Ms"]), 2),
		gpu=round(Median(lambda row: row["gpu"]["graphics"]["medianMs"]), 2),
		memory=round(Median(lambda row: row["peakAllocatedBytes"]) / 1e6),
		count=sum(row["frame"]["samples"] for row in values),
		over=sum(row["frame"]["over16ms"] for row in values))


def Build(folder):
	data = [
		Capture(folder, "CourtyardResults/Enhanced", "Courtyard", "Mountain sanctuary",
			"Sun and lantern light meet on the stone path. Look at the leaf cutouts, contact shadows and haze under the gate."),
		Capture(folder, "Bounce", "Bounce", "The apothecary",
			"Two floor panels share a lightmap. A grid of 180 probes carries cool window light and warm color from the shelves. Compare the three views at frame zero."),
		Capture(folder, "Fox", "Fox", "Through the gate",
			"A skinned character crosses the threshold. A prepared grid supplies indirect light while shadows remain live.", 54),
		Capture(folder, "Temple", "Water", "High water",
			"Follow the paving through the refracted water. Drifting mist softens against opaque stonework."),
		Capture(folder, "Temple", "Reflections", "Metal finishes",
			"Rough and polished lanterns share the same light. Watch how the reflected sky softens as roughness increases."),
		Capture(folder, "Temple", "Stylized", "Painted stone",
			"Cel architecture, PBR props and a custom wind shader share one Standard 3D camera."),
		Capture(folder, "Temple", "Motion", "Camera cut",
			"Watch the thin leaves, railings and lanterns as the camera moves. Frame 60 introduces a cut."),
		Capture(folder, "Temple", "Lights", "Lantern festival",
			"The stress view adds 96 point lights to the original courtyard. Its timing is separate from the seven reference views.")
	]
	room = data[1]["path"].removesuffix("Bounce-")
	data[1]["views"] = {"With bounce": room + "Bounce-0.png", "Sky diffuse": room + "Original-0.png",
		"Indirect only": room + "Irradiance-0.png"}
	for path in data[1]["views"].values():
		if not (folder / path).is_file():
			raise ValueError("Missing indoor capture " + path)
	qualityReport = Read(folder / "Quality/Report.json")
	quality = qualityReport["timings"]
	for row in quality:
		if not (folder / ("Quality/" + row["scene"] + "-0.png")).is_file():
			raise ValueError("Missing quality image")
	html = Path(__file__).with_name("Gallery.html").read_text(encoding="utf-8")
	if (folder / "LightingProjects.zip").is_file():
		html = html.replace("<!--VaultProjects.zip-->", '<a href="LightingProjects.zip">Scene lighting projects ↓</a>')
	for path, label in (("CourtyardResults/Index.html", "Compare renderer revisions ↗"),
			("Fox/Walk.mp4", "Watch the fox walk ↗"), ("VaultProjects.zip", "Editable projects ↓")):
		link = f'<a href="{path}">{label}</a>' if (folder / path).is_file() else ""
		html = html.replace("<!--" + path + "-->", link)
	html = html.replace("/*DATA*/", json.dumps(data)).replace("/*QUALITY*/", json.dumps(quality))
	html = html.replace("<!--WARMUP-->", str(quality[0]["warmup"]))
	html = html.replace("<!--SAMPLES-->", str(quality[0]["frame"]["samples"]))
	html = html.replace("<!--DEVICE-->", escape(qualityReport["driver"]))
	(folder / "index.html").write_text(html, encoding="utf-8")


if __name__ == "__main__":
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("folder", type=Path)
	Build(parser.parse_args().folder.resolve())
