// The liquid chrome object in the middle of the first screen. It is drawn by stepping along a ray
// for each pixel until it meets a surface given by a distance function, from shapes.js. It is hollow
// until the flood of bright colours reaches it.
import { CHROME } from './chrome.js';
import { COLOR_RAMP } from './color-ramp.js';
import { DITHER, FLOOD } from './dither.js';
import { RAY_MARCH } from './ray-march.js';
import { PIECE_SHAPES } from './shapes.js';

export const CHROME_STAR_SHADER = `
precision highp float;

uniform vec2 uCenter;     // in pixels
uniform float uRadius;    // in pixels
uniform float uTime;      // seconds
uniform float uKick;      // how hard the shape is being kicked, 0 to 1
uniform float uGlitch;    // how far its rows jump apart, 0 to 1
uniform float uBrightness; // 0 with the effect off, 1 with it on
uniform float uFromShape;
uniform float uToShape;
uniform float uMorph;     // 0 is all uFromShape, 1 is all uToShape
uniform float uFlood;     // how far the bright colours reach, in full-size star radii
uniform float uScale;     // the size of the shape, where 1 is full size
uniform float uPixel;     // the size of one drawn pixel, in CSS pixels
uniform mat3 uRotation;
uniform vec2 uLight;      // where the pointer is, -1 to 1 each way
uniform vec3 uColors[4];
uniform vec3 uDarkColor;

${COLOR_RAMP}
${DITHER}
${FLOOD}

${PIECE_SHAPES}

float surfaceDistance(vec3 point) {
  vec3 local = uRotation * point;
  local += 0.022 * (1.0 + uKick * 2.0) * sin(local.yzx * 5.5 + uTime * 1.7);
  float surface = shapeDistance(local, uFromShape);
  if (uMorph > 0.001) {
    surface = mix(surface, shapeDistance(local, uToShape), uMorph);
    // Swell a little halfway through a change of shape.
    surface -= 0.12 * uMorph * (1.0 - uMorph);
  }
  return surface;
}

${RAY_MARCH}

${CHROME}

// Shifts random rows sideways, a few times a second, while the shape is kicked with the effect on.
float glitchShift(float height) {
  float row = floor(height * 13.0);
  float random = fract(sin(row * 91.7 + floor(uTime * 18.0)) * 4375.5);
  return (random - 0.5) * step(0.72, random) * uGlitch * uBrightness * 0.42;
}

void main() {
  vec2 screen = (gl_FragCoord.xy - uCenter) / uRadius;
  screen.x += glitchShift(screen.y);
  if (length(screen) > 1.5) {
    gl_FragColor = vec4(0.0);
    return;
  }

  vec3 origin = vec3(0.0, 0.0, CAMERA_DISTANCE);
  vec3 direction = normalize(vec3(screen, -CAMERA_DISTANCE));
  vec2 trace = traceRay(origin, direction);
  float opacity = edgeOpacity(trace, uRadius);
  if (opacity <= 0.0) {
    gl_FragColor = vec4(0.0);
    return;
  }
  vec3 normal = surfaceNormal(origin + direction * trace.x);
  float isSolid = floodAt(screen * uScale, floor(gl_FragCoord.xy * uPixel / 4.0));
  if (isSolid < 0.5) opacity *= hollowOpacity(normal, direction);
  gl_FragColor = vec4(chromeColor(normal, direction) * opacity, opacity);
}
`;
