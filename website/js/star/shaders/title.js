// The title and the chrome piece in front of it, sent through the plugin together. Letters are
// hollow until the flood reaches them, then solid.
import { DITHER, FLOOD } from './dither.js';
import { THROUGH_PLUGIN } from './through-plugin.js';

/** Letter pictures hold the solid letters in red and their outlines in green. */
const LETTERS = `
float lettersAt(sampler2D picture, vec2 place, vec2 size, float solid) {
  vec4 ink = texture2D(picture, place / size);
  return mix(ink.g, ink.r, solid);
}
`;

export const TITLE_SHADER = `
precision highp float;

uniform vec2 uSize;       // the first screen, in CSS pixels
uniform float uPixel;     // the size of one drawn pixel, in CSS pixels
uniform vec2 uCenter;     // middle of the star, in CSS pixels from the top left
uniform float uRadius;
uniform float uTime;
uniform float uFlood;
uniform vec2 uLean;       // how far the pointer pushes the two words apart, in CSS pixels
uniform float uSwell;     // how much larger the words are, 1 for no change
uniform vec2 uTextStart;  // the corners of the line of text, which nothing here covers
uniform vec2 uTextEnd;
uniform float uTop;       // where the menu ends
uniform float uBottom;    // where the player starts, and the drawings end
uniform vec3 uInk;
uniform sampler2D uFirstWord;
uniform sampler2D uSecondWord;
uniform sampler2D uStar;

${DITHER}
${FLOOD}
${LETTERS}
${THROUGH_PLUGIN}

float wordsAt(vec2 place, float solid) {
  vec2 swollen = uCenter + (place - uCenter) / uSwell;
  float first = lettersAt(uFirstWord, swollen + uLean * vec2(1.0, 0.8), uSize, solid);
  float second = lettersAt(uSecondWord, swollen - uLean * vec2(1.4, 0.8), uSize, solid);
  return max(first, second);
}

vec4 starAt(vec2 place) {
  if (distance(place, uCenter) > uRadius * 1.6) return vec4(0.0);
  return texture2D(uStar, vec2(place.x, uSize.y - place.y) / uSize);
}

vec4 over(vec4 front, vec4 back) {
  return front + back * (1.0 - front.a);
}

void main() {
  vec2 place = vec2(gl_FragCoord.x, uSize.y / uPixel - gl_FragCoord.y) * uPixel;
  float shown = 1.0 - smoothstep(uBottom - 14.0, uBottom, place.y);
  if (shown <= 0.0) {
    gl_FragColor = vec4(0.0);
    return;
  }
  // As chunky as the background, so both change along the same edge.
  float solid = floodAt((place - uCenter) / uRadius, floor(gl_FragCoord.xy * uPixel / 4.0));
  float amount = uStrength * solid;
  vec2 source = throughPlugin(place, uSize, uCenter, amount);

  vec2 inText = step(uTextStart, place) * step(place, uTextEnd);
  float isClear = 1.0 - inText.x * inText.y;
  vec4 ink = vec4(uInk, 1.0) * isClear;

  vec4 color = starAt(source) * isClear;
  color = over(color, ink * wordsAt(source, solid));
  if (amount > 0.0) {
    // Copies drift up, and must not make the menu hard to read.
    float clearOfMenu = smoothstep(uTop - 8.0, uTop + 10.0, place.y);
    for (int i = 0; i < COPIES; i++) {
      vec3 copy = copyPlace(i, uSize) * amount;
      if (copy.z <= 0.0) break;
      copy.z *= clearOfMenu;
      color = over(color, starAt(source - copy.xy) * copy.z * 0.3 * isClear);
      color = over(color, ink * wordsAt(source - copy.xy, 0.0) * copy.z);
    }
  }
  gl_FragColor = color * shown;
}
`;
