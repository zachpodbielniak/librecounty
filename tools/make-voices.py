#!/usr/bin/env python3
"""make-voices.py - what the people of the game say, spoken

Copyright 2027 Zach Podbielniak
SPDX-License-Identifier: AGPL-3.0-or-later

Reads the lines of all chapters and writes data/voices/WHO/WORDS.ogg for each.  Two open
models do it, and neither copies anybody: Kokoro (Apache 2.0) reads a text as one of its
made-up speakers, which gives each of the cast a voice, and Chatterbox (MIT) acts the line in
that voice, as calm or as upset as its `mood` says.  Takes are made until one is good, a few at the most; a third model
(Whisper, MIT) writes down what it hears, and the take that is understood best and has a
natural pace is kept.

  make voices                         what is missing
  tools/make-voices.py --again mara   all of Mara again
  tools/make-voices.py --takes 6

Needs what tools/voices.requirements.txt says (make voices sees to that), and some 5 GB for
models.  The game needs none of it: the spoken lines are part of its data.
"""

import argparse
import re
import sys
from pathlib import Path

ROOT: Path = Path(__file__).resolve().parent.parent
OUT: Path = ROOT / 'data' / 'voices'
RATE: int = 24000

# who sounds like which speaker of Kokoro, and how fast they talk by themselves
CAST: dict[str, tuple[str, float]] = {
	'Mara': ('af_bella', 0.94),
	'Joss': ('am_onyx', 1.00),
	'Survivor': ('am_michael', 0.96),
}
# what the voice is taken from: the same words for all, as people talk who are tired
SAMPLE: str = ('We walked for two days after the bridge went down. I kept thinking somebody would come back for us. '
	'Nobody did. So we stopped waiting, and we learned to be quiet.')
# exaggeration, cfg weight, temperature
MOODS: dict[str, tuple[float, float, float]] = {
	'low': (0.35, 0.50, 0.65),
	'calm': (0.50, 0.50, 0.75),
	'tense': (0.75, 0.40, 0.80),
	'shout': (1.10, 0.35, 0.85),
}


def slug(text: str) -> str:
	"""The name of a line, as src/lcy-chapter.c makes it."""
	return re.sub(r'[^a-z0-9]+', '-', text.lower()).strip('-')[:60].strip('-')


def read_lines() -> list[dict]:
	import yaml
	found: dict[tuple[str, str], dict] = {}
	for path in sorted((ROOT / 'data' / 'chapters').glob('*.chapter.yaml')):
		for line in yaml.safe_load(path.read_text()).get('lines') or []:
			if line.get('who') in CAST:
				found[(line['who'], line['says'])] = line
	return list(found.values())


def words(text: str) -> list[str]:
	return re.findall(r"[a-z']+", text.lower().replace('okay', 'ok'))


def distance(a: list[str], b: list[str]) -> int:
	"""Words that have to change to make one of the other."""
	row: list[int] = list(range(len(b) + 1))
	for i, x in enumerate(a, 1):
		last: int = row[0]
		row[0] = i
		for k, y in enumerate(b, 1):
			last, row[k] = row[k], min(row[k] + 1, row[k - 1] + 1, last + (x != y))
	return row[-1]


def trim(wave, rate: int):
	"""Without the silence before and after."""
	import numpy as np
	size: int = rate // 100
	loud = np.sqrt(np.convolve(wave ** 2, np.ones(size) / size, 'same'))
	over = np.nonzero(loud > 0.02 * loud.max())[0]
	a: int = max(over[0] - rate // 50, 0)
	b: int = min(over[-1] + rate // 12, len(wave))
	part = wave[a:b].copy()
	fade: int = rate // 100
	part[:fade] *= np.linspace(0, 1, fade)
	part[-fade:] *= np.linspace(1, 0, fade)
	return part


def main() -> int:
	parser = argparse.ArgumentParser(description='Speaks the lines of all chapters.', epilog='example: tools/make-voices.py --again mara')
	parser.add_argument('--takes', type=int, default=4, help='how many of each line, at the most (4)')
	parser.add_argument('--again', default='', help='make lines again whose WHO/WORDS contains this')
	parser.add_argument('--license', action='store_true')
	args = parser.parse_args()
	if args.license:
		print('AGPL-3.0-or-later')
		return 0

	todo: list[dict] = []
	for line in read_lines():
		name: str = f"{line['who'].lower()}/{slug(line['says'])}"
		path: Path = OUT / f'{name}.ogg'
		if not path.exists() or (args.again and args.again in name):
			todo.append({**line, 'path': path})
	if not todo:
		print('every line has a voice')
		return 0

	import numpy as np
	import soundfile
	import torch
	import torchaudio
	from chatterbox.tts import ChatterboxTTS
	from faster_whisper import WhisperModel
	from kokoro import KPipeline

	torch.set_num_threads(10)
	speaker = KPipeline(lang_code='a', repo_id='hexgrad/Kokoro-82M')
	samples: dict[str, Path] = {}
	(ROOT / 'build' / 'voices').mkdir(parents=True, exist_ok=True)
	for who in {x['who'] for x in todo}:
		name, speed = CAST[who]
		parts = [np.asarray(x[2]) for x in speaker(SAMPLE, voice=name, speed=speed)]
		samples[who] = ROOT / 'build' / 'voices' / f'{who.lower()}.wav'
		soundfile.write(samples[who], np.concatenate(parts), RATE)
	actor = ChatterboxTTS.from_pretrained(device='cpu')
	ear = WhisperModel('small.en', device='cpu', compute_type='int8', cpu_threads=8)
	for line in todo:
		strong, weight, heat = MOODS[line.get('mood', 'calm')]
		best = None
		text: str = line['says'].lstrip('.')
		for take in range(args.takes):
			torch.manual_seed(1000 * take + len(text))
			wave = actor.generate(text, audio_prompt_path=str(samples[line['who']]), exaggeration=strong, cfg_weight=weight, temperature=heat)
			wave = trim(wave.squeeze(0).numpy(), actor.sr)
			heard = ' '.join(x.text for x in ear.transcribe(torchaudio.functional.resample(torch.from_numpy(wave), actor.sr, 16000).numpy(), language='en')[0])
			wrong: int = distance(words(text), words(heard))
			length: float = len(wave) / actor.sr
			# syllables are about 0.2 s; who drags or rushes is not taken
			pace: float = length / max(0.072 * len(text) + 0.25, 0.1)
			score: float = 3.0 * wrong + 2.0 * abs(np.log(pace))
			if best is None or score < best[0]:
				best = (score, wave, wrong, heard.strip(), length)
			# every word is there and nobody hurries or drags: that will do
			if best[2] == 0 and best[0] < 0.55:
				break
		line['path'].parent.mkdir(parents=True, exist_ok=True)
		wave = best[1] / max(float(np.sqrt(np.mean(best[1] ** 2))), 1e-6) * 0.10
		# what sticks out is bent and not cut
		wave = np.tanh(wave / 0.8) * 0.8
		soundfile.write(line['path'], wave, actor.sr, format='OGG', subtype='VORBIS')
		print(f"{line['path'].relative_to(OUT)}: {best[4]:.2f} s, {best[2]} words wrong, heard: {best[3]}", flush=True)
	return 0


if __name__ == '__main__':
	sys.exit(main())
