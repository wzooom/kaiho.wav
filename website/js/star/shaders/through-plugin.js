// What each plugin does to everything drawn on the page: the same thing it does to sound. The
// numbers match PAGE_EFFECTS in js/page-effect.js. Only drawings go through this. Anything to click
// or read is ordinary HTML on top, and never moves.

/** Positions are in CSS pixels from the top left. */
export const THROUGH_PLUGIN = `
uniform float uEffect;     // which plugin, 0 for none
uniform float uStrength;   // how much of it, 0 to 1
uniform float uEffectTime; // seconds, at the plugin's own speed
uniform float uDip;        // how far a duck pushes the sound down right now, 0 to 1
uniform float uLevel;      // how loud the sound is, 0 to 1
uniform float uStep;       // position in the loop, in sixteenth notes

float randomFor(float seed) {
  return fract(sin(seed * 91.7 + 4.1) * 4375.5);
}

// Where to look for what shows at a point, once the drawing has been through the plugin.
vec2 throughPlugin(vec2 point, vec2 size, vec2 center, float amount) {
  if (uEffect < 0.5 || amount <= 0.0) return point;
  vec2 from = point;

  if (uEffect < 1.5) {
    // Dotto: everything ducks on the kick.
    from = center + (point - center) * (1.0 + uDip * 0.2);
    from.y -= uDip * size.y * 0.075;
  } else if (uEffect < 2.5) {
    // Half Speed: runs down like syrup, and moves half as fast.
    float column = floor(point.x / 8.0) * 8.0 / size.y;
    float run = 0.5 + 0.5 * sin(column * 13.0 + sin(column * 5.0 + uEffectTime * 0.3) * 2.0);
    from.y = point.y / (1.0 + 0.34 * run * run);
  } else if (uEffect < 3.5) {
    // Slowed: sways under water. Its echoes are in copyPlace.
    from.x += sin(point.y / size.y * 9.0 + uEffectTime * 0.9) * size.y * 0.016;
  } else if (uEffect < 4.5) {
    // Robot Choir: split into bands, like a vocoder, and each band sings its own part.
    float band = floor(point.y / size.y * 26.0);
    float part = randomFor(band + floor(uStep / 2.0) * 7.0) - 0.5;
    from.x += floor(part * 9.0) * size.y * 0.014 * uLevel;
  } else if (uEffect < 5.5) {
    // Note Catcher: everything lands on the grid.
    float cell = max(6.0, size.y * 0.02);
    from = (floor(point / cell) + 0.5) * cell;
  } else if (uEffect < 6.5) {
    // Easy Chords: one note becomes three. They are in copyPlace.
    from.y += size.y * 0.012 * uLevel;
  } else if (uEffect < 7.5) {
    // Beat Keys: sixteen steps, and each one jumps as the beat reaches it.
    float column = floor(point.x / size.x * 16.0);
    float age = mod(uStep - column, 16.0);
    from.y += size.y * 0.07 * exp(-age * 0.9) * uLevel;
  } else if (uEffect < 8.5) {
    // Vowel Chops: cut into pieces that are shuffled on every chop.
    float piece = floor(point.x / size.x * 14.0);
    float seed = piece + floor(uStep / 2.0) * 3.0;
    from.x += (randomFor(seed) - 0.5) * size.x * 0.05 * uLevel;
    from.y += (randomFor(seed + 50.0) - 0.5) * size.y * 0.12 * uLevel;
  } else {
    // Sample Keys: the same thing on every key, larger the higher you go.
    float key = floor(point.x / size.x * 8.0);
    float keyCenter = (key + 0.5) / 8.0 * size.x;
    float zoom = mix(1.0, pow(2.0, (key - 3.0) / 8.0), uLevel);
    from.y = center.y + (point.y - center.y) / zoom;
    from.x = keyCenter + (point.x - keyCenter) / zoom;
  }
  return mix(point, from, uEffect > 4.5 && uEffect < 5.5 ? step(0.5, amount) : amount);
}

// Slowed and Easy Chords also draw hollow copies. Returns how far away a copy is, and how strong.
const int COPIES = 3;
vec3 copyPlace(int index, vec2 size) {
  float number = float(index) + 1.0;
  if (uEffect > 2.5 && uEffect < 3.5) {
    float drift = 0.5 + 0.5 * sin(uEffectTime * 0.7);
    return vec3(size.y * vec2(0.012, -0.03 - 0.012 * drift) * number, 0.75 / number);
  }
  if (uEffect > 5.5 && uEffect < 6.5 && index < 2) {
    return vec3(0.0, size.y * -0.055 * number * uLevel, 0.9 * step(0.02, uLevel));
  }
  return vec3(0.0);
}
`;
