#!/usr/bin/env python3
"""make-places.py - writes the buildings of data/places/ and the wrecks of data/vehicles/wrecks/

Copyright 2027 Zach Podbielniak
SPDX-License-Identifier: AGPL-3.0-or-later

Walls with openings, shelves and fences are many boxes that have to fit: they are worked out
here, and the prefabs in data/places/ are what comes out.  Change this and run it again, do
not edit them.  Metres; x along the road, y up, z to the right of x; each place has its
origin on the ground.

  tools/make-places.py            all of them
  tools/make-places.py station    one of them
"""

import math
import random
import re
import sys
import uuid
from pathlib import Path

ROOT: Path = Path(__file__).resolve().parent.parent
DATA: Path = ROOT / 'data'
ENGINE: Path = ROOT / 'deps' / 'libregnum' / 'data'
LICENSE: str = '# Copyright 2027 Zach Podbielniak\n# SPDX-License-Identifier: AGPL-3.0-or-later\n'


def num(value: float) -> str:
	text: str = f'{value:.4f}'.rstrip('0').rstrip('.')
	return '0' if text in ('-0', '') else text


class Place(object):
	"""A prefab that is put together from boxes, cylinders, meshes, lights and other prefabs."""

	def __init__(self, name: str, about: str):
		self.name: str = name
		self.about: str = about
		self.lines: list[str] = []
		self.count: int = 0
		self.names: dict[str, int] = {}
		self.seen: dict[str, dict] = {}
		self.bodies: dict[str, list[str]] = {}

	def head(self, name: str, at: tuple, turn: tuple = (0, 0, 0)) -> None:
		self.count += 1
		used: int = self.names.get(name, 0)
		self.names[name] = used + 1
		label: str = name if used == 0 else f'{name}-{used + 1}'
		guid: uuid.UUID = uuid.uuid5(uuid.NAMESPACE_URL, f'librecounty/{self.name}/{label}')
		self.lines.append(f'      - name: {label}\n        guid: {guid}')
		where: str = ', '.join(num(v) for v in at)
		spin: str = f', rotation: [{", ".join(num(v) for v in turn)}]' if any(turn) else ''
		self.lines.append(f'        transform: {{location: [{where}]{spin}}}')

	def face(self, material: str, corners: list, normal: tuple, spread: list) -> None:
		"""Two triangles, with the texture coordinates of each corner."""
		mesh: dict = self.seen.setdefault(material, {'v': [], 't': [], 'n': [], 'f': []})
		first: int = len(mesh['v']) + 1
		mesh['n'].append(normal)
		mesh['v'] += corners
		mesh['t'] += spread
		for a, b, c in ((0, 1, 2), (0, 2, 3)) if len(corners) == 4 else ((0, 1, 2),):
			mesh['f'].append((first + a, first + b, first + c, len(mesh['n'])))

	def solid(self, shape: str, made: str) -> None:
		self.bodies.setdefault(made, []).append(shape)

	def box(self, name: str, material: str, x0: float, x1: float, y0: float, y1: float, z0: float, z1: float,
	        solid: bool = True, made: str = '', turn: tuple = (0, 0, 0)) -> None:
		"""A box between two corners; @made is what a bullet and a sound find there."""
		middle: tuple = ((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2)
		half: tuple = ((x1 - x0) / 2, (y1 - y0) / 2, (z1 - z0) / 2)
		plane: float = plane_size(material)
		self.count += 1

		def put(x: float, y: float, z: float) -> tuple:
			x, y, z = spin((x, y, z), turn)
			return (x + middle[0], y + middle[1], z + middle[2])

		# of each side: its normal, the way to the right of who looks at it, and up
		sides: list = [((0, 0, 1), (1, 0, 0), (0, 1, 0)), ((0, 0, -1), (-1, 0, 0), (0, 1, 0)), ((1, 0, 0), (0, 0, -1), (0, 1, 0)),
		               ((-1, 0, 0), (0, 0, 1), (0, 1, 0)), ((0, 1, 0), (1, 0, 0), (0, 0, -1)), ((0, -1, 0), (1, 0, 0), (0, 0, 1))]
		for normal, right, up in sides:
			wide: float = sum(abs(right[k]) * half[k] for k in range(3))
			tall: float = sum(abs(up[k]) * half[k] for k in range(3))
			corners: list = []
			spread: list = []
			for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
				at: list = [normal[k] * half[k] + a * right[k] * half[k] + b * up[k] * half[k] for k in range(3)]
				corners.append(put(*at))
				if plane > 0:
					# where a wall goes on in another box its bricks go on as well
					u0: float = sum(right[k] * middle[k] for k in range(3)) if not any(turn) else 0.0
					v0: float = sum(up[k] * middle[k] for k in range(3)) if not any(turn) else 0.0
					spread.append(((u0 + a * wide) / plane, (v0 + b * tall) / plane))
				else:
					spread.append(((a + 1) / 2, (b + 1) / 2))
			self.face(material, corners, spin(normal, turn), spread)
		if solid:
			tilt: str = f', rotation: [{", ".join(num(v * 57.29578) for v in turn)}]' if any(turn) else ''
			self.solid(f'{{kind: box, half_extents: [{", ".join(num(v) for v in half)}], offset: [{", ".join(num(v) for v in middle)}]{tilt}}}', made)

	def pole(self, name: str, material: str, x: float, z: float, y0: float, y1: float, radius: float, solid: bool = True, turn: tuple = (0, 0, 0)) -> None:
		"""A cylinder that stands; lying down or leaning with @turn."""
		middle: tuple = (x, (y0 + y1) / 2, z)
		half: float = (y1 - y0) / 2
		plane: float = plane_size(material) or 1.0
		n: int = 8 if radius < 0.03 else 14 if radius < 0.2 else 24
		self.count += 1

		def put(a: float, h: float, r: float) -> tuple:
			px, py, pz = spin((r * math.cos(a), h, r * math.sin(a)), turn)
			return (px + middle[0], py + middle[1], pz + middle[2])
		for i in range(n):
			a: float = 2 * math.pi * i / n
			b: float = 2 * math.pi * (i + 1) / n
			m: float = (a + b) / 2
			self.face(material, [put(b, -half, radius), put(a, -half, radius), put(a, half, radius), put(b, half, radius)],
			          spin((math.cos(m), 0, math.sin(m)), turn), [(-b * radius / plane, 0), (-a * radius / plane, 0), (-a * radius / plane, 2 * half / plane), (-b * radius / plane, 2 * half / plane)])
			for h, first, second, up in ((half, b, a, 1), (-half, a, b, -1)):
				ring: list = [(0.5, 0.5), (0.5 + 0.4 * math.cos(first), 0.5 + 0.4 * math.sin(first)), (0.5 + 0.4 * math.cos(second), 0.5 + 0.4 * math.sin(second))]
				self.face(material, [put(0, h, 0), put(first, h, radius), put(second, h, radius)], spin((0, up, 0), turn), ring)
		if solid:
			tilt: str = f', rotation: [{", ".join(num(v * 57.29578) for v in turn)}]' if any(turn) else ''
			self.solid(f'{{kind: cylinder, radius: {num(radius)}, height: {num(2 * half)}, offset: [{", ".join(num(v) for v in middle)}]{tilt}}}', '')

	def mesh(self, name: str, asset: str, material: str, at: tuple, yaw: float = 0.0, scale: float = 1.0, body: tuple = ()) -> None:
		self.head(name, at, (0, yaw, 0))
		if scale != 1.0:
			self.lines[-1] = self.lines[-1][:-1] + f', scale: [{num(scale)}, {num(scale)}, {num(scale)}]}}'
		self.lines.append(f'        visual: {{kind: mesh_asset, asset: {asset}, material: {material}}}')
		if body:
			half: str = ', '.join(num(v / 2) for v in body)
			self.lines.append(f'        physics: {{body: static, shapes: [{{kind: box, half_extents: [{half}], offset: [0, {num(body[1] / 2)}, 0]}}]}}')

	def prefab(self, name: str, source: str, at: tuple, yaw: float = 0.0, roll: float = 0.0) -> None:
		self.head(name, at, (roll, yaw, 0))
		self.lines.append(f'        prefab: {{source: {source}, storage: reference}}')

	def lamp(self, name: str, at: tuple, color: tuple, intensity: float, reach: float, shadows: bool = False) -> None:
		self.head(name, at)
		tint: str = ', '.join(num(v) for v in color)
		self.lines.append(f'        visual: {{kind: light, params: {{light_type: point, intensity: {num(intensity)}, range: {num(reach)}, cast_shadows: {"true" if shadows else "false"}, color: [{tint}]}}}}')

	def wall_x(self, name: str, material: str, x0: float, x1: float, z: float, thick: float, height: float, holes: list, made: str = 'concrete', base: float = 0.0) -> None:
		"""A wall along x with holes (x0, x1, y0, y1) in it, from left to right."""
		self.wall(name, material, x0, x1, height, holes, made, base, lambda a, b: (a, b, z - thick / 2, z + thick / 2))

	def wall_z(self, name: str, material: str, z0: float, z1: float, x: float, thick: float, height: float, holes: list, made: str = 'concrete', base: float = 0.0) -> None:
		"""The same along z."""
		self.wall(name, material, z0, z1, height, holes, made, base, lambda a, b: (x - thick / 2, x + thick / 2, a, b))

	def wall(self, name, material, a0, a1, height, holes, made, base, place) -> None:
		def put(a: float, b: float, low: float, high: float) -> None:
			if b - a > 0.005 and high - low > 0.005:
				x0, x1, z0, z1 = place(a, b)
				self.box(name, material, x0, x1, base + low, base + high, z0, z1, True, made)
		at: float = a0
		for h0, h1, low, high in sorted(holes):
			put(at, h0, 0.0, height)
			put(h0, h1, 0.0, low)
			put(h0, h1, high, height)
			at = h1
		put(at, a1, 0.0, height)

	def write(self) -> None:
		path: Path = DATA / 'places' / f'{self.name}.rprefab'
		root: uuid.UUID = uuid.uuid5(uuid.NAMESPACE_URL, f'librecounty/{self.name}')
		folder: Path = DATA / 'places' / self.name
		folder.mkdir(parents=True, exist_ok=True)
		for material, mesh in sorted(self.seen.items()):
			stem: str = Path(material).name.split('.')[0]
			out: list[str] = [f'# {stem}.obj of {self.name}, written by tools/make-places.py', f'o {stem}']
			out += ['v ' + ' '.join(num(c) for c in v) for v in mesh['v']]
			out += ['vt ' + ' '.join(num(c) for c in t) for t in mesh['t']]
			out += ['vn ' + ' '.join(num(c) for c in n) for n in mesh['n']]
			out += [f'f {a}/{a}/{n} {b}/{b}/{n} {c}/{c}/{n}' for a, b, c, n in mesh['f']]
			(folder / f'{stem}.obj').write_text('\n'.join(out) + '\n')
			self.head(f'{self.name}-{stem}', (0, 0, 0))
			self.lines.append(f'        visual: {{kind: mesh_asset, asset: places/{self.name}/{stem}.obj, material: {material}}}')
		for i, (made, shapes) in enumerate(sorted(self.bodies.items())):
			self.head(f'{self.name}-body-{i}', (0, 0, 0))
			self.lines.append('        physics:\n          body: static\n          shapes:\n' + '\n'.join(f'            - {shape}' for shape in shapes))
			if made:
				self.lines.append(f'        components:\n          - {{type: weight3d, props: {{made-of: "{made}"}}}}')
		path.write_text(f'# {path.name} - {self.about}\n#\n{LICENSE}#\n# Written by tools/make-places.py.\ntype: prefab\nname: {self.name}\nnodes:\n'
		                f'  - name: {self.name}\n    guid: {root}\n    children:\n' + '\n'.join(self.lines) + '\n')
		print(f'{path.relative_to(ROOT)}: {self.count} parts')


def spin(at: tuple, turn: tuple) -> tuple:
	"""Turned about x, then y, then z, as the engine does."""
	x, y, z = at
	if turn[0]:
		y, z = y * math.cos(turn[0]) - z * math.sin(turn[0]), y * math.sin(turn[0]) + z * math.cos(turn[0])
	if turn[1]:
		x, z = x * math.cos(turn[1]) + z * math.sin(turn[1]), -x * math.sin(turn[1]) + z * math.cos(turn[1])
	if turn[2]:
		x, y = x * math.cos(turn[2]) - y * math.sin(turn[2]), x * math.sin(turn[2]) + y * math.cos(turn[2])
	return (x, y, z)


def plane_size(material: str) -> float:
	"""Metres one picture of a material goes over; 0 for a sign, which is as big as its box."""
	if material.startswith('signs/'):
		return 0.0
	if material.endswith('chainlink.rmat'):
		return 0.11
	found = re.search(r'^plane_size: ([0-9.]+)', (DATA / material).read_text(), re.M)
	return float(found.group(1)) if found else 1.0


def wreck(source: str, name: str, about: str, paint: str) -> None:
	"""A car nobody drives any more: the model of the engine without what makes it go."""
	text: str = (ENGINE / 'vehicles' / source / f'{source}.rprefab').read_text()
	text = re.sub(r'^#.*\n', '', text, flags=re.M)
	text = re.sub(r'^( *)components:\n(?:\1  .*\n)+', '', text, flags=re.M)
	text = text.replace('body: dynamic', 'body: static').replace(f'vehicles/{source}/paint.rmat', f'vehicles/wrecks/{paint}.rmat')
	# no battery has lasted that long
	text = re.sub(r'^ *visual: \{kind: light.*\n', '', text, flags=re.M)
	text = re.sub(r'vehicles/common/lamp-(white|amber|red).rmat', r'textures/lamp-dead-\1.rmat', text)
	text = re.sub(r'guid: [0-9a-f-]+', lambda m: f'guid: {uuid.uuid5(uuid.NAMESPACE_URL, name + m.group(0))}', text)
	text = text.replace(f'name: {source}\n', f'name: {name}\n')
	(DATA / 'vehicles' / 'wrecks' / f'{name}.rprefab').write_text(f'# {name}.rprefab - {about}\n#\n{LICENSE}#\n# Written by tools/make-places.py.\n{text}')
	print(f'data/vehicles/wrecks/{name}.rprefab')


def shelf(place: Place, x: float, z: float, length: float, seed: int, full: float = 0.4, y: float = 0.13) -> None:
	"""A gondola of a shop, most of it empty, with what nobody took."""
	dice: random.Random = random.Random(seed)
	goods: list[str] = ['textures/goods-red.rmat', 'textures/goods-blue.rmat', 'textures/goods-white.rmat', 'textures/goods-yellow.rmat', 'textures/goods-green.rmat']
	place.box('shelf-back', 'textures/enamel.rmat', x - length / 2, x + length / 2, y, y + 1.45, z - 0.02, z + 0.02, True, 'mild-steel 1 mm')
	place.box('shelf-foot', 'textures/enamel.rmat', x - length / 2, x + length / 2, y, y + 0.14, z - 0.42, z + 0.42)
	for level in (0.50, 0.86, 1.20):
		for side in (-1, 1):
			place.box('shelf-board', 'textures/enamel.rmat', x - length / 2, x + length / 2, y + level - 0.02, y + level, z + min(0, side * 0.36), z + max(0, side * 0.36), False)
	for level in (0.14, 0.50, 0.86, 1.20):
		for side in (-1, 1):
			at: float = x - length / 2 + 0.06
			while at < x + length / 2 - 0.2:
				wide: float = dice.uniform(0.07, 0.20)
				if dice.random() < full:
					deep: float = dice.uniform(0.06, 0.14)
					tall: float = dice.uniform(0.10, 0.25)
					middle: float = z + side * dice.uniform(0.14, 0.24)
					place.box('goods', dice.choice(goods), at, at + wide, y + level, y + level + tall, middle - deep / 2, middle + deep / 2, False, turn=(0, dice.uniform(-0.25, 0.25), 0))
				at += wide + dice.uniform(0.02, 0.22)


def litter(place: Place, x0: float, x1: float, z0: float, z1: float, count: int, seed: int, y: float = 0.0) -> None:
	"""Paper, cartons and broken things on the floor."""
	dice: random.Random = random.Random(seed)
	for _ in range(count):
		x: float = dice.uniform(x0, x1)
		z: float = dice.uniform(z0, z1)
		kind: float = dice.random()
		turn: tuple = (0, dice.uniform(0, 3.1), 0)
		if kind < 0.6:
			place.box('paper', 'textures/paper.rmat', x, x + 0.21, y + 0.003, y + 0.006, z, z + 0.29, False, turn=turn)
		elif kind < 0.85:
			size: float = dice.uniform(0.18, 0.42)
			place.box('carton', 'textures/carton.rmat', x, x + size, y, y + size * 0.7, z, z + size * 0.8, False, turn=turn)
		else:
			place.box('board', 'textures/planks.texture.yaml', x, x + 0.9, y, y + 0.03, z, z + 0.12, False, turn=turn)


def fence(place: Place, x0: float, z0: float, x1: float, z1: float, name: str = 'fence') -> None:
	"""Chain link between posts, 2.2 m high, along x or along z."""
	along_x: bool = abs(x1 - x0) > abs(z1 - z0)
	length: float = abs(x1 - x0) if along_x else abs(z1 - z0)
	n: int = max(round(length / 2.8), 1)
	for i in range(n + 1):
		place.pole('post', 'textures/galvanized.rmat', x0 + (x1 - x0) * i / n, z0 + (z1 - z0) * i / n, 0.0, 2.3, 0.032, False)
	half: float = 0.006
	if along_x:
		place.box(name, 'textures/chainlink.rmat', min(x0, x1), max(x0, x1), 0.0, 2.2, z0 - half, z0 + half)
	else:
		place.box(name, 'textures/chainlink.rmat', x0 - half, x0 + half, 0.0, 2.2, min(z0, z1), max(z0, z1))


def station() -> None:
	p: Place = Place('station', 'the gas station: forecourt, canopy, shop, yard with a container, and a delivery trailer')
	block: str = 'textures/block.texture.yaml'
	concrete: str = 'textures/concrete.texture.yaml'
	# ------------------------------------------------------------------ forecourt
	p.box('forecourt', concrete, -19, 19, -0.45, 0.05, -9.2, 11, True, 'concrete')
	p.box('shop-slab', concrete, -10.3, 10.3, -0.40, 0.12, -18.4, -8.0, True, 'concrete')
	# ------------------------------------------------------------------ canopy
	for x in (-6.2, 6.2):
		for z in (-0.6, 5.8):
			p.box('column', 'textures/enamel.rmat', x - 0.17, x + 0.17, 0.05, 4.7, z - 0.17, z + 0.17, True, 'mild-steel 4 mm')
			p.box('column-guard', 'textures/hazard.texture.yaml', x - 0.24, x + 0.24, 0.05, 0.95, z - 0.24, z + 0.24, True)
	p.box('canopy', 'textures/enamel.rmat', -9.0, 9.0, 4.72, 5.0, -3.2, 8.4, True, 'mild-steel 2 mm')
	for z0, z1 in ((-3.35, -3.2), (8.4, 8.55)):
		p.box('fascia', 'textures/fascia.rmat', -9.15, 9.15, 4.55, 5.35, z0, z1, False)
		p.box('fascia-stripe', 'textures/fascia-stripe.rmat', -9.16, 9.16, 4.72, 4.88, z0 - 0.01, z1 + 0.01, False)
	for x0, x1 in ((-9.15, -9.0), (9.0, 9.15)):
		p.box('fascia', 'textures/fascia.rmat', x0, x1, 4.55, 5.35, -3.2, 8.4, False)
		p.box('fascia-stripe', 'textures/fascia-stripe.rmat', x0 - 0.01, x1 + 0.01, 4.72, 4.88, -3.2, 8.4, False)
	for x in (-5.4, 0.0, 5.4):
		for z in (0.0, 5.2):
			p.box('canopy-lamp', 'textures/lamp-dead.rmat', x - 0.55, x + 0.55, 4.67, 4.73, z - 0.3, z + 0.3, False)
	# ------------------------------------------------------------------ pumps
	for x in (-3.6, 3.6):
		p.box('island', 'textures/kerb.texture.yaml', x - 2.0, x + 2.0, 0.05, 0.20, 2.05, 3.15, True, 'concrete')
		for side in (-0.95, 0.95):
			px: float = x + side
			p.box('pump', 'textures/enamel-red.rmat', px - 0.36, px + 0.36, 0.20, 1.30, 2.33, 2.87, True, 'mild-steel 1.5 mm')
			p.box('pump-head', 'textures/enamel.rmat', px - 0.40, px + 0.40, 1.30, 1.95, 2.30, 2.90, True, 'mild-steel 1.5 mm')
			for z0, z1 in ((2.285, 2.30), (2.90, 2.915)):
				p.box('pump-display', 'textures/display-dead.rmat', px - 0.26, px + 0.26, 1.52, 1.82, z0, z1, False)
			for z in (2.28, 2.92):
				p.box('nozzle', 'textures/rubber-black.rmat', px + 0.20, px + 0.27, 0.85, 1.20, z - 0.05, z + 0.05, False)
				p.pole('hose', 'textures/rubber-black.rmat', px + 0.38, z, 0.45, 1.75, 0.016, False, (0.0, 0.0, 0.08))
		p.pole('bollard', 'textures/hazard.texture.yaml', x - 2.25, 2.6, 0.05, 1.0, 0.09)
		p.pole('bollard', 'textures/hazard.texture.yaml', x + 2.25, 2.6, 0.05, 1.0, 0.09)
	p.box('bin', 'textures/rust.texture.yaml', 0.0 - 0.28, 0.28, 0.05, 1.0, 2.35, 2.9, True, 'mild-steel 1 mm')
	# ------------------------------------------------------------------ shop: 19 x 9 m, 3.3 m inside
	tall: float = 3.3
	p.wall_x('front', block, -9.6, 9.6, -9.0, 0.22, tall, [(-8.2, -5.2, 0.75, 2.5), (-4.6, -1.5, 0.75, 2.5), (-0.62, 0.62, 0.0, 2.2), (1.7, 5.0, 0.75, 2.5)], base=0.12)
	p.wall_x('back', block, -9.6, 9.6, -18.0, 0.22, tall, [(6.2, 7.15, 0.0, 2.1)], base=0.12)
	p.wall_z('side', block, -17.9, -9.1, -9.5, 0.22, tall, [], base=0.12)
	p.wall_z('side', block, -17.9, -9.1, 9.5, 0.22, tall, [(-12.4, -11.2, 1.3, 2.3)], base=0.12)
	p.wall_z('store-wall', 'textures/plaster.texture.yaml', -17.9, -9.1, 5.6, 0.12, tall, [(-15.4, -14.45, 0.0, 2.08)], 'plaster 25 mm', base=0.12)
	p.box('floor', 'textures/vinyl.texture.yaml', -9.4, 9.4, 0.10, 0.13, -17.9, -9.1, False)
	p.box('ceiling', 'textures/ceiling.texture.yaml', -9.4, 9.4, 2.98, 3.02, -17.9, -9.1, False)
	p.box('roof', 'textures/roofing.texture.yaml', -9.9, 9.9, 3.42, 3.62, -18.4, -8.3, True, 'mild-steel 1 mm, pine')
	p.box('parapet', 'textures/fascia.rmat', -9.95, 9.95, 3.30, 4.10, -8.42, -8.28, False)
	p.box('parapet-stripe', 'textures/fascia-stripe.rmat', -9.96, 9.96, 3.45, 3.60, -8.44, -8.26, False)
	p.box('sign-shop', 'signs/shop.rmat', -2.4, 2.4, 3.64, 4.06, -8.27, -8.24, False)
	for x0, x1, broken in ((-8.2, -5.2, False), (-4.6, -1.5, True), (1.7, 5.0, False)):
		p.box('sash', 'textures/aluminium.rmat', x0, x1, 0.87, 0.93, -9.05, -8.95, False)
		p.box('sash', 'textures/aluminium.rmat', x0, x1, 2.56, 2.62, -9.05, -8.95, False)
		middle: float = (x0 + x1) / 2
		for x in (x0 + 0.03, middle, x1 - 0.03):
			p.box('mullion', 'textures/aluminium.rmat', x - 0.03, x + 0.03, 0.87, 2.62, -9.05, -8.95, False)
		p.box('pane', 'textures/glass-dirty.rmat', x0 + 0.06, middle - 0.03, 0.93, 2.56, -9.01, -8.99, False)
		if not broken:
			p.box('pane', 'textures/glass-dirty.rmat', middle + 0.03, x1 - 0.06, 0.93, 2.56, -9.01, -8.99, False)
	# boards somebody nailed over one of them
	for i, y in enumerate((1.05, 1.38, 1.72, 2.06, 2.36)):
		p.box('nailed-board', 'textures/planks.texture.yaml', 1.55, 5.15, y, y + 0.22, -8.89, -8.865, False, turn=(0, 0, (-0.03, 0.02, -0.015, 0.035, -0.02)[i]))
	# the door stands open to the inside
	p.box('door-frame', 'textures/aluminium.rmat', -0.66, -0.60, 0.12, 2.32, -9.08, -8.92, False)
	p.box('door-frame', 'textures/aluminium.rmat', 0.60, 0.66, 0.12, 2.32, -9.08, -8.92, False)
	p.box('door-leaf', 'textures/glass-dirty.rmat', -0.60, -0.57, 0.16, 2.28, -10.22, -9.08, False)
	p.box('door-rail', 'textures/aluminium.rmat', -0.62, -0.55, 1.05, 1.13, -10.22, -9.08, False)
	# ------------------------------------------------------------------ inside
	for i, z in enumerate((-11.6, -13.6, -15.6)):
		shelf(p, -4.6, z, 5.2, 10 + i, (0.45, 0.25, 0.35)[i])
	p.box('counter', 'textures/counter.rmat', 2.0, 5.3, 0.12, 1.08, -11.9, -11.3, True, 'particle-board 19 mm')
	p.box('counter', 'textures/counter.rmat', 1.5, 2.0, 0.12, 1.08, -11.9, -9.5, True, 'particle-board 19 mm')
	p.box('counter-top', 'textures/steel-worn.rmat', 1.45, 5.35, 1.08, 1.12, -11.95, -11.25, False)
	p.box('counter-top', 'textures/steel-worn.rmat', 1.45, 2.05, 1.08, 1.12, -11.25, -9.45, False)
	p.box('till', 'textures/display-dead.rmat', 2.6, 3.0, 1.12, 1.42, -11.8, -11.45, False, turn=(0, 0.2, 0))
	for i in range(4):
		x: float = -8.9 + i * 0.95
		p.box('cooler', 'textures/enamel.rmat', x, x + 0.93, 0.12, 2.2, -17.85, -17.15, True, 'mild-steel 1 mm')
		p.box('cooler-door', 'textures/glass-dirty.rmat', x + 0.06, x + 0.87, 0.35, 2.0, -17.14, -17.12, False)
	for y in (0.55, 1.0, 1.45):
		p.box('store-shelf', 'textures/planks.texture.yaml', 7.3, 9.35, y, y + 0.03, -17.85, -17.35, False)
	litter(p, -9.0, 5.0, -17.0, -9.6, 26, 3, 0.13)
	# ------------------------------------------------------------------ yard at the left: container, fence, pallets
	p.box('yard', concrete, -30, -10.3, -0.45, 0.03, -20, -6, True, 'concrete')
	cx0, cx1, cz0, cz1 = -26.4, -20.3, -15.2, -12.76
	p.box('container-floor', 'textures/planks.texture.yaml', cx0, cx1, 0.05, 0.20, cz0, cz1, True)
	p.box('container-wall', 'textures/corrugated-blue.texture.yaml', cx0, cx1, 0.20, 2.62, cz0, cz0 + 0.05, True, 'mild-steel 2 mm')
	p.box('container-wall', 'textures/corrugated-blue.texture.yaml', cx0, cx1, 0.20, 2.62, cz1 - 0.05, cz1, True, 'mild-steel 2 mm')
	p.box('container-end', 'textures/corrugated-blue.texture.yaml', cx0, cx0 + 0.05, 0.20, 2.62, cz0, cz1, True, 'mild-steel 2 mm')
	p.box('container-roof', 'textures/corrugated-blue.texture.yaml', cx0, cx1, 2.58, 2.66, cz0, cz1, True, 'mild-steel 2 mm')
	for z in (cz0, cz1 - 0.12):
		p.box('container-post', 'textures/rust.texture.yaml', cx1 - 0.12, cx1 + 0.02, 0.05, 2.68, z, z + 0.12, True)
	p.box('container-door', 'textures/corrugated-blue.texture.yaml', cx1, cx1 + 1.18, 0.22, 2.56, cz1 + 0.02, cz1 + 0.07, True, 'mild-steel 2 mm')
	fence(p, -30, -20, -10.5, -20)
	fence(p, -30, -20, -30, -6)
	fence(p, -30, -6, -24.5, -6)
	p.box('dumpster', 'textures/enamel-green.rmat', -13.6, -11.4, 0.18, 1.45, -19.0, -17.6, True, 'mild-steel 3 mm')
	p.box('dumpster-lid', 'textures/rubber-black.rmat', -13.65, -11.35, 1.45, 1.52, -19.05, -17.55, False, turn=(0.06, 0, 0))
	for i, (x, z, yaw) in enumerate(((-16.2, -18.6, 0.1), (-16.1, -18.6, 0.16), (-16.25, -18.55, 0.04))):
		p.mesh('pallet', 'vehicles/cargo/pallet.mesh.yaml', 'textures/planks.texture.yaml', (x, 0.03 + i * 0.145, z), yaw, 1.0, (1.2, 0.14, 0.8))
	for x, z in ((-18.4, -18.9), (-19.1, -18.5), (-18.7, -18.1)):
		p.pole('drum', 'textures/rust.texture.yaml', x, z, 0.03, 0.91, 0.29)
	# ------------------------------------------------------------------ delivery trailer at the right, open at the back (-x)
	tx0, tx1, tz0, tz1 = 11.2, 18.4, -6.3, -3.8
	p.box('trailer-floor', 'textures/planks.texture.yaml', tx0, tx1, 0.98, 1.06, tz0, tz1, True, 'pine')
	p.box('trailer-wall', 'signs/trailer-side.rmat', tx0, tx1, 1.06, 3.52, tz0 - 0.03, tz0, True, 'aluminium 2 mm')
	p.box('trailer-wall', 'signs/trailer-side.rmat', tx0, tx1, 1.06, 3.52, tz1, tz1 + 0.03, True, 'aluminium 2 mm')
	p.box('trailer-nose', 'textures/enamel.rmat', tx1, tx1 + 0.03, 1.06, 3.52, tz0, tz1, True, 'aluminium 2 mm')
	p.box('trailer-roof', 'textures/enamel.rmat', tx0, tx1, 3.52, 3.56, tz0 - 0.03, tz1 + 0.03, True, 'aluminium 1 mm')
	p.box('trailer-bumper', 'textures/hazard.texture.yaml', tx0, tx0 + 0.08, 0.50, 0.62, tz0, tz1, True)
	p.box('trailer-rail', 'textures/rust.texture.yaml', tx0, tx1, 0.80, 0.98, tz0 + 0.7, tz0 + 0.82, False)
	p.box('trailer-rail', 'textures/rust.texture.yaml', tx0, tx1, 0.80, 0.98, tz1 - 0.82, tz1 - 0.7, False)
	p.box('trailer-door', 'textures/enamel.rmat', tx0 - 1.22, tx0, 1.02, 3.50, tz1 + 0.04, tz1 + 0.08, True, 'aluminium 2 mm')
	p.box('trailer-door', 'textures/enamel.rmat', tx0 - 1.22, tx0, 1.02, 3.50, tz0 - 0.08, tz0 - 0.04, True, 'aluminium 2 mm')
	for x in (12.6, 13.7):
		for z in (tz0 + 0.22, tz1 - 0.22):
			p.pole('trailer-tire', 'textures/rubber-black.rmat', x, z, 0.50 - 0.14, 0.50 + 0.14, 0.49, False, (1.5708, 0, 0))
	for z in (tz0 + 0.5, tz1 - 0.5):
		p.box('trailer-leg', 'textures/rust.texture.yaml', 17.2, 17.32, 0.05, 0.98, z - 0.06, z + 0.06, True)
	# a step up, and what is left of the load
	p.mesh('step-pallet', 'vehicles/cargo/pallet.mesh.yaml', 'textures/planks.texture.yaml', (9.6, 0.05, -5.0), 1.57, 1.0, (1.2, 0.14, 0.8))
	p.box('step', 'textures/planks.texture.yaml', 10.2, 10.65, 0.05, 0.38, -5.55, -4.5, True, 'pine')
	p.box('step', 'textures/planks.texture.yaml', 10.65, 11.2, 0.05, 0.72, -5.55, -4.5, True, 'pine')
	dice: random.Random = random.Random(8)
	for x, z, y, size in ((17.7, -5.8, 1.06, 0.62), (17.7, -5.05, 1.06, 0.58), (17.7, -4.3, 1.06, 0.62), (17.7, -5.75, 1.68, 0.5), (17.0, -5.8, 1.06, 0.55), (15.1, -4.25, 1.06, 0.45), (13.9, -5.9, 1.06, 0.5), (17.75, -4.4, 1.68, 0.44)):
		p.box('load', 'textures/carton.rmat', x - size / 2, x + size / 2, y, y + size * 0.95, z - size / 2, z + size / 2, True, 'cardboard 4 mm', (0, dice.uniform(-0.2, 0.2), 0))
	# ------------------------------------------------------------------ sign at the road
	p.box('pylon', 'textures/steel-worn.rmat', 15.4, 15.65, 0, 7.2, 12.2, 12.45, True, 'mild-steel 5 mm')
	p.box('pylon', 'textures/steel-worn.rmat', 17.15, 17.4, 0, 7.2, 12.2, 12.45, True, 'mild-steel 5 mm')
	p.box('sign-road', 'signs/road.rmat', 14.9, 17.9, 4.6, 7.6, 12.15, 12.5, False)
	p.box('sign-price', 'signs/price.rmat', 15.2, 17.6, 2.9, 4.4, 12.2, 12.45, False)
	p.write()
	wreck('hatchback', 'patrol', 'a patrol car of a county that is no more', 'patrol')
	wreck('hatchback', 'wreck-blue', 'a small car that was left behind', 'faded-blue')
	wreck('coupe', 'wreck-sand', 'a coupe that was left behind', 'faded-sand')


PLACES: dict = {'station': station}

if __name__ == '__main__':
	if '-h' in sys.argv or '--help' in sys.argv:
		print(__doc__)
		sys.exit(0)
	for wanted in sys.argv[1:] or list(PLACES):
		PLACES[wanted]()
