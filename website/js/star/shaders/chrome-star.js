// The liquid chrome object in the middle of the first screen. It is drawn by stepping along a ray
// for each pixel until it meets a surface given by a distance function. Each plugin has its own shape.
import { COLOR_RAMP } from './color-ramp.js';

/** The shapes this shader can draw. The numbers match shapeDistance() below. */
export const SHAPES = { star: 0, slices: 1, rings: 2 };

export const CHROME_STAR_SHADER = `
precision highp float;

uniform vec2 uCenter;     // in pixels
uniform float uRadius;    // in pixels
uniform float uTime;      // seconds
uniform float uKick;      // how hard the shape is being kicked, 0 to 1
uniform float uBrightness; // 0 with the effect off, 1 with it on
uniform float uFromShape;
uniform float uToShape;
uniform float uMorph;     // 0 is all uFromShape, 1 is all uToShape
uniform mat3 uRotation;
uniform vec2 uLight;      // where the pointer is, -1 to 1 each way
uniform vec3 uColors[4];
uniform vec3 uDarkColor;

const float CAMERA_DISTANCE = 5.0;
const int MOST_STEPS = 72;
const float HIT_DISTANCE = 0.0015;

${COLOR_RAMP}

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

// A stack of seven discs that sway from side to side.
float slicesDistance(vec3 point) {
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

float shapeDistance(vec3 point, float shape) {
  if (shape < 0.5) return starDistance(point);
  if (shape < 1.5) return slicesDistance(point);
  return ringsDistance(point);
}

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

vec3 surfaceNormal(vec3 point) {
  vec2 offset = vec2(0.0025, -0.0025);
  return normalize(
    offset.xyy * surfaceDistance(point + offset.xyy) +
    offset.yyx * surfaceDistance(point + offset.yyx) +
    offset.yxy * surfaceDistance(point + offset.yxy) +
    offset.xxx * surfaceDistance(point + offset.xxx)
  );
}

// Follows a ray. Returns how far along it came closest to the surface, and how close: 0 is a hit.
vec2 traceRay(vec3 origin, vec3 direction) {
  float travelled = 3.2;
  float closest = 9.0;
  float closestAt = travelled;
  for (int i = 0; i < MOST_STEPS; i++) {
    float surface = surfaceDistance(origin + direction * travelled);
    if (surface < HIT_DISTANCE) return vec2(travelled, 0.0);
    if (surface < closest) {
      closest = surface;
      closestAt = travelled;
    }
    travelled += surface * 0.8;
    if (travelled > 6.7) break;
  }
  return vec2(closestAt, closest);
}

// The brightness of the studio that the chrome reflects.
float studioLight(vec3 direction) {
  float height = direction.y + 0.22 * sin(direction.x * 3.2 + uTime * 0.35)
    + 0.1 * sin(direction.x * 8.0 + direction.z * 4.0);
  float light = mix(0.015, 1.0, smoothstep(0.02, 0.42, height));
  light *= mix(1.0, 0.62, smoothstep(0.55, 1.0, height));
  light += smoothstep(-0.2, -0.75, height) * 0.75;
  light += smoothstep(0.86, 0.95, sin(direction.x * 4.0 + direction.y * 6.0 + 1.0)) * 0.7;
  light += pow(max(dot(direction, normalize(vec3(uLight, 0.9))), 0.0), 24.0) * 1.6;
  return light;
}

vec3 chromeColor(vec3 point, vec3 rayDirection) {
  vec3 normal = surfaceNormal(point);
  vec3 reflected = reflect(rayDirection, normal);
  float edge = pow(1.0 - max(dot(normal, -rayDirection), 0.0), 3.0);

  // Red, green and blue reflect slightly different directions, which gives coloured fringes.
  vec3 spread = vec3(0.07, 0.03, 0.0);
  vec3 light = vec3(
    studioLight(reflected + spread),
    studioLight(reflected),
    studioLight(reflected - spread)
  );
  float tintWave = sin(reflected.x * 1.7 + reflected.y * 2.3 + uTime * 0.3);
  vec3 tint = colorRamp(uColors, clamp(0.5 + 0.55 * tintWave, 0.0, 1.0));
  float tintAmount = mix(0.35, 0.8, uBrightness) * smoothstep(0.75, -0.25, reflected.y);

  vec3 color = mix(uDarkColor * 0.35, vec3(1.0), clamp(light, 0.0, 1.3));
  color *= mix(vec3(1.0), tint * 1.12, tintAmount);
  color = mix(color, uDarkColor * 0.4, edge * 0.5);
  color = color / (1.0 + color * 0.12);
  return clamp(color, 0.0, 1.0);
}

// Shifts random rows sideways, a few times a second, while the shape is kicked with the effect on.
float glitchShift(float height) {
  float row = floor(height * 13.0);
  float random = fract(sin(row * 91.7 + floor(uTime * 18.0)) * 4375.5);
  return (random - 0.5) * step(0.72, random) * uKick * uBrightness * 0.42;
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
  // Rays that only just miss are partly see-through, which smooths the outline.
  float pixelSize = 1.6 / uRadius;
  float opacity = 1.0 - smoothstep(0.0, pixelSize, trace.y);
  if (opacity <= 0.0) {
    gl_FragColor = vec4(0.0);
    return;
  }
  gl_FragColor = vec4(chromeColor(origin + direction * trace.x, direction) * opacity, opacity);
}
`;
