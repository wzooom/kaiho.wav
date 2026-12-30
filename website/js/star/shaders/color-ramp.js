/** Blends evenly through four colours as position goes from 0 to 1. */
export const COLOR_RAMP = `
vec3 colorRamp(vec3 colors[4], float position) {
  float stop = position * 3.0;
  if (stop < 1.0) return mix(colors[0], colors[1], stop);
  if (stop < 2.0) return mix(colors[1], colors[2], stop - 1.0);
  return mix(colors[2], colors[3], stop - 2.0);
}
`;
