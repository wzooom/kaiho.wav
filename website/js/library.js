// The library section: an entry for each plugin, and the credits for the songs in the clips.
import { chooseDemo, toggleEffect } from './controls.js';
import { creditMarkup } from './credits.js';
import { byId, escapeHtml } from './dom.js';
import { stopPlaying } from './sound/player.js';
import { isInstrument, state } from './state.js';
import { drawLibraryWaveforms } from './waveforms.js';

const RELEASES = [
  { version: '0.1.0', notes: 'First version. Still to be built and tested on a Mac.' },
];

export function drawLibrary() {
  byId('list').innerHTML = DEMOS.map(pluginMarkup).join('');
  const credits = DEMOS.flatMap((plugin) => plugin.demos)
    .filter((demo) => demo.url)
    .map(creditMarkup);
  byId('songs').innerHTML = [...new Set(credits)].map((credit) => `<li>${credit}</li>`).join('');
}

function pluginMarkup(plugin, index) {
  const name = escapeHtml(plugin.name);
  const version = escapeHtml(plugin.version);
  const tryLabel = isInstrument(plugin) ? 'Play it yourself' : `Hear ${name}`;
  // These two buttons are inline, so a space between them would show.
  const buttons = [
    `<button data-try="${index}">${tryLabel}</button>`,
    `<button class="add" data-add="${index}" aria-pressed="false">Add to download</button>`,
  ].join('');
  return `
    <article class="plug">
      <div>
        <p class="state">Version ${version}, not out yet</p>
        <h3>${name}</h3>
        <p>${escapeHtml(plugin.description)}</p>
        ${buttons}
      </div>
      ${waveformMarkup(plugin, index)}
      <div class="presets"><b>Presets</b>${presetButtons(plugin, index)}</div>
      <details>
        <summary>What's new in ${version}</summary>
        <dl>${RELEASES.map(releaseMarkup).join('')}</dl>
      </details>
    </article>`;
}

/** An effect can be compared without and with it. An instrument has only its own sound to show. */
function waveformMarkup(plugin, index) {
  const name = escapeHtml(plugin.name);
  const demo = plugin.demos[0];
  if (!demo.off) {
    return `
      <div class="wave">
        <canvas role="img" aria-label="${name} waveform"></canvas>
        <span>${escapeHtml(demo.title)}, played through ${name}</span>
      </div>`;
  }
  return `
    <div class="wave">
      <canvas></canvas>
      <input type="range" id="cmp${index}" min="0" max="100" value="50"
        aria-label="${name}: compare without and with the effect">
      <span>Without</span>
      <span>With ${name}</span>
    </div>`;
}

/** One button for each preset, leading to the first demo that uses it. */
function presetButtons(plugin, pluginIndex) {
  const presets = plugin.demos.map((demo) => demo.preset);
  return presets
    .map((preset, demoIndex) => {
      if (presets.indexOf(preset) !== demoIndex) return '';
      return `<button data-try="${pluginIndex}" data-d="${demoIndex}">${escapeHtml(preset)}</button>`;
    })
    .join('');
}

const releaseMarkup = ({ version, notes }) => `<dt>${version}</dt><dd>${notes}</dd>`;

/** Shows a plugin in the player. It starts playing, unless it is an instrument to play by hand. */
function tryPlugin({ try: plugin, d: demo }) {
  const pluginIndex = Number(plugin);
  const demoIndex = demo === undefined ? undefined : Number(demo);
  const isEffect = !isInstrument(DEMOS[pluginIndex]);
  const playByHand = !isEffect && demoIndex === undefined;

  if (isEffect && !state.effectOn) toggleEffect();
  if (playByHand) stopPlaying();
  chooseDemo(pluginIndex, demoIndex, !playByHand);
  byId('top').scrollIntoView();
  const focusTarget = playByHand ? byId('kb').querySelector('button') : byId('play');
  focusTarget.focus({ preventScroll: true });
}

export function setUpLibrary() {
  byId('list').addEventListener('click', (event) => {
    const button = event.target.closest('[data-try]');
    if (button) tryPlugin(button.dataset);
  });
  byId('list').addEventListener('input', drawLibraryWaveforms);
}
