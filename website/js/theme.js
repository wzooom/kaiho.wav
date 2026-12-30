// The page's colours: the menu of palettes, and applying the chosen one. The background is pale
// until something is heard through a plugin, then turns bright.
import { updateCursors } from './cursors.js';
import { byId } from './dom.js';
import { PALETTES } from './palettes.js';
import { isAnyNoteHeld } from './sound/held-notes.js';
import { isGlowing } from './sound/instrument.js';
import { isPlaying } from './sound/player.js';
import { setStarColors } from './star/star-renderer.js';
import { currentPalette, isInstrumentChosen, state } from './state.js';
import { drawLibraryWaveforms } from './waveforms.js';

export function drawPaletteMenu() {
  byId('hues').innerHTML = PALETTES.map(
    ({ name, on }, index) => `
      <label for="h${index}">
        <input type="radio" name="hue" id="h${index}" value="${index}"
          ${index === state.paletteIndex ? 'checked' : ''}
          style="background:linear-gradient(90deg,${on})">
        ${name}
      </label>`,
  ).join('');
}

/** Whether the page is in its bright colours. */
export function isBright() {
  if (!isInstrumentChosen()) return state.effectOn;
  return isGlowing() || isPlaying() || isAnyNoteHeld();
}

export function applyPalette() {
  const palette = currentPalette();
  const bright = isBright();
  const background = bright ? palette.on : palette.off;
  // On the body, because css/base.css fades them there.
  background.forEach((color, index) => document.body.style.setProperty(`--g${index}`, color));

  const rootStyle = document.documentElement.style;
  rootStyle.setProperty('--ink', palette.ink);
  rootStyle.setProperty('--deep', palette.deep);
  rootStyle.setProperty('--v0', palette.vivid[0]);
  rootStyle.setProperty('--v1', palette.vivid[1]);
  rootStyle.setProperty('--tint', palette.off[1]);

  updateCursors(palette.ink, bright ? palette.vivid[0] : '#fff');
  setStarColors(palette);
  drawLibraryWaveforms();
}
