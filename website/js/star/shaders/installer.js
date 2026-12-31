// The chrome pieces of the chosen plugins, melted into one: the installer.
import { CHROME } from './chrome.js';
import { COLOR_RAMP } from './color-ramp.js';
import { DITHER } from './dither.js';
import { RAY_MARCH } from './ray-march.js';
import { PIECE_SHAPES } from './shapes.js';

export const installerShader = (pieceCount) => `
precision highp float;

uniform vec2 uCenter;      // in pixels
uniform float uRadius;     // in pixels
uniform float uTime;       // seconds
uniform float uKick;
uniform float uBrightness;
uniform float uSolid;      // 0 is hollow, 1 is solid
uniform float uMelt;       // how far the pieces run into each other
uniform vec4 uPieces[${pieceCount}]; // position, size and shape. Size 0 is not there
uniform mat3 uRotation;
uniform vec2 uLight;
uniform vec3 uColors[4];
uniform vec3 uDarkColor;

${COLOR_RAMP}
${DITHER}
${PIECE_SHAPES}

float surfaceDistance(vec3 point) {
  vec3 local = uRotation * point;
  local += 0.02 * sin(local.yzx * 5.5 + uTime * 1.7);
  float surface = 9.0;
  for (int i = 0; i < ${pieceCount}; i++) {
    vec4 piece = uPieces[i];
    if (piece.z < 0.01) continue;
    vec3 inPiece = (local - vec3(piece.xy, 0.0)) / piece.z;
    // The ball around a piece is much quicker to work out, and is enough until the piece is so near
    // that it starts to melt into the others.
    float distance = (length(inPiece) - 1.3) * piece.z;
    if (distance < uMelt + 0.1) distance = shapeDistance(inPiece, piece.w) * piece.z;
    surface = smoothUnion(surface, distance, uMelt);
  }
  return surface;
}

${RAY_MARCH}

${CHROME}

void main() {
  vec2 screen = (gl_FragCoord.xy - uCenter) / uRadius;
  vec3 origin = vec3(0.0, 0.0, CAMERA_DISTANCE);
  vec3 direction = normalize(vec3(screen, -CAMERA_DISTANCE));
  vec2 trace = traceRay(origin, direction);
  float opacity = edgeOpacity(trace, uRadius);
  if (opacity <= 0.0) {
    gl_FragColor = vec4(0.0);
    return;
  }
  vec3 normal = surfaceNormal(origin + direction * trace.x);
  if (ditherAt(floor(gl_FragCoord.xy / 3.0)) >= uSolid) opacity *= hollowOpacity(normal, direction);
  gl_FragColor = vec4(chromeColor(normal, direction) * opacity, opacity);
}
`;
