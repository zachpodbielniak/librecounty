#!/usr/bin/env python3
"""make-room.py - puts seconds into a chapter, and moves all that comes after them

Copyright 2027 Zach Podbielniak
SPDX-License-Identifier: AGPL-3.0-or-later

Example: 16 s more after second 52 of the gas station
	tools/make-room.py data/chapters/station.chapter.yaml 52 16
"""
import argparse
import re
from pathlib import Path


def main() -> None:
	parser: argparse.ArgumentParser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
	parser.add_argument('--license', action='version', version='AGPL-3.0-or-later')
	parser.add_argument('chapter', type=Path)
	parser.add_argument('after', type=float, help='what happens at this second or later moves')
	parser.add_argument('seconds', type=float, help='by so much')
	args: argparse.Namespace = parser.parse_args()

	def move(found: re.Match) -> str:
		when: float = float(found.group(2))
		# a number only: places are lists and are left alone
		return found.group(1) + (f'{when + args.seconds:g}' if when >= args.after else found.group(2))

	lines: list[str] = []
	for line in args.chapter.read_text().split('\n'):
		if not line.lstrip().startswith('#'):
			line = re.sub(r'(\b(?:at|from|until|length): )(\d+(?:\.\d+)?)(?=[,}\s]|$)', move, line)
		lines.append(line)
	args.chapter.write_text('\n'.join(lines))


if __name__ == '__main__':
	main()
