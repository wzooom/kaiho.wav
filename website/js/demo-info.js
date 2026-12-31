// Facts about a demo from demos.js. Its on and off clips each hold f, the file; g, the gain that
// matches its loudness to the others; and p, the peaks to draw.

export const loopSeconds = (demo) => (demo.beats * 60) / demo.bpm;

/** The loudness of a clip at a position in its loop from 0 to 1. */
export function loudnessAt(demo, effectHeard, position) {
  const clip = effectHeard || !demo.off ? demo.on : demo.off;
  const index = Math.floor(position * clip.p.length);
  return clip.p[Math.min(clip.p.length - 1, index)];
}

const loudestPeaks = new Map(
  DEMOS.flatMap((plugin) => plugin.demos).map((demo) => [
    demo,
    Math.max(...demo.on.p, ...(demo.off?.p ?? [0])),
  ]),
);

export const loudestPeak = (demo) => loudestPeaks.get(demo);
