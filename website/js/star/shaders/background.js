// The moving gradient behind the star, in chunky dithered pixels. Turning the effect on floods it
// with the bright colours, outwards from the star.
import { COLOR_RAMP } from './color-ramp.js';

export const BACKGROUND_SHADER = `
precision highp float;

uniform vec2 uCenter;        // middle of the star, in pixels
uniform float uRadius;       // size of the star, in pixels
uniform float uHeight;       // height of the canvas, in pixels
uniform float uTime;         // seconds
uniform float uBeat;         // position in the current beat, 0 to 1
uniform float uBeatStrength; // how bright the ring on each beat is, 0 to 1
uniform float uFlood;        // how far the bright colours reach, in star radii
uniform vec3 uPaleColors[4];
uniform vec3 uBrightColors[4];

const float COLOR_STEPS = 9.0;

${COLOR_RAMP}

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

// Large, slow waves of colour, 0 to 1.
float liquid(vec2 point) {
  float time = uTime * 0.1;
  vec2 warped = point * vec2(0.55, 0.8);
  warped += 0.38 * vec2(sin(warped.y * 2.1 + time * 1.7), cos(warped.x * 1.8 - time * 1.3));
  warped += 0.2 * vec2(sin(warped.y * 4.3 - time * 2.0), cos(warped.x * 3.7 + time * 2.3));
  return 0.5 + 0.5 * sin(warped.x * 1.25 + warped.y * 1.5 + time);
}

// Petal-shaped ripples around the star, and a ring that spreads out on every beat.
float ripples(float fromStar, float angle) {
  float twist = sin(fromStar * 5.0 - uTime * 0.5) * 1.4;
  float petals = 0.5 + 0.5 * cos(angle * 8.0 + twist + uTime * 0.12);
  float waves = 0.5 + 0.5 * sin(fromStar * 19.0 - uTime * 1.6 + petals * 2.6);
  waves *= smoothstep(2.7, 0.35, fromStar) * (0.3 + 0.32 * petals);
  float beatRing = exp(-pow((fromStar - uBeat * 2.6) * 7.0, 2.0));
  return waves + beatRing * (1.0 - uBeat) * 0.75 * uBeatStrength;
}

void main() {
  vec2 point = (gl_FragCoord.xy - uCenter) / uRadius;
  float fromStar = length(point); // in star radii
  float angle = atan(point.y, point.x);
  float dither = ditherAt(gl_FragCoord.xy);

  float shade = liquid(point) + (ripples(fromStar, angle) - 0.2) * 0.34;
  // Settle on the first colour at the bottom edge, where the next section begins.
  shade *= smoothstep(0.0, 0.3, gl_FragCoord.y / uHeight);
  shade = clamp(floor(shade * COLOR_STEPS + dither) / COLOR_STEPS, 0.0, 1.0);

  float floodEdge = fromStar + (dither - 0.5) * 0.7 + 0.16 * sin(angle * 5.0 + uTime);
  float isFlooded = step(floodEdge, uFlood);
  vec3 color = mix(colorRamp(uPaleColors, shade), colorRamp(uBrightColors, shade), isFlooded);
  gl_FragColor = vec4(color, 1.0);
}
`;
