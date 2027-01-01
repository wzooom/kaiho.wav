/** The pattern that breaks blends up into chunky pixels. */
export const DITHER = `
// The order in which the pixels of a 2 by 2 block light up, 0 to 3.
float blockOrder(vec2 cell) {
  return mod(cell.x * 2.0 + cell.y * 3.0 - 4.0 * cell.x * cell.y + 4.0, 4.0);
}

// A 4 by 4 ordered dither (Bayer matrix), 0 to 1.
float ditherAt(vec2 pixel) {
  vec2 cell = mod(floor(pixel), 4.0);
  float fine = blockOrder(mod(cell, 2.0));
  float coarse = blockOrder(floor(cell / 2.0));
  return (fine * 4.0 + coarse + 0.5) / 16.0;
}
`;

/** Turning an effect on floods the page outwards from the star. Needs DITHER and uFlood. */
export const FLOOD = `
// From js/star/star-motion.js.
const float FULL_FLOOD = 1000.0;

// Whether the flood has reached a point, 0 or 1. The point is in star radii from the star.
float floodAt(vec2 point, vec2 pixel) {
  if (uFlood >= FULL_FLOOD) return 1.0;
  // The edge is ragged by up to half a radius, so start that far back to hide it at 0.
  float distance = length(point);
  float reach = uFlood * 1.1 - 0.52;
  if (abs(distance - reach) > 0.6) return step(distance, reach);
  float wobble = 0.16 * sin(atan(point.y, point.x) * 5.0 + uTime);
  return step(distance + (ditherAt(pixel) - 0.5) * 0.7 + wobble, reach);
}
`;
