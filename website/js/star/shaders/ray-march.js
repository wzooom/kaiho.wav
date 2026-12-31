// Finds where a ray meets a surface. Needs surfaceDistance().
export const RAY_MARCH = `
const float CAMERA_DISTANCE = 5.0;
const int MOST_STEPS = 72;
const float HIT_DISTANCE = 0.0015;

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

// Rays that only just miss are partly see-through, which smooths the outline.
float edgeOpacity(vec2 trace, float pixelRadius) {
  return 1.0 - smoothstep(0.0, 1.6 / pixelRadius, trace.y);
}
`;
