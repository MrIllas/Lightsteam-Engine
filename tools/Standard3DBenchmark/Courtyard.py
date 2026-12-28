"""A sunlit mountain sanctuary assembled from Eternal Temple's original atlases and meshes."""
from pathlib import Path


pack = Path("Eternal Temple/Eternal Temple")
atlas = pack / "Textures/Atlas"
Panorama = pack / "Textures/ET_Sky_01.psd"
Sky = dict(irradianceIntensity=1.6, specularIntensity=1.3, exposure=1.8)
Bindings = {
	"Gates_01": ["Architecture", "Architecture", "Architecture", None, None, None, "Ivy"],
	"Roof_3lvl_01": ["Architecture"],
	"Column_01": ["Architecture"],
	"Base_Floor_01": ["Architecture"],
	"Railing_01": [None, None, "Architecture"],
	"Road_02": ["Landscape"],
	"Cliff_01": ["Landscape"],
	"Lantern_04": ["Lantern"],
	"Tree_01": ["Landscape", "Landscape", "Leaves"],
	"Tree_02": ["Landscape", "Landscape", "Leaves"],
	"Bush_01": [None, None, "Leaves"],
	"Grass_01": ["Grass"],
	"Barrel_01": ["Barrel"],
}
Models = {key: pack / "Source_FBX" / (key + ".fbx") for key in Bindings}
Materials = {
	"Architecture": (atlas / "Atlas_Architecture_01_Diffuse.png", atlas / "Atlas_Architecture_01_Normal.png", {}),
	"Ivy": (atlas / "Atlas_Architecture_01_Diffuse.png", atlas / "Atlas_Architecture_01_Normal.png", dict(cutoff=.44)),
	"Landscape": (atlas / "Atlas_02_Diffuse.png", atlas / "Atlas_02_Normal.png", {}),
	"Lantern": (atlas / "Atlas_02_Diffuse.png", atlas / "Atlas_02_Normal.png",
		dict(emissionMap=atlas / "Atlas_02_Emissive.png", emission=[2, 1.5, 1, 1])),
	"Leaves": (atlas / "Tree_Leaves_01_diffuse.psd", atlas / "Tree_Leaves_01_normal.png", dict(cutoff=.44)),
	"Grass": (atlas / "Grass_01.psd", atlas / "Grass_01_normal.png", dict(cutoff=.4)),
	"Barrel": (pack / "Textures/Props_01_diffuse.psd", pack / "Textures/Props_01_normal.png", {}),
}


def Build(scene, Place, Point):
	scene[1]["Components"][0].update(Position=[0, 1.72, 8], Rotation=[8, 0, 0])
	scene[1]["Components"][1]["Camera"].update(fov=57, far=150, fogDensity=.006, fogHeight=4,
		fogFalloff=.05, fogColor=[.42, .55, .74], exposure=-.4, bloom=.09, daylight=.88,
		contrast=1.025, saturation=1.1, vignette=.1)
	scene[2]["Components"][0].update(Rotation=[-44, 161, 0])
	scene[2]["Components"][1]["Light"].update(intensity=5.1, shadowDistance=44, shadowResolution=1024,
		color=[1, .9, .74])
	Place("Gates_01", -.55, -.5, -17.5, 90, 90)
	for i in range(-2, 3):
		for j in range(5):
			Place("Base_Floor_01", 6*i, -.75, 4 - 6*j, 0, 100)
	for i in range(8):
		Place("Road_02", -.4, -.35, 3.9 - i*6, 0, 100)
	for side in (-1, 1):
		for i in range(3):
			Place("Railing_01", side*5, -.8, -i*6, 0, 100)
			if i:
				Place("Column_01", side*5, -.45, 2.5 - i*6, 0, 84)
			x, z = side*2.7 - .35, 1 - i*5
			Place("Lantern_04", x, -.16, z, 17, 72)
			Point(x, 1.1, z, [1., .42, .11], 2.7, 2.1)
		for i in range(6):
			Place("Bush_01", side*3.74, -.4, 3.6 - i*2.7, i*77, 54 + ((i*17 + side*8) % 29))
			Place("Grass_01", side*2.3 - .36, -.22, 3.1 - i*2.7, i*137, 36 + i*2)
		for i in range(4):
			Place("Cliff_01", side*(22 - 2*i), -12, -24 - 11*i, i*11, 112 + 27*i)
		for i in range(3):
			Place("Cliff_01", side*(42 + 7*i), -17, -45 - 4*i, i*47, 154 + 24*i)
		for i in range(4):
			Place("Tree_02", side*(9.6 + 1.1*i), -.4, -3.1 - i*4.85, i*64, 69 + (i*27) % 46)
	Place("Cliff_01", 0, -21, -65, 30, 180)
	Place("Base_Floor_01", -.82, -.42, -38, 0, 100)
	for x in (-1, 1):
		for z in (-1, 1):
			Place("Column_01", -.82 + 1.12*x, .16, -38 + 1.12*z, 0, 45)
	Place("Roof_3lvl_01", -.82, 2.93, -38, 0, 49)
	Place("Lantern_04", -.82, .2, -38, 0, 118)
	Point(-.82, 1.9, -37, [1., .32, .04], 8., 4.)
	Place("Tree_01", -5.6, -.52, 1.1, 86, 88)
	Place("Tree_02", 5.3, -.21, -.6, 157, 89)
	Place("Tree_01", 7, -.28, -10, -37, 100)
	Place("Barrel_01", 2.27, -.09, 2.1, 13, 80)
	Place("Barrel_01", 3.07, -.09, 1.9, 51, 74)
