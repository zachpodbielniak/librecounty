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
				# How it sounds: the air does not ask what it weighs.  Bedding, boxes and clothes
				# have no bodies that it could see, so the walls swallow what those would.
				if made == 'concrete-block':
					self.lines.append('          - {type: air-surface3d, props: {material: mineral-wool}}')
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


def gable(p: Place, wall: str, roof: str, x0: float, x1: float, z0: float, z1: float, low: float, high: float, over: float = 0.45) -> None:
	"""A roof whose ridge goes along z, with a wall in each end."""
	middle: float = (x0 + x1) / 2
	half: float = (x1 - x0) / 2
	slope: float = math.atan2(high - low, half)
	long: float = math.hypot(high - low, half) + over
	plane: float = plane_size(wall)
	for side in (-1, 1):
		cx: float = middle + side * (long / 2) * math.cos(slope)
		cy: float = high - (long / 2) * math.sin(slope) + 0.08
		p.box('roof', roof, cx - long / 2, cx + long / 2, cy - 0.07, cy + 0.07, z0 - over, z1 + over, True, 'pine', (0, 0, -side * slope))
	for z, way in ((z0, -1), (z1, 1)):
		corners: list = [(x0, low, z), (x1, low, z), (middle, high, z)]
		for facing in (way, -way):
			tri: list = corners if facing > 0 else [corners[1], corners[0], corners[2]]
			at: float = z + 0.02 * facing
			p.face(wall, [(x, y, at) for x, y, _ in tri], (0, 0, facing), [(facing * x / plane, y / plane) for x, y, _ in tri])


def window(p: Place, axis: str, at: float, a0: float, a1: float, y0: float, y1: float, glass: bool = True) -> None:
	"""A frame, a cross and panes in a hole of a wall."""
	frame: str = 'textures/trim.rmat'

	def put(material: str, b0: float, b1: float, low: float, high: float, thick: float) -> None:
		if axis == 'x':
			p.box('window', material, b0, b1, low, high, at - thick, at + thick, False)
		else:
			p.box('window', material, at - thick, at + thick, low, high, b0, b1, False)
	middle: float = (a0 + a1) / 2
	for b0, b1, low, high in ((a0 - 0.08, a0 + 0.04, y0 - 0.08, y1 + 0.08), (a1 - 0.04, a1 + 0.08, y0 - 0.08, y1 + 0.08), (a0, a1, y0 - 0.08, y0 + 0.04), (a0, a1, y1 - 0.04, y1 + 0.08),
	                          (middle - 0.02, middle + 0.02, y0, y1), (a0, a1, (y0 + y1) / 2 - 0.02, (y0 + y1) / 2 + 0.02)):
		put(frame, b0, b1, low, high, 0.13)
	if glass:
		put('textures/glass-dirty.rmat', a0 + 0.04, a1 - 0.04, y0 + 0.04, y1 - 0.04, 0.006)


def farm() -> None:
	p: Place = Place('farm', 'the farmhouse, its barn, the fence and the hut over the bunker')
	siding: str = 'textures/siding.texture.yaml'
	plaster: str = 'textures/plaster.texture.yaml'
	paper: str = 'textures/wallpaper.texture.yaml'
	boards: str = 'textures/floorboards.texture.yaml'
	planks: str = 'textures/planks.texture.yaml'
	# ------------------------------------------------------------------ house: x 14 .. 24, z -6 .. 6, its front to -x
	x0, x1, z0, z1 = 14.0, 24.0, -6.0, 6.0
	floor: float = 0.45
	up: float = 3.25          # upper floor
	top: float = 5.95
	tall: float = up - floor
	p.box('foundation', 'textures/block.texture.yaml', x0 + 0.05, x1 - 0.05, -0.5, floor - 0.06, z0 + 0.05, z1 - 0.05, True, 'concrete')
	p.box('floor', boards, x0 + 0.1, x1 - 0.1, floor - 0.06, floor, z0 + 0.1, z1 - 0.1, True, 'pine')
	for inner, material, off in ((False, siding, 0.0), (True, paper, 0.16)):
		thick: float = 0.16 if not inner else 0.03
		solid_made: str = 'pine 20 mm' if not inner else 'plaster 12 mm'
		a: float = off
		# front and back, with the doors; windows above and below
		p.wall_z('front', material, z0 + a, z1 - a, x0 + a + thick / 2, thick, tall, [(-4.6, -3.2, 0.85, 2.15), (-0.5, 0.5, 0.0, 2.1), (3.0, 4.6, 0.85, 2.15)], solid_made, floor)
		p.wall_z('front', material, z0 + a, z1 - a, x0 + a + thick / 2, thick, top - up, [(-4.4, -3.2, 0.8, 2.0), (-0.45, 0.45, 0.9, 1.9), (3.0, 4.4, 0.8, 2.0)], solid_made, up)
		p.wall_z('back', material, z0 + a, z1 - a, x1 - a - thick / 2, thick, tall, [(-4.2, -2.8, 0.95, 2.05), (0.15, 1.1, 0.0, 2.1), (3.2, 4.6, 0.85, 2.15)], solid_made, floor)
		p.wall_z('back', material, z0 + a, z1 - a, x1 - a - thick / 2, thick, top - up, [(3.0, 4.2, 0.8, 2.0)], solid_made, up)
		for z, way in ((z0, 1), (z1, -1)):
			p.wall_x('side', material, x0 + a, x1 - a, z + way * (a + thick / 2), thick, tall, [(17.4, 19.0, 0.85, 2.15)], solid_made, floor)
			p.wall_x('side', material, x0 + a, x1 - a, z + way * (a + thick / 2), thick, top - up, [(18.0, 19.2, 0.8, 2.0)], solid_made, up)
	gable(p, siding, 'textures/shingles.texture.yaml', x0, x1, z0, z1, top, 9.0)
	p.box('ceiling-up', plaster, x0 + 0.1, x1 - 0.1, top - 0.03, top + 0.03, z0 + 0.1, z1 - 0.1, True, 'plaster 12 mm')
	for a0, a1, y0, y1 in ((-4.6, -3.2, 0.85, 2.15), (3.0, 4.6, 0.85, 2.15)):
		window(p, 'z', x0 + 0.11, a0, a1, floor + y0, floor + y1)
	for a0, a1, y0, y1 in ((-4.4, -3.2, 0.8, 2.0), (-0.45, 0.45, 0.9, 1.9), (3.0, 4.4, 0.8, 2.0)):
		window(p, 'z', x0 + 0.11, a0, a1, up + y0, up + y1)
	window(p, 'z', x1 - 0.11, -4.2, -2.8, floor + 0.95, floor + 2.05)
	window(p, 'z', x1 - 0.11, 3.2, 4.6, floor + 0.85, floor + 2.15)
	window(p, 'z', x1 - 0.11, 3.0, 4.2, up + 0.8, up + 2.0)
	for z in (z0 + 0.11, z1 - 0.11):
		window(p, 'x', z, 17.4, 19.0, floor + 0.85, floor + 2.15)
		window(p, 'x', z, 18.0, 19.2, up + 0.8, up + 2.0)
	# the upper floor leaves room for the stairs: x 16.4 .. 20.9, z -1.25 .. -0.15
	for ax0, ax1, az0, az1 in ((x0 + 0.1, 16.4, z0 + 0.1, z1 - 0.1), (20.9, x1 - 0.1, z0 + 0.1, z1 - 0.1), (16.4, 20.9, z0 + 0.1, -1.25), (16.4, 20.9, -0.15, z1 - 0.1)):
		p.box('upper-floor', boards, ax0, ax1, up - 0.05, up, az0, az1, True, 'pine')
		p.box('lower-ceiling', plaster, ax0, ax1, up - 0.20, up - 0.05, az0, az1, True, 'plaster 12 mm')
	steps: int = 15
	for i in range(steps):
		y: float = floor + (up - floor) * (i + 1) / steps
		sx: float = 16.4 + 4.5 * i / steps
		p.box('stair', planks, sx, sx + 4.5 / steps + 0.03, y - 0.045, y, -1.22, -0.18, True, 'pine')
		p.box('riser', 'textures/trim.rmat', sx + 0.005, sx + 0.025, y - (up - floor) / steps, y - 0.04, -1.22, -0.18, False)
	# walls of the hall; the living room is open to it, the kitchen behind
	p.wall_x('hall-kitchen', paper, x0 + 0.19, x1 - 0.19, -1.31, 0.10, tall - 0.2, [(21.2, 22.3, 0.0, 2.08)], 'plaster 25 mm', floor)
	p.wall_x('hall-living', paper, x0 + 0.19, x1 - 0.19, 1.35, 0.10, tall - 0.2, [(15.4, 17.4, 0.0, 2.15)], 'plaster 25 mm', floor)
	p.wall_x('upper-hall', paper, x0 + 0.2, x1 - 0.2, 1.35, 0.10, top - up, [(21.4, 22.3, 0.0, 2.05)], 'plaster 25 mm', up)
	p.wall_x('upper-hall', paper, x0 + 0.2, x1 - 0.2, -1.31, 0.10, top - up, [(21.4, 22.3, 0.0, 2.05)], 'plaster 25 mm', up)
	p.box('rail', 'textures/trim.rmat', 16.4, 20.9, up + 0.92, up + 0.98, -0.13, -0.07, True)
	for i in range(16):
		p.box('baluster', 'textures/trim.rmat', 16.45 + i * 0.29, 16.49 + i * 0.29, up, up + 0.92, -0.12, -0.08, False)
	# trim at the outside, and a porch along the front
	for z in (z0, z1):
		for x in (x0, x1):
			p.box('corner', 'textures/trim.rmat', x - 0.07, x + 0.07, floor - 0.1, top, z - 0.07, z + 0.07, False)
	p.box('porch', planks, 11.6, 14.0, floor - 0.10, floor - 0.03, -4.0, 4.0, True, 'pine')
	p.box('porch-skirt', planks, 11.62, 11.66, -0.2, floor - 0.10, -4.0, 4.0, True, 'pine')
	p.box('porch-step', planks, 11.05, 11.6, -0.2, 0.20, -1.2, 1.2, True, 'pine')
	for z in (-3.9, -1.3, 1.3, 3.9):
		p.box('porch-post', 'textures/trim.rmat', 11.68, 11.80, floor - 0.05, 2.95, z - 0.06, z + 0.06, True, 'pine')
	p.box('porch-roof', 'textures/shingles.texture.yaml', 11.3, 14.15, 3.05, 3.15, -4.3, 4.3, True, 'pine', (0, 0, 0.12))
	p.box('back-step', planks, 24.0, 24.7, -0.2, 0.24, -0.1, 1.35, True, 'pine')
	# ------------------------------------------------------------------ what is in it
	house: str = 'house-fire'
	cloth: str = 'textures/sheet.rmat'
	p.mesh('sofa', f'{house}/sofa.mesh.yaml', 'textures/sofa.rmat', (17.9, floor, 5.1), 3.1416, 1.0, (1.9, 0.8, 0.8))
	p.mesh('low-table', f'{house}/table.mesh.yaml', planks, (18.0, floor, 3.5), 0.0, 1.0, (1.2, 0.5, 0.7))
	p.mesh('book-shelf', f'{house}/shelf.mesh.yaml', planks, (22.9, floor, 5.45), 3.1416, 1.0, (1.0, 1.8, 0.35))
	for x, z, yaw in ((20.9, 4.9, 0.4), (22.1, 2.6, 1.9)):
		p.mesh('dress-form', 'props/dress-form.mesh.yaml', cloth, (x, floor, z), yaw, 1.0, (0.45, 1.6, 0.45))
	p.mesh('dress-form', 'props/dress-form.mesh.yaml', cloth, (22.6, up, -3.9), 0.7, 1.0, (0.45, 1.6, 0.45))
	# kitchen along the back wall and the side
	p.box('kitchen', 'textures/enamel.rmat', 23.2, 23.78, floor, floor + 0.86, -5.7, -2.0, True, 'particle-board 19 mm')
	p.box('kitchen-top', 'textures/counter.rmat', 23.14, 23.78, floor + 0.86, floor + 0.90, -5.72, -1.98, False)
	p.box('kitchen', 'textures/enamel.rmat', 19.4, 23.2, floor, floor + 0.86, -5.78, -5.2, True, 'particle-board 19 mm')
	p.box('kitchen-top', 'textures/counter.rmat', 19.4, 23.2, floor + 0.86, floor + 0.90, -5.78, -5.14, False)
	p.box('wall-cupboard', 'textures/enamel.rmat', 19.5, 22.4, floor + 1.45, floor + 2.15, -5.78, -5.42, False)
	p.box('fridge', 'textures/enamel.rmat', 18.5, 19.2, floor, floor + 1.75, -5.78, -5.1, True, 'mild-steel 1 mm')
	p.mesh('kitchen-table', f'{house}/table.mesh.yaml', planks, (18.0, floor, -3.4), 1.57, 1.0, (0.7, 0.75, 1.2))
	# upstairs: a bed, a chest at the window
	p.mesh('bed', f'{house}/bed.mesh.yaml', 'textures/sofa.rmat', (18.4, up, 4.3), 1.57, 1.0, (1.4, 0.5, 2.0))
	p.box('chest', planks, 15.0, 15.5, up, up + 0.55, 4.7, 5.6, True, 'pine')
	p.box('wardrobe', planks, 20.3, 21.9, up, up + 1.95, 5.2, 5.8, True, 'pine')
	litter(p, 14.6, 21.0, 1.7, 5.0, 9, 21, floor)
	litter(p, 18.0, 22.5, -4.8, -1.7, 8, 22, floor)
	# ------------------------------------------------------------------ the keypad of the alarm, inside beside the door, and its siren
	p.box('siren', 'textures/enamel.rmat', 14.24, 14.30, floor + 2.25, floor + 2.37, 0.62, 0.82, False)
	# ------------------------------------------------------------------ barn: x -12 .. 2, z -30 .. -18
	bx0, bx1, bz0, bz1 = -12.0, 2.0, -30.0, -18.0
	red: str = 'textures/barn.texture.yaml'
	p.box('barn-floor', 'textures/earth.texture.yaml', bx0, bx1, -0.4, 0.06, bz0, bz1, True, 'soil')
	p.wall_x('barn-wall', red, bx0, bx1, bz1, 0.10, 4.6, [(-6.8, -3.2, 0.0, 3.5)], 'pine 25 mm')
	p.wall_x('barn-wall', red, bx0, bx1, bz0, 0.10, 4.6, [], 'pine 25 mm')
	p.wall_z('barn-wall', red, bz0, bz1, bx0, 0.10, 4.6, [(-25.0, -24.0, 1.4, 2.4)], 'pine 25 mm')
	p.wall_z('barn-wall', red, bz0, bz1, bx1, 0.10, 4.6, [(-21.0, -19.9, 0.0, 2.1)], 'pine 25 mm')
	gable(p, red, 'textures/corrugated.texture.yaml', bx0, bx1, bz0, bz1, 4.6, 8.0, 0.5)
	for side, x in ((-1, -6.9), (1, -3.1)):
		p.box('barn-door', red, x - (1.75 if side < 0 else 0.0), x + (1.75 if side > 0 else 0.0), 0.08, 3.5, bz1 + 0.10, bz1 + 0.17, True, 'pine 25 mm')
		for y0, y1 in ((0.15, 0.32), (3.25, 3.42)):
			p.box('barn-door-rail', 'textures/trim.rmat', x - (1.75 if side < 0 else 0.0), x + (1.75 if side > 0 else 0.0), y0, y1, bz1 + 0.17, bz1 + 0.20, False)
	for x in (-9.2, -0.8):
		for z in (-27, -21):
			p.box('barn-post', planks, x - 0.1, x + 0.1, 0, 4.7, z - 0.1, z + 0.1, True, 'pine')
	for x, y, z, yaw in ((-10.6, 0.62, -28.6, 0.1), (-9.2, 0.62, -28.5, -0.1), (-10.0, 1.66, -28.55, 0.05), (-10.7, 0.62, -26.8, 1.5)):
		p.pole('bale', 'textures/straw.texture.yaml', x, z, y - 0.62, y + 0.62, 0.62, True, (1.5708, yaw, 0))
	p.box('bench', planks, -2.4, 1.5, 0.86, 0.94, -29.8, -29.0, True, 'pine')
	for x in (-2.3, 1.35):
		p.box('bench-leg', planks, x, x + 0.1, 0.06, 0.86, -29.7, -29.1, True, 'pine')
	p.box('tool-chest', 'textures/enamel-red.rmat', -0.4, 0.3, 0.94, 1.22, -29.7, -29.3, False)
	for x, z in ((1.3, -26.9), (1.35, -26.2)):
		p.pole('drum', 'textures/rust.texture.yaml', x, z, 0.06, 0.94, 0.29)
	# ------------------------------------------------------------------ the fence from the house to the hut: what one bends low behind
	n: int = 15
	for i in range(n + 1):
		x: float = 26.5 + 36.0 * i / n
		p.box('fence-post', planks, x - 0.06, x + 0.06, -0.3, 1.25, 4.94, 5.06, True, 'pine')
	for y0, y1 in ((0.12, 0.34), (0.42, 0.64), (0.72, 0.94), (1.0, 1.18)):
		p.box('fence-rail', planks, 26.5, 62.5, y0, y1, 5.06, 5.09, True, 'pine')
	# ------------------------------------------------------------------ the hut: an arch of iron, half under earth
	hx0, hx1, hz = 64.0, 71.0, 0.0
	iron: str = 'textures/corrugated.texture.yaml'
	radius: float = 2.15
	arcs: int = 14
	for i in range(arcs):
		a0: float = math.pi * i / arcs
		a1: float = math.pi * (i + 1) / arcs
		m: float = (a0 + a1) / 2
		wide: float = 2 * radius * math.sin((a1 - a0) / 2) + 0.03
		p.box('arch', iron, hx0, hx1, radius * math.sin(m) - wide / 2 + 0.25, radius * math.sin(m) + wide / 2 + 0.25,
		      hz + radius * math.cos(m) - 0.03, hz + radius * math.cos(m) + 0.03, True, 'mild-steel 2 mm', (-(m), 0, 0))
	# its front of concrete, with the frame of the door
	for z_a, z_b, high in ((-2.35, -0.62, 2.2), (0.62, 2.35, 2.2), (-2.35, 2.35, 2.85)):
		low: float = -0.3 if high < 2.5 else 2.2
		p.box('hut-front', 'textures/concrete.texture.yaml', hx0 - 0.28, hx0 + 0.05, low, high, hz + z_a, hz + z_b, True, 'concrete')
	p.box('hut-floor', 'textures/concrete.texture.yaml', hx0 - 0.9, hx1, -0.4, 0.06, hz - 2.1, hz + 2.1, True, 'concrete')
	p.box('hut-back', iron, hx1 - 0.05, hx1, 0.0, 2.3, hz - 1.9, hz + 1.9, True, 'mild-steel 2 mm')
	p.box('door-frame', 'textures/rust.texture.yaml', hx0 - 0.30, hx0 - 0.02, 0.06, 2.2, hz - 0.66, hz - 0.56, True)
	p.box('door-frame', 'textures/rust.texture.yaml', hx0 - 0.30, hx0 - 0.02, 0.06, 2.2, hz + 0.56, hz + 0.66, True)
	p.box('door-frame', 'textures/rust.texture.yaml', hx0 - 0.30, hx0 - 0.02, 2.12, 2.24, hz - 0.66, hz + 0.66, True)
	p.box('door-sign', 'signs/keep-out.rmat', hx0 - 0.30, hx0 - 0.285, 2.32, 2.72, hz - 0.5, hz + 0.5, False)
	p.write()
	for name, about in (('pad-alarm', 'the keypad of the alarm in the house'), ('pad-bunker', 'the keypad at the hut, in a box of steel')):
		keypad(name, about)


def keypad(name: str, about: str) -> None:
	"""Twelve keys, a row of dots for what was typed, and two lamps.  It looks along +x; its
	middle is at 0.  Keys are 24 mm apart: src/lcy-keypad.h counts on that."""
	p: Place = Place(name, about)
	p.box('case', 'textures/enamel.rmat' if name == 'pad-alarm' else 'textures/steel-worn.rmat', -0.018, 0.0, -0.085, 0.085, -0.055, 0.055, False)
	p.box('face', 'signs/keypad.rmat', 0.0, 0.004, -0.068, 0.028, -0.036, 0.036, False)
	for i in range(4):
		z = 0.021 - 0.014 * i
		p.head(f'dot{i + 1}', (0.0035, 0.0575, z))
		p.lines.append('        visible: false\n        visual: {kind: primitive, primitive: cube, material: textures/lit-amber.rmat, params: {size_x: 0.002, size_y: 0.008, size_z: 0.008}}')
	for lamp, color, z in (('red', 'lit-red', -0.033), ('green', 'lit-green', -0.041)):
		p.head(lamp, (0.0035, 0.0575, z))
		p.lines.append(f'        visible: {"true" if lamp == "red" else "false"}\n        visual: {{kind: primitive, primitive: cube, material: textures/{color}.rmat, params: {{size_x: 0.003, size_y: 0.006, size_z: 0.006}}}}')
	p.write()


def bunker() -> None:
	p: Place = Place('bunker', 'under the hut: a stair down, a steel door, and a room somebody meant to live in')
	raw: str = 'textures/concrete-raw.texture.yaml'
	steel: str = 'textures/steel-worn.rmat'
	# the landing under the hut is at y 3.4, x -6.2 .. -5; the stair goes down along +x to the room at 0
	p.box('landing', raw, -7.4, -4.9, 3.1, 3.4, -0.75, 0.75, True, 'concrete')
	steps: int = 19
	for i in range(steps):
		top: float = 3.4 - 3.4 * (i + 1) / steps
		x: float = -4.9 + 4.9 * i / steps
		p.box('step', raw, x, x + 4.9 / steps + 0.01, top - 0.35, top, -0.75, 0.75, True, 'concrete')
	for z0, z1 in ((-0.95, -0.75), (0.75, 0.95)):
		p.box('shaft', raw, -7.4, 0.0, -0.3, 6.0, z0, z1, True, 'concrete-block')
	p.box('shaft-end', raw, -7.6, -7.4, 3.0, 6.0, -0.95, 0.95, True, 'concrete-block')
	p.box('shaft-roof', raw, -7.4, -4.4, 5.55, 5.75, -0.95, 0.95, True, 'concrete-block')
	p.box('shaft-roof', raw, -4.72, 0.35, 4.10, 4.30, -0.95, 0.95, True, 'concrete-block', (0, 0, -0.606))
	p.pole('handrail', steel, -2.45, -0.68, -0.53, 5.43, 0.02, False, (0, 0, 0.964))
	p.box('cable', 'textures/rubber-black.rmat', -4.9, 0.0, 4.02, 4.05, 0.72, 0.75, False, '', (0, 0, -0.606))
	# the room: x 0 .. 8, z -2.4 .. 2.4, 2.45 high
	p.box('floor', raw, 0.0, 8.0, -0.3, 0.0, -2.4, 2.4, True, 'concrete')
	p.box('ceiling', raw, 0.0, 8.0, 2.45, 2.7, -2.4, 2.4, True, 'concrete-block')
	p.wall_z('wall', raw, -2.6, 2.6, -0.1, 0.2, 2.45, [(-0.55, 0.55, 0.0, 2.36)], 'concrete-block')
	p.wall_z('wall', raw, -2.6, 2.6, 8.1, 0.2, 2.45, [], 'concrete-block')
	p.wall_x('wall', raw, 0.0, 8.0, -2.5, 0.2, 2.45, [], 'concrete-block')
	p.wall_x('wall', raw, 0.0, 8.0, 2.5, 0.2, 2.45, [], 'concrete-block')
	for z in (-0.60, 0.55):
		p.box('door-frame', 'textures/rust.texture.yaml', -0.22, 0.03, 0, 2.38, z, z + 0.05, False)
	p.box('door-frame', 'textures/rust.texture.yaml', -0.22, 0.03, 2.33, 2.38, -0.6, 0.6, False)
	for x in (2.0, 4.0, 6.0):
		p.box('beam', steel, x - 0.05, x + 0.05, 2.33, 2.45, -2.4, 2.4, False)
	# pipes along the ceiling
	for z, r in ((1.95, 0.05), (2.12, 0.035)):
		p.pole('pipe', 'textures/galvanized.rmat', 4.0, z, 2.22 - 4.0, 2.22 + 4.0, r, False, (0, 0, 1.5708))
	# bunks at the left
	for x0 in (1.0, 3.3):
		for x in (x0, x0 + 1.95):
			for z in (-2.35, -1.5):
				p.box('bunk-post', steel, x, x + 0.05, 0, 1.75, z, z + 0.05, True)
		for y in (0.42, 1.28):
			p.box('bunk', steel, x0, x0 + 2.0, y - 0.05, y, -2.35, -1.45, True)
			p.box('mattress', 'textures/sofa.rmat', x0 + 0.04, x0 + 1.96, y, y + 0.13, -2.32, -1.49, False)
			p.box('pillow', 'textures/sheet.rmat', x0 + 0.08, x0 + 0.46, y + 0.13, y + 0.21, -2.20, -1.62, False)
	# shelves with what was put by, at the right
	dice: random.Random = random.Random(5)
	goods: list = ['textures/goods-red.rmat', 'textures/goods-blue.rmat', 'textures/goods-white.rmat', 'textures/goods-yellow.rmat', 'textures/goods-green.rmat', 'textures/carton.rmat']
	for x0 in (0.7, 2.5, 4.3):
		for x in (x0, x0 + 1.65):
			p.box('rack-post', steel, x, x + 0.04, 0, 2.0, 1.85, 1.89, False)
		p.box('rack-solid', steel, x0, x0 + 1.69, 0.0, 0.03, 1.85, 2.38, True)
		for y in (0.12, 0.62, 1.12, 1.62):
			p.box('rack', steel, x0, x0 + 1.69, y - 0.02, y, 1.85, 2.38, False)
			at: float = x0 + 0.08
			while at < x0 + 1.45:
				wide: float = dice.choice((0.08, 0.08, 0.11, 0.24))
				for depth in (1.92, 2.08, 2.22):
					if dice.random() < 0.86:
						tall: float = 0.12 if wide < 0.1 else 0.22 if wide < 0.2 else 0.28
						if wide < 0.1:
							p.pole('tin', dice.choice(goods[:5]), at + wide / 2, depth, y, y + tall, wide / 2, False)
						elif depth < 2.0 or wide < 0.2:
							p.box('packet', goods[5] if wide > 0.2 else dice.choice(goods[:5]), at, at + wide, y, y + tall, depth - 0.05, depth + (0.28 if wide > 0.2 else 0.05), False)
				at += wide + dice.uniform(0.015, 0.05)
	for x, z in ((6.5, 2.05), (7.1, 2.05), (7.65, 1.95)):
		p.pole('water-drum', 'textures/goods-blue.rmat', x, z, 0, 0.9, 0.28)
	# a table with a radio at the far wall
	p.box('table', 'textures/planks.texture.yaml', 7.1, 7.9, 0.70, 0.75, -1.3, 0.9, True, 'pine')
	for z in (-1.22, 0.78):
		p.box('table-leg', steel, 7.15, 7.2, 0, 0.70, z, z + 0.05, False)
	p.box('radio', 'textures/enamel-green.rmat', 7.45, 7.82, 0.75, 1.03, -0.95, -0.35, False)
	p.box('radio-dial', 'textures/lit-amber.rmat', 7.44, 7.452, 0.92, 0.97, -0.85, -0.60, False)
	p.box('map', 'textures/paper.rmat', 7.98, 7.99, 1.15, 1.95, -0.9, 0.5, False)
	for x, z, yaw in ((6.5, -0.7, 0.3), (6.45, 0.35, -0.4)):
		p.box('stool', 'textures/planks.texture.yaml', x - 0.17, x + 0.17, 0.42, 0.46, z - 0.17, z + 0.17, True, 'pine', (0, yaw, 0))
		p.pole('stool-foot', steel, x, z, 0, 0.42, 0.03, False)
	# lamps: wire cages with a bulb
	for x, y, z in ((2.9, 2.28, 0.0), (6.3, 2.28, 0.0)):
		p.pole('lamp', 'textures/lit-warm.rmat', x, z, y - 0.05, y + 0.04, 0.045, False)
		p.pole('lamp-plate', steel, x, z, y + 0.04, y + 0.06, 0.10, False)
	p.write()


def bridge() -> None:
	p: Place = Place('bridge', 'a bridge of timber over a creek; some of its planks are gone')
	planks: str = 'textures/planks.texture.yaml'
	# along x from -9 to 9, its deck at y 0; the creek goes along z
	for z in (-1.35, -0.45, 0.45, 1.35):
		p.box('beam', planks, -9.2, 9.2, -0.52, -0.10, z - 0.13, z + 0.13, True, 'pine')
	for x in (-5.0, 0.0, 5.0):
		for z in (-1.5, 1.5):
			p.pole('pile', planks, x, z, -3.6, -0.5, 0.15)
		p.box('cross', planks, x - 0.12, x + 0.12, -0.75, -0.50, -1.8, 1.8, True, 'pine')
	dice: random.Random = random.Random(12)
	gone: set = {7, 21, 22, 34, 47, 48, 63, 76}
	for i in range(84):
		x0: float = -9.1 + i * 0.217
		if i in gone:
			continue
		loose: float = dice.uniform(-0.012, 0.012)
		p.box('deck', planks, x0, x0 + 0.20, -0.10, -0.03 + loose, -1.85 + dice.uniform(-0.1, 0.1), 1.85 + dice.uniform(-0.1, 0.1), True, 'pine', (0, dice.uniform(-0.02, 0.02), 0))
	for z in (-1.1, 1.1):
		# the tracks wheels go on, and one of them is broken
		p.box('track', planks, -9.1, 1.6 if z > 0 else 9.1, -0.03, 0.02, z - 0.34, z + 0.34, True, 'pine')
		if z > 0:
			p.box('track', planks, 3.0, 9.1, -0.03, 0.02, z - 0.34, z + 0.34, True, 'pine')
		for i in range(7):
			x: float = -9.0 + i * 3.0
			p.box('rail-post', planks, x - 0.06, x + 0.06, -0.5, 0.95, z * 1.72 - 0.06, z * 1.72 + 0.06, True, 'pine')
		p.box('rail', planks, -9.0, 9.0 if z < 0 else 0.1, 0.80, 0.92, z * 1.72 - 0.10, z * 1.72 - 0.06, True, 'pine')
	p.box('rail-broken', planks, 3.0, 9.0, 0.80, 0.92, 1.79, 1.83, True, 'pine')
	p.box('rail-hangs', planks, 0.2, 2.6, 0.25, 0.37, 1.79, 1.83, False, '', (0, 0, -0.42))
	p.write()


def tube(p: Place, material: str, rings: list, inside: bool = False, skip=None, n: int = 28) -> None:
	"""A skin over rings (x, y, z, radius), which go along x.  @skip says which panes of it are missing."""
	plane: float = plane_size(material) or 1.0
	p.count += 1
	for k in range(len(rings) - 1):
		for i in range(n):
			if skip is not None and skip(k, i):
				continue
			a0: float = 2 * math.pi * i / n
			a1: float = 2 * math.pi * (i + 1) / n
			corners: list = []
			spread: list = []
			for ring, a in ((rings[k], a0), (rings[k + 1], a0), (rings[k + 1], a1), (rings[k], a1)):
				x, y, z, r = ring
				corners.append((x, y + r * math.cos(a), z + r * math.sin(a)))
				spread.append((x / plane, a * 1.9 / plane))
			m: float = (a0 + a1) / 2
			normal: tuple = (0.0, math.cos(m), math.sin(m))
			if not inside:
				corners.reverse()
				spread.reverse()
			else:
				normal = (0.0, -math.cos(m), -math.sin(m))
			p.face(material, corners, normal, spread)


def airliner() -> None:
	p: Place = Place('airliner', 'an airliner that came down years ago, in two pieces')
	skin: str = 'textures/airliner.texture.yaml'
	inner: str = 'textures/plaster.texture.yaml'
	dice: random.Random = random.Random(4)
	r: float = 1.95
	# the front lies on its belly along x; where it broke, panes are torn away
	front: list = [(-15.6, 1.05, 0, 0.12), (-15.2, 1.15, 0, 0.62), (-14.4, 1.35, 0, 1.12), (-13.0, 1.55, 0, 1.62), (-11.2, 1.68, 0, 1.88)] + [(-10.0 + i * 1.25, 1.70, 0, r) for i in range(9)]
	torn: set = {(k, i) for k in (11, 12) for i in range(28) if dice.random() < (0.28 if k == 11 else 0.66)}
	# a cabin door that is gone, on the side of the track
	door = lambda k, i: k == 4 and i in (5, 6, 7, 8)
	tube(p, skin, front, False, lambda k, i: (k, i) in torn or door(k, i))
	tube(p, inner, [(x, y, z, max(q - 0.06, 0.05)) for x, y, z, q in front[4:]], True, lambda k, i: (k + 4, i) in torn or door(k + 4, i))
	for side in (-1, 1):
		for i in range(11):
			x: float = -9.6 + i * 0.86
			if (x + 0.2) > -0.3 and dice.random() < 0.5:
				continue
			p.box('window', 'textures/display-dead.rmat', x, x + 0.24, 2.02, 2.38, side * (r - 0.045) - 0.012, side * (r - 0.045) + 0.012, False, '', (-side * 0.23, 0, 0))
		p.box('stripe', 'textures/fascia-stripe.rmat', -11.0, 0.0, 1.52, 1.78, side * (r + 0.004) - 0.01, side * (r + 0.004) + 0.01, False)
	for y, z, w in ((2.28, 0.34, 0.5), (2.28, -0.34, 0.5), (2.12, 0.86, 0.42), (2.12, -0.86, 0.42)):
		p.box('cockpit', 'textures/display-dead.rmat', -14.05, -13.5, y - 0.20, y + 0.20, z - w / 2, z + w / 2, False, '', (0.0, 0.55 if z > 0.5 else -0.55 if z < -0.5 else 0.0, 0.62))
	p.box('cabin-floor', 'textures/steel-worn.rmat', -11.0, -0.6, 1.02, 1.08, -1.72, 1.72, True, 'aluminium 4 mm')
	for i in range(8):
		for z in (-1.25, -0.72, 0.72, 1.25):
			if dice.random() < 0.22:
				continue
			x = -9.6 + i * 0.95
			lean: float = dice.uniform(-0.1, 0.25)
			p.box('seat', 'textures/sofa.rmat', x, x + 0.45, 1.42, 1.54, z - 0.22, z + 0.22, False, '', (0, 0, lean * 0.3))
			p.box('seat-back', 'textures/sofa.rmat', x + 0.42, x + 0.52, 1.48, 2.15, z - 0.22, z + 0.22, False, '', (0, 0, -0.12 - lean))
	# ribs where the skin is gone
	for k in range(5):
		x = -1.2 + k * 0.62
		for i in range(18):
			a: float = math.pi * (0.55 + 1.5 * i / 18)
			if k > 1 and dice.random() < 0.25 * k:
				continue
			b: float = a + math.pi * 1.5 / 18
			m: float = (a + b) / 2
			p.box('rib', 'textures/steel-worn.rmat', x - 0.03, x + 0.03, 1.70 + (r - 0.05) * math.cos(m) - 0.17, 1.70 + (r - 0.05) * math.cos(m) + 0.17,
			      (r - 0.05) * math.sin(m) - 0.03, (r - 0.05) * math.sin(m) + 0.03, False, '', (m + math.pi / 2, 0, 0))
	# the tail lies apart, turned on its side a little
	back: list = [(5.5 + i * 1.25, 1.75 + 0.05 * i, 1.4 + 0.25 * i, r) for i in range(4)] + [(10.8, 2.05, 2.4, 1.72), (12.6, 2.35, 2.75, 1.28), (14.4, 2.65, 3.1, 0.78), (15.6, 2.85, 3.35, 0.34), (16.0, 2.9, 3.42, 0.06)]
	torn_back: set = {(k, i) for k in (0, 1) for i in range(28) if dice.random() < (0.62 if k == 0 else 0.22)}
	tube(p, skin, back, False, lambda k, i: (k, i) in torn_back)
	tube(p, inner, [(x, y, z, max(q - 0.06, 0.05)) for x, y, z, q in back[:6]], True, lambda k, i: (k, i) in torn_back)
	for i in range(7):
		t: float = i / 6
		p.box('fin', 'textures/fascia-stripe.rmat' if i > 2 else 'textures/airliner.texture.yaml', 12.0 + 2.2 * t, 15.0 + 1.3 * t, 3.2 + 0.72 * i, 3.94 + 0.72 * i, 2.95 + 0.09 * i - 0.10 * (1 - 0.6 * t), 2.95 + 0.09 * i + 0.10 * (1 - 0.6 * t), True, 'aluminium 3 mm', (0.12, 0.2, 0))
	for side in (-1, 1):
		p.box('tailplane', skin, 13.6, 15.2, 2.9, 3.02, 3.1 + min(0, side * 3.4), 3.1 + max(0, side * 3.4), True, 'aluminium 3 mm', (side * -0.08 + 0.12, 0.2, 0))
	# one wing is still on, the other lies behind it in the trees, with its engine
	for i in range(9):
		t = i / 8
		p.box('wing', skin, -6.4 + 3.0 * t, -2.2 + 1.5 * t, 0.72 + 0.12 * i, 1.02 + 0.12 * i - 0.14 * t, -1.9 - 1.25 * (i + 1), -1.9 - 1.25 * i, True, 'aluminium 4 mm', (0.10, 0, 0))
	tube(p, 'textures/airliner.texture.yaml', [(-8.3, 0.35, -5.6, 0.72), (-7.9, 0.35, -5.6, 0.82), (-6.6, 0.38, -5.6, 0.84), (-5.2, 0.42, -5.6, 0.62)], False, None, 20)
	tube(p, 'textures/rust.texture.yaml', [(-8.28, 0.35, -5.6, 0.68), (-7.5, 0.35, -5.6, 0.66), (-7.4, 0.35, -5.6, 0.05)], True, None, 20)
	# what has a body: boxes do for a car and a bullet
	p.solid('{kind: box, half_extents: [7.2, 1.7, 1.75], offset: [-7.6, 1.7, 0]}', 'aluminium 2 mm')
	p.solid('{kind: box, half_extents: [4.6, 1.6, 1.6], offset: [10.0, 1.9, 2.2], rotation: [0, 11, 0]}', 'aluminium 2 mm')
	# and all that lies about
	for _ in range(34):
		x = dice.uniform(-16, 18)
		z = dice.uniform(-6, 5.5)
		if abs(z) < 2.2 and x < 1:
			continue
		size: float = dice.uniform(0.25, 1.1)
		p.box('scrap', dice.choice((skin, skin, 'textures/steel-worn.rmat', 'textures/sofa.rmat')), x, x + size, 0.02, 0.06, z, z + size * dice.uniform(0.4, 0.9), False, '', (dice.uniform(-0.25, 0.25), dice.uniform(0, 3), dice.uniform(-0.25, 0.25)))
	for x, z, tint in ((3.2, -1.5, 'goods-red'), (4.1, 0.9, 'goods-blue'), (2.4, 2.8, 'counter'), (-0.5, 3.4, 'goods-green'), (5.0, -2.6, 'rubber-black')):
		p.box('suitcase', f'textures/{tint}.rmat', x, x + 0.68, 0.0, 0.26, z, z + 0.44, False, '', (0, dice.uniform(0, 3), 0))
	p.write()


PLACES: dict = {'station': station, 'farm': farm, 'bunker': bunker, 'bridge': bridge, 'airliner': airliner}

if __name__ == '__main__':
	if '-h' in sys.argv or '--help' in sys.argv:
		print(__doc__)
		sys.exit(0)
	for wanted in sys.argv[1:] or list(PLACES):
		PLACES[wanted]()
