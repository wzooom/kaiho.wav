// The look of liquid chrome. Needs uTime, uLight, uBrightness, uColors, uDarkColor
// and COLOR_RAMP.
export const CHROME = `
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

vec3 chromeColor(vec3 normal, vec3 rayDirection) {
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

// Hollow pieces show only their rim and the brightest light, 0 to 1.
float hollowOpacity(vec3 normal, vec3 rayDirection) {
  float rim = smoothstep(0.62, 0.34, dot(normal, -rayDirection));
  float shine = smoothstep(1.15, 1.6, studioLight(reflect(rayDirection, normal)));
  return clamp(max(rim, shine) + 0.1, 0.0, 1.0);
}
`;
