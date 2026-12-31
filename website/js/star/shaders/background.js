// The moving gradient behind the whole page, in chunky dithered pixels. Turning the effect on floods
// it with the bright colours, outwards from the star, and the flooded part goes through the plugin.
import { COLOR_RAMP } from './color-ramp.js';
import { DITHER, FLOOD } from './dither.js';
import { THROUGH_PLUGIN } from './through-plugin.js';

export const BACKGROUND_SHADER = `
precision highp float;

uniform vec2 uSize;          // the window, in CSS pixels
uniform float uPixel;        // the size of one drawn pixel, in CSS pixels
uniform vec2 uCenter;        // middle of the star, in CSS pixels from the top left
uniform float uRadius;       // size of the star, in CSS pixels
uniform float uTime;         // seconds
uniform float uBeat;         // position in the current beat, 0 to 1
uniform float uBeatStrength; // how bright the ring on each beat is, 0 to 1
uniform float uFlood;        // how far the bright colours reach, in star radii
uniform vec3 uPaleColors[4];
uniform vec3 uBrightColors[4];

const float COLOR_STEPS = 9.0;

${COLOR_RAMP}
${DITHER}
${FLOOD}
${THROUGH_PLUGIN}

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
  vec2 place = vec2(gl_FragCoord.x, uSize.y / uPixel - gl_FragCoord.y) * uPixel;
  float isFlooded = floodAt((place - uCenter) / uRadius, gl_FragCoord.xy);
  place = throughPlugin(place, uSize, uCenter, uStrength * isFlooded);

  vec2 point = (place - uCenter) / uRadius * vec2(1.0, -1.0);
  float shade = liquid(point) + (ripples(length(point), atan(point.y, point.x)) - 0.2) * 0.34;
  float dither = ditherAt(gl_FragCoord.xy);
  shade = clamp(floor(shade * COLOR_STEPS + dither) / COLOR_STEPS, 0.0, 1.0);
  vec3 color = mix(colorRamp(uPaleColors, shade), colorRamp(uBrightColors, shade), isFlooded);
  gl_FragColor = vec4(color, 1.0);
}
`;
