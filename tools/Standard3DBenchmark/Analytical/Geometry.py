"""Analytical inputs for cross-engine renderer checks."""
import math
from PIL import Image, ImageDraw
from Scenes import Fixtures as CameraPath


def Textures(folder):
	leaf = Image.new("RGBA", (128, 128), (185, 225, 160, 0))
	draw = ImageDraw.Draw(leaf)
	for i in range(5):
		draw.ellipse((4 + i * 24, 6 + i * 6, 27 + i * 24, 127), fill=(155 + 13*i, 220, 150, 255))
	leaf.save(folder / "Leaf.png")
	smoke = Image.new("RGBA", (64, 64))
	for x in range(64):
		for y in range(64):
			v = max(0, 1 - ((x - 31.5)**2 + (y - 31.5)**2) / 1024)
			smoke.putpixel((x, y), (255, 255, 255, round(255 * v * v)))
	smoke.save(folder / "Smoke.png")
	panorama = Image.new("RGB", (512, 256))
	for x in range(512):
		for y in range(256):
			v = min(1, max(0, (128 - y) / 100))
			w = min(1, max(0, 3 - abs(x - 125) / 12 - abs(y - 95) / 12))
			panorama.putpixel((x, y), tuple(round(255 * w + (1 - w) * (65 + c*v)) for c in (70, 105, 145)))
	panorama.save(folder / "Sky.png")


def Fixtures():
	scenes = []
	grey = (.46136, .46136, .46136)
	sand = (.89, .78, .62)
	green = (.35, .63, .28)
	slate = (.21, .29, .35)
	orange = (.92, .37, .1)
	blue = (.16, .55, .81)

	def Add(shape, pos, scale, color, kind="PBR", metal=0, rough=.62, motion=""):
		items.append(dict(name=f"{name}-{len(items):03}-{kind}", shape=shape, pos=pos, scale=scale,
			color=tuple(color) + ((1,) if len(color) == 3 else ()), kind=kind,
			metal=float(metal), rough=float(rough), motion=motion))

	def Box(pos, scale, color, **properties):
		shape = "quad" if properties.get("kind") in ("Leaf", "Smoke") else "cube"
		Add(shape, pos, scale, color, **properties)

	def Ball(pos, diameter, color, **properties):
		Add("uvSphere", pos, (diameter,) * 3, color, **properties)

	def Room():
		Box((-4, 1.7, -1), (.15, 3.4, 6), orange)
		Box((4, 1.7, -1), (.15, 3.4, 6), blue)
		Box((0, 1.7, -4), (8, 3.4, .15), sand)
		Box((-2.4, 3.4, -1), (3.2, .15, 6), sand)
		Box((2.4, 3.4, -1), (3.2, .15, 6), sand)
		for x in (-2.5, 2.5):
			Box((x, 1.25, -1.6), (2.9, 2.5, .15), sand)
		Box((0, 2.95, -1.6), (8, .9, .15), sand)

	for name in ("Daylight", "Interior", "Character", "Reflections", "Water", "Stylized", "Motion", "Lights"):
		items = []
		Box((0, -.12, -1), (16, .24, 16), grey)
		Box((-3.9, .51, .35), (.72, 1.02, .16), grey)
		if name == "Daylight":
			for i in range(19):
				for j in range(5):
					height = .84 + .21 * math.cos(i * 7.3 + j * 5.79)
					Box(((i - 9) * .66 + (j % 2)*.31, height / 2, 1.5 - j * 1.45), (.63, height, 1), green, kind="Leaf")
			for x in (-3, 0, 3):
				Box((x, .85, -2.5), (.34, 1.7, .34), (.42, .25, .16))
				Ball((x, 2.15, -2.5), 1.92, green)
		elif name == "Interior":
			Room()
			Box((-1.4, .5, .12), (3, .2, 1.2), slate)
			for x in (-2.64, -.16):
				for z in (-.34, .58):
					Box((x, .21, z), (.16, .42, .16), slate)
			Ball((-1.7, 1.05, .12), .9, sand)
			Box((2, .6, .35), (1.4, 1.2, 1.4), grey)
		elif name == "Character":
			Room()
			Add("Ember", (0, 0, 0), (1.35,) * 3, sand, motion="Walk")
		elif name == "Reflections":
			for i in range(6):
				for j in (0, 1):
					Ball(((i - 2.5) * 1.18, .66 + j * 1.27, .05), 1.08,
						(.92, .67, .46) if j else sand, metal=j, rough=.06 + .18*i)
		elif name == "Water":
			Box((0, .26, -.12), (6.6, .06, 3.6), (.1, .52, .69, .65), kind="Water")
			Box((.8, .96, .82), (1.34, 1.92, .14), (.73, .94, 1, .36), kind="Glass")
			for x in (-1.6, 0, 1.6):
				Ball((x, .58, -.64), 1.16, sand)
			for i in range(9):
				Box((-1.9 + .2*(i % 3), .3 + .24*i, .4), (.9, .9, .01), (.88, .91, .99, .56),
					kind="Smoke", motion="Smoke")
		elif name == "Stylized":
			for i, kind in enumerate(("Cel", "PBR", "Bands")):
				Box(((i - 1) * 2.25, .35, 0), (1.8, .7, 1.8), slate)
				Ball(((i - 1) * 2.25, 1.6, 0), 1.8, blue, kind=kind)
		elif name == "Motion":
			for i in range(41):
				Box(((i - 20) * .22, 1.52, -.95), (.025, 3.04, .025), slate)
			Ball((0, .75, .85), 1.5, orange, rough=.12, motion="Move")
			for i in range(8):
				Box((i - 3.5, .48, 1.9), (.95, .96, .02), green, kind="Leaf")
		else:
			for i in range(12):
				for j in range(8):
					x, z = (i - 5.5) * .96, 2.55 - j * .92
					Ball((x, .28, z), .56, sand)
					Add("point", (x, 1.08, z), (1, 1, 1), (orange, blue, green)[(i+j) % 3])
		scenes.append(dict(name=name, items=items))

	fixture = CameraPath()
	fixture["scenes"] = scenes
	return fixture
