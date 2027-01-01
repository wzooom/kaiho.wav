// The chrome pieces, one for each plugin, as distance functions: how far a point is from the
// surface. Each fits in a ball of about radius 1. They need uTime, in seconds, and uKick, 0 to 1.

/** The numbers match shapeDistance() below. */
export const SHAPES = {
  star: 0,
  slices: 1,
  rings: 2,
  pads: 3,
  mouth: 4,
  keys: 5,
  choir: 6,
  echo: 7,
  notes: 8,
  thinSlices: 9,
};

/** A plugin that is not listed gets the star. */
const PLUGIN_SHAPES = {
  Dotto: SHAPES.star,
  'Half Speed': SHAPES.slices,
  'Easy Chords': SHAPES.rings,
  'Beat Keys': SHAPES.pads,
  'Vowel Chops': SHAPES.mouth,
  'Sample Keys': SHAPES.keys,
  'Robot Choir': SHAPES.choir,
  Slowed: SHAPES.echo,
  'Note Catcher': SHAPES.notes,
};

export const shapeFor = (pluginName) => PLUGIN_SHAPES[pluginName] ?? SHAPES.star;

/** The installer keeps Half Speed's first shape, because the owner wants it to stay as it is. */
export const installerShapeFor = (pluginName) =>
  pluginName === 'Half Speed' ? SHAPES.thinSlices : shapeFor(pluginName);

export const PIECE_SHAPES = `
// Joins two shapes with a rounded seam.
float smoothUnion(float a, float b, float roundness) {
  float overlap = max(roundness - abs(a - b), 0.0) / roundness;
  return min(a, b) - overlap * overlap * roundness * 0.25;
}

// A cone with round ends, from the origin along a direction.
float roundCone(vec3 point, vec3 direction, float tall, float startRadius, float endRadius) {
  float along = dot(point, direction);
  float across = length(point - direction * along);
  float slope = (startRadius - endRadius) / tall;
  float side = sqrt(1.0 - slope * slope);
  float position = dot(vec2(across, along), vec2(-slope, side));
  if (position < 0.0) return length(vec2(across, along)) - startRadius;
  if (position > side * tall) return length(vec2(across, along - tall)) - endRadius;
  return dot(vec2(across, along), vec2(side, slope)) - startRadius;
}

// The distance to a circle, facing the viewer. Subtract a thickness to make it a ring.
float circleDistance(vec3 point, float radius) {
  return length(vec2(length(point.xy) - radius, point.z));
}

// Long points up, down and to the sides, short ones between them, front and back.
float starDistance(vec3 point) {
  vec3 mirrored = abs(point);
  float roundness = 0.2 + uKick * 0.1;
  float ball = length(point) - 0.2;
  float upright = roundCone(mirrored, vec3(0.0, 1.0, 0.0), 1.06 + uKick * 0.18, 0.17, 0.006);
  float sideways = roundCone(mirrored, vec3(1.0, 0.0, 0.0), 0.98 + uKick * 0.18, 0.17, 0.006);
  float diagonal = roundCone(mirrored, vec3(0.7071, 0.7071, 0.0), 0.56 + uKick * 0.2, 0.12, 0.006);
  float forward = roundCone(mirrored, vec3(0.0, 0.0, 1.0), 0.5, 0.14, 0.01);
  float surface = smoothUnion(ball, upright, roundness);
  surface = smoothUnion(surface, sideways, roundness);
  surface = smoothUnion(surface, diagonal, roundness);
  return smoothUnion(surface, forward, roundness);
}

// A stack of five soft discs that sway from side to side, and run together like thick syrup. Their
// edges are wide curves, because reflections on a tight one look like broken pixels.
float slicesDistance(vec3 point) {
  float surface = 9.0;
  for (int i = 0; i < 5; i++) {
    float level = float(i) - 2.0;
    float sway = sin(level * 1.3 + uTime * 1.3) * 0.13 * (1.0 + uKick);
    vec3 local = point - vec3(sway, level * 0.36 * (1.0 + uKick * 0.08), 0.0);
    float radius = 0.76 - abs(level) * 0.1;
    vec2 edge = vec2(length(local.xz) - radius + 0.13, abs(local.y) - 0.01);
    float disc = length(max(edge, 0.0)) + min(max(edge.x, edge.y), 0.0) - 0.13;
    surface = smoothUnion(surface, disc, 0.24);
  }
  return surface;
}

// The same stack with seven thin, separate discs, as it looks in the installer.
float thinSlicesDistance(vec3 point) {
  float surface = 9.0;
  for (int i = 0; i < 7; i++) {
    float level = float(i) - 3.0;
    float sway = sin(level * 2.1 + uTime * 1.3) * 0.11 * (1.0 + uKick);
    vec3 local = point - vec3(sway, level * 0.225 * (1.0 + uKick * 0.2), 0.0);
    float radius = 0.74 - abs(level) * 0.075;
    vec2 edge = vec2(length(local.xz) - radius + 0.05, abs(local.y) - 0.026);
    float disc = length(max(edge, 0.0)) + min(max(edge.x, edge.y), 0.0) - 0.05;
    surface = min(surface, disc);
  }
  return surface;
}

// A lumpy ring, with a thin one tilted around it and a ball in the middle.
float ringsDistance(vec3 point) {
  float angle = atan(point.y, point.x);
  float lumps = 0.055 * sin(angle * 5.0 + uTime);
  float surface = circleDistance(point, 0.74 + uKick * 0.05) - 0.12 - lumps;
  vec3 tilted = point;
  tilted.yz = mat2(0.5, -0.866, 0.866, 0.5) * tilted.yz;
  surface = smoothUnion(surface, circleDistance(tilted, 0.98) - 0.028, 0.1);
  float ball = length(point) - 0.2 - 0.1 * uKick;
  return smoothUnion(surface, ball, 0.16);
}

// A box with round edges, given by half its size each way.
float boxDistance(vec3 point, vec3 halfSize, float roundness) {
  vec3 outside = abs(point) - halfSize + roundness;
  return length(max(outside, 0.0)) + min(max(outside.x, max(outside.y, outside.z)), 0.0)
    - roundness;
}

// An upright rod with round ends.
float rodDistance(vec3 point, float halfTall, float radius) {
  point.y -= clamp(point.y, -halfTall, halfTall);
  return length(point) - radius;
}

// Nine drum pads, sinking and rising in turn.
float padsDistance(vec3 point) {
  vec2 pad = clamp(floor(point.xy / 0.5 + 0.5), -1.0, 1.0);
  float wave = 0.5 + 0.5 * sin(pad.x * 2.0 - pad.y * 1.4 - uTime * 2.2);
  float tall = 0.13 + 0.16 * wave * (0.6 + uKick);
  // Pads differ in height, so the distance is shortened to be safe.
  return boxDistance(point - vec3(pad * 0.5, 0.0), vec3(0.2, 0.2, tall), 0.07) * 0.85;
}

// An open mouth that opens wider on each chop, with a tongue.
float mouthDistance(vec3 point) {
  float open = 0.78 + 0.14 * sin(uTime * 1.6) + uKick * 0.25;
  vec3 lips = vec3(point.x * 0.86, point.y / open, point.z + 0.32 * point.x * point.x);
  float thick = 0.17 + 0.06 * abs(point.y);
  float surface = (circleDistance(lips, 0.72) - thick) * min(open, 0.85);
  float tongue = length((point - vec3(0.0, -0.42 * open, -0.05)) * vec3(0.8, 1.2, 1.0)) - 0.3;
  return smoothUnion(surface, tongue * 0.65, 0.12);
}

// Five keys of the same length.
float keysDistance(vec3 point) {
  float key = clamp(floor(point.x / 0.36 + 0.5), -2.0, 2.0);
  float lift = 0.15 * sin(key * 1.7 + uTime * 1.5) * (1.0 + uKick);
  return rodDistance(point - vec3(key * 0.36, lift, 0.0), 0.6, 0.135) * 0.9;
}

// Three round heads in a row, each with a slot for its eyes.
float choirDistance(vec3 point) {
  float surface = 9.0;
  for (int i = 0; i < 3; i++) {
    float side = float(i) - 1.0;
    float nod = 0.07 * sin(uTime * 1.8 + side * 1.5) * (1.0 + uKick);
    vec3 local = point - vec3(side * 0.62, nod - abs(side) * 0.12, -abs(side) * 0.3);
    float head = rodDistance(local, 0.2, 0.34);
    float slot = boxDistance(local - vec3(0.0, 0.16, 0.34), vec3(0.24, 0.055, 0.14), 0.04);
    surface = min(surface, max(head, -slot));
  }
  return surface;
}

// Rings that follow each other away, like an echo.
float echoDistance(vec3 point) {
  float surface = length(point - vec3(0.0, 0.0, 0.5)) - 0.2 - uKick * 0.06;
  for (int i = 0; i < 3; i++) {
    float number = float(i) + 1.0;
    float drift = 0.07 * sin(uTime * 1.1 - number);
    vec3 local = point - vec3(drift, 0.0, 0.5 - number * 0.34);
    surface = min(surface, circleDistance(local, number * 0.31) - 0.115 + number * 0.018);
  }
  return surface;
}

// A pair of notes joined by a beam.
float notesDistance(vec3 point) {
  float bounce = 0.05 * sin(uTime * 2.0) * (1.0 + uKick * 2.0);
  vec3 left = point - vec3(-0.56, -0.58 + bounce, 0.0);
  vec3 right = point - vec3(0.38, -0.44 - bounce, 0.0);
  float heads = min(length(left * vec3(0.8, 1.1, 1.0)), length(right * vec3(0.8, 1.1, 1.0))) - 0.25;
  float leftStem = rodDistance(point - vec3(-0.34, 0.0, 0.0), 0.56, 0.065);
  float rightStem = rodDistance(point - vec3(0.6, 0.14, 0.0), 0.56, 0.065);
  vec3 beam = point - vec3(0.13, 0.62, 0.0);
  beam.y -= beam.x * 0.15;
  float top = boxDistance(beam, vec3(0.52, 0.13, 0.08), 0.06);
  float stems = smoothUnion(min(leftStem, rightStem), top, 0.06);
  return smoothUnion(heads * 0.8, stems, 0.08);
}

float shapeDistance(vec3 point, float shape) {
  if (shape < 0.5) return starDistance(point);
  if (shape < 1.5) return slicesDistance(point);
  if (shape < 2.5) return ringsDistance(point);
  if (shape < 3.5) return padsDistance(point);
  if (shape < 4.5) return mouthDistance(point);
  if (shape < 5.5) return keysDistance(point);
  if (shape < 6.5) return choirDistance(point);
  if (shape < 7.5) return echoDistance(point);
  if (shape < 8.5) return notesDistance(point);
  return thinSlicesDistance(point);
}
`;
