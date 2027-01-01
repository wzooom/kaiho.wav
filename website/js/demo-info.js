// Facts about a demo from demos.js. Its on and off clips each hold f, the file; g, the gain that
// matches its loudness to the others; and p, the peaks to draw.
//
// A demo with a depth can be turned up and down. Its on clip has the effect at full depth, and the
// depth is where its preset sets it. The effect only turns the sound down, in proportion to its
// depth, so mixing the two clips gives exactly what the plugin does at any depth in between.
import { mix } from './math.js';

export const loopSeconds = (demo) => (demo.beats * 60) / demo.bpm;

/** The loudness at a position in the loop from 0 to 1, with this much of the effect, 0 to 1. */
export function loudnessAt(demo, amount, position) {
  const { on, off = on } = demo;
  const index = Math.min(on.p.length - 1, Math.floor(position * on.p.length));
  return mix(off.p[index], on.p[index], amount);
}

const loudestPeaks = new Map(
  DEMOS.flatMap((plugin) => plugin.demos).map((demo) => [
    demo,
    Math.max(...demo.on.p, ...(demo.off?.p ?? [0])),
  ]),
);

export const loudestPeak = (demo) => loudestPeaks.get(demo);
