// Rebuild the editor activity atlas with node Resources/Ember/Scripts/Tasks.mjs.
// Every cell is a complete pose on a 32 px grid. Keep the row order in sync with Mascot::Pose.
import { writeFileSync } from 'node:fs';
import { deflateSync } from 'node:zlib';

const size = 32;
const frames = 12;
const ember = 0xeca477ff, shade = 0xcc7b53ff, face = 0xefe9dfff, ink = 0x1c1b1eff;
const paper = 0xfff8deff, rim = 0x41354aff, steel = 0x6a7194ff, silver = 0xb2c2d6ff;
const teal = 0x28688aff, blue = 0x6bc3e0ff, frost = 0xc4f3f5ff, mint = 0x77deaeff;
const red = 0xea6665ff, plum = 0x9c494bff, gold = 0xffce62ff, ochre = 0xbb702dff;
const lilac = 0xc198faff, purple = 0x7948a9ff;
const { round, sin, cos, PI } = Math;

let cell, frame, cycle;

function Pixel(x, y, color)
{
	x = round(x);
	y = round(y);
	if (x >= 0 && x < size && y >= 0 && y < size)
	{
		cell[y * size + x] = color;
	}
}

function Box(x, y, width, height, color)
{
	for (let i = 0; i < width; ++i)
	{
		for (let j = 0; j < height; ++j)
		{
			Pixel(x + i, y + j, color);
		}
	}
}

function Line(x, y, endX, endY, color, weight = 1)
{
	const count = Math.max(1, Math.ceil(Math.hypot(endX - x, endY - y)));
	for (let i = 0; i <= count; ++i)
	{
		const t = i / count;
		Box(x + (endX - x) * t, y + (endY - y) * t, weight, weight, color);
	}
}

function Oval(x, y, rx, ry, color)
{
	for (let j = -ry; j <= ry; ++j)
	{
		const w = round(rx * Math.sqrt(1 - (j * j) / (ry * ry)));
		Box(x - w, y + j, w * 2 + 1, 1, color);
	}
}

function Tile(x, y, width, height, color, border = rim)
{
	Box(x + 1, y, width - 2, height, border);
	Box(x, y + 1, width, height - 2, border);
	Box(x + 1, y + 1, width - 2, height - 2, color);
}

function Star(x, y, radius = 2, color = gold)
{
	Box(x - radius, y, radius * 2 + 1, 1, color);
	Box(x, y - radius, 1, radius * 2 + 1, color);
	if (radius > 1) Pixel(x, y, paper);
}

function Wave(amount = 1, phase = 0)
{
	return round(amount * sin(cycle + phase));
}

function Beat(...poses)
{
	return poses[Math.floor(frame * poses.length / frames)];
}

// The flame bends from its root, with the tip following the first curl a beat later.
function Flame(x, y)
{
	const bend = Wave(2);
	const lift = Wave(1, -1.2);
	const tip = Wave(2, -1.2);
	const segments = [
		[1 + tip, 5 + tip], [-2 + tip, 6 + tip], [-4 + bend, 4 + tip],
		[-5 + bend, 2 + tip], [-6 + bend, 1 + bend], [-6 + bend, 1 + bend],
		[-6 + bend, 2 + bend], [-6 + bend, 3 + bend], [-6, 4], [-7, 5]
	];
	for (const [j, [left, right]] of segments.entries())
	{
		const row = Math.max(0, y - 16 + lift) + j;
		Box(x + left, row, right - left + 1, 2, ember);
	}
	Box(x + 6 + tip, y - 15 + lift, 1, 2, ember);
	Box(x + 9 + tip, Math.max(0, y - 16 + lift - frame % 3), 2, 2, ember);
	Box(x - 6, y - 8, 11, 4, ember);
}

function Hand(x, y)
{
	Oval(x, y + 1, 2, 1, shade);
	Oval(x, y, 2, 1, ember);
}

function Arm(x, y, toX, toY)
{
	Line(x - 1, y, toX - 1, toY, shade, 3);
	Line(x - 1, y - 1, toX - 1, toY - 1, ember, 3);
	Hand(toX, toY);
}

function Ember(x = 13, y = 18, look = 1, gaze = 0, expression = '', stride = 0)
{
	Box(x - 6 - stride, y + 6, 4, 5, ember);
	Box(x - 6 - stride, y + 10, 5, 2, ember);
	Box(x + 2 + stride, y + 6, 4, 5, ember);
	Box(x + 2 + stride, y + 10, 5, 2, ember);
	Flame(x, y);
	Oval(x, y, 10, 8, ember);
	Box(x - 9, y - 5, 18, 9, ember);
	const cx = x + look;
	Oval(cx, y, 8, 5, face);
	Box(cx - 5, y - 5, 11, 3, face);
	Box(cx - 1, y - 6, 5, 3, face);
	Box(cx + 1, y - 8, 2, 2, face);
	Pixel(cx + 1, y - 9, face);
	for (const offset of [-3, 3])
	{
		const eye = cx + look + offset;
		const top = y - 2 + gaze;
		if (expression === 'blink')
		{
			Box(eye - 1, top + 2, 3, 1, ink);
		}
		else if (expression === 'joy')
		{
			Box(eye - 1, top + 1, 4, 1, ink);
			Box(eye, top, 2, 1, ink);
		}
		else
		{
			Box(eye, top, 2, 4, ink);
			if (expression === 'worry')
			{
				Line(eye, top - 1, eye + (offset < 0 ? 2 : -2), top - 2, ink);
			}
		}
	}
}

function Think()
{
	const y = 19 + Wave();
	Ember(13, y, 2, -2);
	Arm(7, y + 6, 15, y + 5 - Wave());
	const step = frame % 12;
	Box(23, 10, 2, 2, face);
	if (step > 1) Box(25, 7, 3, 2, face);
	if (step > 3) Oval(27, 3, 4, 3, face);
	if (step > 6) Star(27, 3, 2, ochre);
}

function Plan()
{
	const y = 20 + Wave();
	Ember(14, 17 + Wave(), Wave(), 1);
	Tile(5, y, 23, 12, teal);
	Box(7, y + 2, 19, 8, blue);
	Box(8, y + 3, 9, 6, frost);
	Box(9, y + 4, 7, 4, teal);
	Box(16, y + 3, 8, 4, frost);
	Box(18, y + 4, 5, 2, teal);
	Box(4, y - 1, 3, 12, frost);
	Box(26, y - 1, 3, 12, frost);
	Hand(5, y + 6);
	Hand(27, y + 6);
}

function Write()
{
	const x = 16 + (frame % 6) * 1.6;
	const y = 24 + Math.floor(frame / 6) * 3;
	Ember(12, 16 + Wave(), 1, 1);
	Tile(9, 20, 20, 11, paper, steel);
	Box(11, 23, Math.min(13, frame * 2), 1, steel);
	if (frame >= 6) Box(11, 26, x - 11, 1, steel);
	Line(x, y, x + 7, y - 11, rim, 3);
	Line(x + 1, y - 2, x + 6, y - 10, gold, 2);
	Box(x + 6, y - 11, 3, 3, red);
	Arm(6, 23, x - 1, y);
}

function Program()
{
	const tap = frame % 4;
	Ember(11, 17 + Wave(), 0, tap < 2 ? 0 : 1);
	Tile(5, 27, 24, 4, silver);
	Box(10, 27, 8, 1, steel);
	Hand(8 + Wave(), tap < 2 ? 25 : 23);
	Hand(14 - Wave(), tap < 2 ? 23 : 25);
	Tile(16, 16, 15, 13, steel);
	Box(17, 17, 13, 1, silver);
	Line(16, 27, 30, 27, rim);
	Line(21, 21, 19, 23, frost);
	Line(19, 23, 21, 25, frost);
	Line(25, 21, 27, 23, frost);
	Line(27, 23, 25, 25, frost);
	Line(24, 20, 22, 26, mint);
	Pixel(28, 19, tap < 2 ? mint : teal);
}

function ReadCode()
{
	const row = 10 + Math.floor(frame / 3) * 3;
	Ember(11, 18, 0, Beat(-1, 0, 0, 1));
	Tile(18, 5, 14, 21, rim, silver);
	Box(20, 7, 2, 1, red);
	Box(23, 7, 2, 1, gold);
	Box(26, 7, 2, 1, mint);
	Box(19, row - 1, 11, 3, steel);
	for (let i = 0; i < 4; ++i)
	{
		Box(20 + i % 2, 10 + i * 3, 7 - i % 3, 1, [lilac, mint, blue, gold][i]);
	}
	Arm(14, 24, 19, row + 2);
	Hand(28, 25);
}

function Debug()
{
	const x = 24 + Wave(3);
	const y = 20 + Wave(3, -1.6);
	Ember(11, 18 + Wave(), 1, Wave(1, -1.6));
	for (const side of [-1, 1])
	{
		for (const offset of [-2, 1, 4])
		{
			const leg = Wave(1, side);
			Line(x + 2 * side, y + offset, x + 5 * side, y + offset + leg - 1, silver);
		}
	}
	Oval(x, y - 3, 3, 2, rim);
	Oval(x, y + 1, 4, 4, rim);
	Oval(x, y + 1, 3, 3, red);
	Box(x, y - 2, 1, 7, plum);
	Pixel(x - 2, y + 2, ink);
	Pixel(x + 2, y, ink);
	Arm(8, 23, 14 + Wave(3, -1), 22 + Wave(3, -2));
}

function Gear(x, y, radius, angle, color)
{
	for (let tooth = 0; tooth < 8; ++tooth)
	{
		const a = tooth * PI / 4 + angle;
		Box(x - 1 + radius * sin(a), y - 1 + radius * cos(a), 3, 3, color);
	}
	Oval(x, y, radius - 1, radius - 1, color);
	Oval(x, y, 2, 2, rim);
	Pixel(x, y, silver);
}

function Compile()
{
	Ember(11, 16 + Wave(), 0, 0);
	Gear(25, 13, 4, -cycle / 4, silver);
	Gear(19, 24, 6, cycle / 4, gold);
	Hand(13 + Wave(3), 24 + Wave(3, PI / 2));
}

function Research()
{
	const y = 20 + Wave();
	const turn = Beat(11, 11, 11, 10, 9, 8, 6, 4, 2, 1, 1, 1);
	Ember(15, 17 + Wave(), Wave(1, -1.6), 1, frame === 6 ? 'blink' : '');
	for (const side of [-1, 1])
	{
		for (let i = 0; i < 12; ++i)
		{
			const top = y + (i < 3 ? 1 : 0) - (i > 8 ? 1 : 0);
			Box(15 + side * i, top, 1, 10, plum);
			Box(15 + side * i, top, 1, 8, paper);
			if (i > 1 && i < 9)
			{
				Pixel(15 + side * i, top + 2, silver);
				Pixel(15 + side * i, top + 5, silver);
			}
		}
		Hand(15 + side * 11, y + 5);
	}
	Box(15, y + 1, 1, 10, red);
	if (frame >= 3 && frame <= 8)
	{
		Line(15, y + 2, 10 + turn, y - 3, face, 2);
		Line(15, y + 6, 10 + turn, y, face, 2);
	}
}

function Search()
{
	const x = 19 + Wave(4), y = 17 + Wave(2, PI / 2);
	Ember(12, 18, 0, Wave());
	Line(x + 3, y + 4, x + 6, y + 10, rim, 3);
	Line(x + 4, y + 4, x + 6, y + 9, gold, 2);
	Hand(x + 6, y + 8);
	Oval(x, y, 7, 7, rim);
	Oval(x, y, 6, 6, silver);
	Oval(x, y, 5, 5, blue);
	Box(x - 1 + Wave(), y - 2, 3, 6, teal);
	Box(x - 3, y - 3, 2, 2, frost);
}

function Construct()
{
	const swing = Beat(-3, -4, -4, -3, -1, 1, 3, 5, 6, 5, 2, 0);
	const lift = Beat(1, 0, 0, 1, 2, 3, 6, 10, 11, 9, 5, 3);
	const y = 17 + (lift > 7 ? 1 : 0);
	Ember(11, y, 0, 1);
	Oval(11, y - 7, 9, 5, gold);
	Box(10, y - 13, 3, 6, ochre);
	Box(9, y - 13, 2, 6, gold);
	Box(1, y - 6, 22, 2, ochre);
	Box(1, y - 7, 22, 2, gold);
	const x = 22 + swing;
	Line(16, 23, x, 10 + lift, ochre, 3);
	Tile(x - 3, 7 + lift, 8, 6, silver);
	Arm(13, 23, 17, 23);
	Tile(19, 27, 13, 4, plum);
	Tile(16, 24, 9, 4, red);
	Tile(25, 24, 7, 4, red);
	if (frame === 8 || frame === 9) Star(23, 22);
}

function Cube(x, y, top, front, right)
{
	for (let i = -6; i <= 6; ++i)
	{
		const depth = 3 - round(Math.abs(i) / 2);
		Box(x + i, y + depth, 1, 7, i <= 0 ? front : right);
		Box(x + i, y - depth, 1, 1 + depth * 2, top);
	}
}

function Place()
{
	const h = Beat(1, 0, 0, 1, 2, 4, 6, 9, 10, 10, 6, 3);
	Ember(11, 18 + Math.floor(h / 5), 1, h < 6 ? -1 : 1);
	Box(18, 29, 13, 2, steel);
	Cube(24, 10 + h, frost, blue, teal);
	Arm(12, 24, 19, 16 + h);
	Hand(29, 15 + h);
}

function Physics()
{
	const x = 23 + Wave(3);
	const y = Beat(7, 8, 11, 15, 21, 28, 23, 17, 12, 9, 8, 7);
	const squash = frame === 5;
	Ember(11, 18, 1, y < 15 ? -1 : 1);
	Box(17, 30, 14, 1, silver);
	Arm(9, 24, 17, 21 + Wave(3, -1));
	Oval(x, y, squash ? 5 : 4, squash ? 2 : 4, plum);
	Oval(x, y - 1, squash ? 5 : 4, squash ? 1 : 3, red);
	Box(x - 2, y - (squash ? 1 : 3), 2, 2, paper);
	if (squash) Star(30, 25);
}

function Animate()
{
	const x = 24, y = 16 + Beat(0, -1, -2, -1, 0, 0);
	const step = Wave(3);
	Ember(11, 18 + Wave(), 1, 0);
	Arm(8, 24, 19, 22 + Wave(2));
	Line(x, y + 4, x - step, y + 8, gold, 2);
	Line(x, y + 4, x + step, y + 8, ochre, 2);
	Box(x - 1, y - 1, 4, 6, mint);
	Line(x, y, x + step, y + 3, gold, 2);
	Line(x, y, x - step, y + 2, ochre, 2);
	Oval(x, y - 4, 3, 3, gold);
	Pixel(x + 2, y - 4, rim);
	Box(11, 28, 20, 2, steel);
	Box(11 + Math.floor(frame * 1.5), 27, 3, 4, red);
}

function Materials()
{
	const y = 24 + Wave();
	Ember(11, 17 + Wave(), 0, 1);
	Oval(20, y, 9, 6, ochre);
	Oval(20, y - 1, 9, 5, gold);
	for (const [i, color] of [blue, red, mint, lilac].entries())
	{
		Oval(16 + 3 * i, y - 3 + i % 2, 1, 1, color);
	}
	Oval(20, y, 3, 2, Beat(lilac, lilac, red, gold, mint, blue));
	const x = 20 + Wave(3), tip = y - 1 + Wave(1, PI / 2);
	Line(x, tip, x + 7, tip - 13, rim, 2);
	Line(x, tip, x + 1, tip - 3, paper, 2);
	Hand(12, y);
	Hand(x + 3, tip - 6);
}

function Shaders()
{
	const y = 16 + Wave(2);
	Ember(11, 18, 0, 0);
	Oval(24, y, 7, 7, purple);
	Oval(23, y - 1, 6, 6, lilac);
	Oval(22 + Wave(2), y - 2, 4, 4, blue);
	Oval(22 + Wave(2), y - 3, 2, 2, frost);
	Line(17, y + Wave(3), 30, y - Wave(3), mint);
	Star(26 + Wave(2), y - 7, frame > 5 ? 2 : 1, frost);
	Arm(13, 23, 18, 25 + Wave());
	Arm(16, 24, 25, 25 + Wave());
}

function Lighting()
{
	const x = 20 + Wave(3);
	const y = 6 + Wave();
	Ember(11, 18, 1, -1);
	Box(21, 28, 10, 2, silver);
	Line(26, 28, 29, 15, steel, 2);
	Line(29, 15, x, y, silver, 2);
	Oval(x, y, 4, 3, teal);
	Box(x - 5, y + 2, 11, 2, blue);
	Oval(x, y + 4, 2, 2, gold);
	for (let i = -1; i <= 1; ++i)
	{
		Line(x + i * 4, y + 6, x + i * 6, y + 8 + Wave(), gold);
	}
	Arm(17, 22, 27, 21 + Wave(3));
}

function Camera()
{
	const snap = frame === 3 || frame === 4;
	const y = snap ? 12 : 14 + Beat(1, -1, 0, 2, 4, 4);
	Ember(11, 17 + Wave(), 0);
	Tile(12, y, 18, 12, steel);
	Box(16, y - 2, 6, 3, silver);
	Box(24, y + 1, 4, 2, gold);
	Oval(21, y + 6, 5, 5, silver);
	Oval(21, y + 6, 4, 4, rim);
	Oval(21, y + 6, 2, 2, teal);
	Box(20, y + 4, 2, 2, frost);
	Hand(12, y + 7);
	Hand(28, y + 7);
	if (snap) Star(26, y - 3, 4, paper);
}

function Audio()
{
	const y = 17 + Beat(0, 1, 1, 0, -1, -1);
	Ember(13, y, 0, 1, frame % 6 === 1 ? 'blink' : '');
	for (let i = 0; i <= 18; ++i)
	{
		const t = PI * i / 18;
		Box(12 - 10 * cos(t), y - 2 - 9 * sin(t), 2, 2, rim);
	}
	for (const x of [1, 21]) Tile(x, y - 4, 5, 8, lilac);
	Tile(3, 22, 25, 10, steel);
	for (let i = 0; i < 4; ++i)
	{
		const x = 6 + 6 * i;
		Box(x, 23, 1, 7, ink);
		Box(x - 1, 26 + Wave(2, i), 4, 2, [mint, blue, gold, red][i]);
	}
	Hand(12, 25 + Wave(2, 1));
	Hand(24, 25 + Wave(2, 3));
	Oval(28, 10 + Wave(2), 2, 1, mint);
	Box(29, 5 + Wave(2), 1, 6, mint);
	Box(29, 5 + Wave(2), 3, 2, mint);
}

function Interface()
{
	const x = 22 + Wave(2);
	const y = 17 + Wave(3, PI / 2);
	Ember(11, 18, 0, Wave());
	Tile(17, 8, 15, 19, silver);
	Box(18, 9, 13, 3, teal);
	Box(19, 10, 2, 1, paper);
	Box(19, 13, 10, 3, paper);
	Box(19, 21, 8, 3, steel);
	Tile(x - 3, y, 10, 6, mint);
	Arm(10, 25, x, y + 4);
}

function Paint()
{
	const x = 23 + Wave(4);
	const y = 15 + Wave(2, PI / 2);
	Box(22, 5, 3, 8, ochre);
	Line(21, 21, 17, 30, ochre, 2);
	Line(26, 21, 29, 30, ochre, 2);
	Ember(10, 18 + Wave(), 0, Wave(1, PI / 2));
	Tile(16, 7, 16, 16, paper, ochre);
	Box(18, 9, 12, 8, blue);
	Oval(26, 12, 2, 2, gold);
	Box(18, 17, 12, 4, mint);
	for (let i = 0; i <= frame; ++i)
	{
		const dx = 23 + round(4 * sin(PI * i / 6));
		Line(dx, 17, dx, 15 - (i % 3), teal);
	}
	Line(x, y, x - 5, y + 9, rim, 2);
	Line(x, y, x - 1, y + 2, red, 2);
	Arm(8, 24, x - 4, y + 7);
}

function Carton(x, y, tape)
{
	Tile(x, y, 11, 9, ochre);
	Box(x + 1, y + 1, 9, 5, gold);
	Box(x + 4, y + 1, 3, 4, tape);
	Box(x + 7, y + 5, 2, 2, paper);
}

function Assets()
{
	const x = 8 + Wave(6);
	const y = 21 + Wave(2, PI / 2);
	Ember(13, 16, Wave(), 0);
	Carton(12, 23, blue);
	Carton(21, 21, mint);
	Carton(x, y, lilac);
	Hand(x + 1, y + 4);
	Hand(x + 9, y + 4);
}

function Import()
{
	const opening = Beat(0, 0, 1, 2, 3, 4, 4, 4, 4, 3, 2, 1);
	Ember(11, 17, 0, 1 - Math.floor(opening / 2));
	if (opening)
	{
		const y = 22 - opening * 3;
		Cube(23, y, frost, mint, teal);
		if (opening === 4) Star(29, y - 5);
	}
	Tile(14, 21, 17, 10, ochre);
	Box(15, 22, 15, 6, gold);
	Box(21, 22, 3, 5, paper);
	Line(14, 20, 21 - opening * 2, 20 - opening, ochre, 2);
	Line(29, 20, 22 + opening * 2, 20 - opening, ochre, 2);
	Hand(14, 23 - opening);
}

function SaveGame()
{
	const y = 13 + Beat(0, -1, -2, 0, 2, 2);
	Ember(11, 18, 0, Wave());
	Tile(16, y, 16, 15, teal);
	Box(19, y + 1, 10, 6, silver);
	Box(25, y + 2, 2, 4, rim);
	Box(19, y + 9, 10, 5, paper);
	Box(20, y + 10, 8, 1, blue);
	Hand(16, y + 9);
	if (frame >= 6 && frame < 10) Star(28, y - 3, 3, mint);
}

function Play()
{
	const y = 22 + Wave();
	Ember(15 + Wave(), 17 + Wave(), 0, 1, frame === 6 ? 'joy' : '');
	Tile(5, y, 21, 7, steel);
	for (const x of [9, 21])
	{
		Oval(x, y + 4, 5, 5, rim);
		Oval(x, y + 3, 5, 4, silver);
	}
	Box(6, y + 2, 7, 2, ink);
	Box(9, y, 2, 6, ink);
	Box(20, y + 4, 2, 2, teal);
	Box(22, y + 1, 2, 2, red);
	Hand(6 + Wave(), y + 4);
	Hand(24, y + Beat(4, 4, 2));
}

function Review()
{
	Ember(11, 18, 0, Beat(-1, 0, 1));
	Tile(17, 9, 15, 20, ochre);
	Box(19, 11, 11, 16, paper);
	Box(21, 8, 7, 4, steel);
	for (let row = 0; row < 3; ++row)
	{
		const y = 15 + 5 * row;
		Box(25, y, 4, 1, silver);
		if (frame % 12 >= 4 * row + 1)
		{
			Line(20, y, 21, y + 1, teal, 2);
			Line(21, y + 1, 23, y - 2, teal, 2);
		}
	}
	Arm(11, 24, 18, 15 + Math.floor(frame / 4) * 5);
}

function Configure()
{
	const angle = Beat(-.6, -.25, .1, .6, .8, .25);
	const dx = sin(angle), dy = cos(angle);
	const x = 24, y = 11;
	Ember(11, 18, 0);
	Line(x, y, x - dx * 10, y + dy * 10, steel, 4);
	Line(x, y, x - dx * 10, y + dy * 10, silver, 2);
	Oval(x, y, 5, 5, silver);
	Oval(x + 2 * dx, y - 2 * dy, 3, 3, rim);
	Line(x, y, x + dx * 6, y - dy * 6, rim, 2);
	Arm(13, 23, x - dx * 9, y + dy * 9);
}

function Build()
{
	const h = Beat(6, 6, 4, 1, 0, 0, 0, 0, 0, 1, 3, 5);
	Ember(10, 17 + Wave(), 0, 1);
	Tile(16, 17, 15, 14, ochre);
	Box(17, 18, 13, 10, gold);
	Box(22, 17, 4, 13, red);
	Tile(15, 15 - h, 17, 5, gold);
	Box(22, 16 - h, 4, 3, red);
	Hand(16, 17 - h);
	if (!h) Star(26, 11, frame % 2 + 1);
}

function Delegate()
{
	Ember(11, 18, 0, Wave());
	const y = 14 + Wave(5);
	Line(15, 22, 24, y, silver, 2);
	Hand(15, 22);
	for (const i of [0, 1, 2])
	{
		const py = 6 + 10 * i;
		Oval(28, py, 3, 3, ember);
		Box(27, py - 4, 2, 2, ember);
		Box(26, py - 1, 5, 3, face);
		Pixel(27, py, ink);
		Pixel(29, py, ink);
		if (Math.abs(py - y) < 6) Star(23, py, 1, mint);
	}
}

function Communicate()
{
	const y = 14 + Wave();
	Ember(12, 18, 1, 0);
	Box(22, y - 8, 2, 8, steel);
	Tile(20, y, 10, 15, steel);
	Box(22, y + 2, 6, 4, mint);
	Box(22, y + 7, 6, 1, rim);
	Box(22, y + 9, 6, 1, rim);
	Hand(20, y + 10);
	for (let i = 0; i <= Math.floor(frame % 6 / 2); ++i)
	{
		Box(26 + i * 2, y - 4 - i, 1, 2 + 2 * i, gold);
	}
}

function Wait()
{
	const y = 19 + Wave();
	Ember(15, y, 0, 0, frame < 2 ? 'blink' : '', 3);
	for (const x of [7, 21])
	{
		Oval(x, 28, 3, 2, shade);
		Oval(x, 27, 3, 2, ember);
	}
	Hand(13, y + 5);
	Hand(17, y + 5);
}

function Approval()
{
	const x = 26 + Wave(2);
	const y = 10 + Wave(3, PI / 2);
	Ember(11, 18, 1, -1);
	Arm(18, 22, x, y);
	Oval(x, y, 3, 3, ember);
	for (let i = 0; i < 3; ++i) Box(x - 2 + 2 * i, y - 5 + i % 2, 1, 4, ember);
	Box(x - 5, y - 2, 3, 3, ember);
}

function ErrorPose()
{
	const x = 13 + Beat(0, -1, 0, 1, 0, 0);
	Ember(x, 19, 0, 1, 'worry');
	Arm(x - 6, 24, x - 8, 20 + Wave());
	Arm(x + 6, 24, x + 8, 20 - Wave());
	const y = 6 + frame % 6;
	Oval(26, y, 2, 2, blue);
	Box(26, y - 3, 1, 2, blue);
}

function Success()
{
	const lift = Beat(0, 0, 1, 3, 5, 6, 6, 5, 3, 1, 0, 0);
	const y = 19 - round(lift * .65);
	Ember(15, y, 0, 0, 'joy', Math.floor(lift / 2));
	for (const side of [-1, 1])
	{
		Arm(15 + 7 * side, y + 4, 15 + 13 * side, y + 3 - lift);
		Star(15 + 11 * side, 5 + (frame + side * 2 + 12) % 8, 1 + frame % 2);
		Box(15 + side * 13, 19 + frame, 2, 2, side > 0 ? mint : red);
	}
}

const poses = [
	Think, Plan, Write, Program, ReadCode, Debug, Compile, Research, Search,
	Construct, Place, Physics, Animate, Materials, Shaders, Lighting, Camera, Audio, Interface,
	Paint, Assets, Import, SaveGame, Play, Review, Configure, Build,
	Delegate, Communicate, Wait, Approval, ErrorPose, Success
];

function Render()
{
	const width = frames * size;
	const height = poses.length * size;
	const pixels = new Uint32Array(width * height);
	for (const [row, pose] of poses.entries())
	{
		const unique = new Set();
		for (frame = 0; frame < frames; ++frame)
		{
			cycle = frame * 2 * PI / frames;
			cell = new Uint32Array(size * size);
			pose();
			unique.add(cell.join());
			for (let y = 0; y < size; ++y)
			{
				const offset = (row * size + y) * width + frame * size;
				pixels.set(cell.subarray(y * size, (y + 1) * size), offset);
			}
		}
		if (unique.size < 8) throw new Error(pose.name + ' has too few distinct frames');
	}
	return { width, height, pixels };
}

// Write unpremultiplied RGBA in the editor's top-left convention.
function Chunk(name, data)
{
	const result = Buffer.alloc(data.length + 12);
	result.writeUInt32BE(data.length);
	result.write(name, 4);
	data.copy(result, 8);
	let crc = -1;
	for (const value of result.subarray(4, -4))
	{
		crc ^= value;
		for (let bit = 0; bit < 8; ++bit)
		{
			crc = (crc >>> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
		}
	}
	result.writeUInt32BE(~crc >>> 0, data.length + 8);
	return result;
}

function Save(path, { width, height, pixels })
{
	const header = Buffer.alloc(13);
	header.writeUInt32BE(width);
	header.writeUInt32BE(height, 4);
	header[8] = 8;
	header[9] = 6;
	const rows = Buffer.alloc((width * 4 + 1) * height);
	for (let i = 0; i < pixels.length; ++i)
	{
		rows.writeUInt32BE(pixels[i], 4 * i + Math.floor(i / width) + 1);
	}
	writeFileSync(path, Buffer.concat([
		Buffer.from('89504e470d0a1a0a', 'hex'),
		Chunk('IHDR', header),
		Chunk('IDAT', deflateSync(rows, { level: 9 })),
		Chunk('IEND', Buffer.alloc(0))
	]));
}

Save(new URL('../../icons/Ember/tasks.png', import.meta.url), Render());
