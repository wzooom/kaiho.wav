// The keyboard on the page: draws the keys, and plays them by touch, mouse or computer keys.
import { byId, escapeHtml } from './dom.js';
import { exampleNotesHeld } from './sound/example.js';
import {
  heldNotes,
  isHolding,
  pressNote,
  releaseAllNotes,
  releaseNote,
} from './sound/held-notes.js';
import {
  currentLayout,
  currentValues,
  firstKeyboardNote,
  onNotesChanged,
  soundingNotes,
} from './sound/instrument.js';
import { isWhiteKey, noteName } from './sound/music.js';
import { isPlayWanted, stopPlaying } from './sound/player.js';
import { heroLayout } from './star/hero-layout.js';
import { currentDemo, isInstrumentChosen } from './state.js';

const NARROW_SCREEN = 640;
const LOWEST_FIRST_NOTE = 36;
const HIGHEST_FIRST_NOTE = 84;
const WHITE_KEYS_ON_NARROW_SCREEN = 8;
const WHITE_KEYS_ON_WIDE_SCREEN = 15;
/** The width of a black key, as a percentage of a white one. */
const BLACK_KEY_WIDTH = 62;

/** The computer keys that play the first notes, in order, and what is printed on them. */
const COMPUTER_KEYS = [
  ['KeyA', 'A'],
  ['KeyW', 'W'],
  ['KeyS', 'S'],
  ['KeyE', 'E'],
  ['KeyD', 'D'],
  ['KeyF', 'F'],
  ['KeyT', 'T'],
  ['KeyG', 'G'],
  ['KeyY', 'Y'],
  ['KeyH', 'H'],
  ['KeyU', 'U'],
  ['KeyJ', 'J'],
  ['KeyK', 'K'],
  ['KeyO', 'O'],
  ['KeyL', 'L'],
  ['KeyP', 'P'],
  ['Semicolon', ';'],
  ['Quote', "'"],
];

const keyboard = byId('kb');
let whiteKeyCount = 0;
let lastShown = '';
/** How many octaves the visitor has moved a keyboard that is too narrow to show every key. */
let octavesMoved = 0;

const whiteKeysThatFit = () =>
  isNarrow() ? WHITE_KEYS_ON_NARROW_SCREEN : WHITE_KEYS_ON_WIDE_SCREEN;

const isNarrow = () => innerWidth <= NARROW_SCREEN;
const firstShownNote = () => firstKeyboardNote() + (isNarrow() ? octavesMoved * 12 : 0);

function moveKeyboard(octaves) {
  silenceInstrument();
  octavesMoved += octaves;
  drawKeyboard();
}

/** Call this when another plugin or preset is chosen, to start from its usual keys. */
export function resetKeyboard() {
  octavesMoved = 0;
  drawKeyboard();
}

export function drawKeyboard() {
  whiteKeyCount = whiteKeysThatFit();
  byId('lower').disabled = firstShownNote() <= LOWEST_FIRST_NOTE;
  byId('higher').disabled = firstShownNote() >= HIGHEST_FIRST_NOTE;
  const keys = [];
  let whiteKeysDrawn = 0;
  for (let note = firstShownNote(); whiteKeysDrawn < whiteKeyCount; note++) {
    keys.push(keyMarkup(note, whiteKeysDrawn));
    if (isWhiteKey(note)) whiteKeysDrawn += 1;
  }
  keyboard.innerHTML = keys.join('');
  lastShown = '';
  showNotes();
}

function keyMarkup(note, whiteKeysToTheLeft) {
  const { keyLabel, describeKey } = currentLayout();
  const firstNote = firstShownNote();
  const isWhite = isWhiteKey(note);
  const label = escapeHtml(keyLabel(note, currentValues()));
  const description = escapeHtml(describeKey(note, currentValues()));
  const left = (whiteKeysToTheLeft / whiteKeyCount) * 100;
  const position = isWhite ? '' : `style="left:${left}%;width:${BLACK_KEY_WIDTH / whiteKeyCount}%"`;
  const [, computerKey = ''] = COMPUTER_KEYS[note - firstNote] ?? [];
  return `
    <button class="${isWhite ? 'w' : 'b'}" data-n="${note}" tabindex="${note === firstNote ? 0 : -1}"
      aria-label="${noteName(note)} key, plays ${description}" ${position}>
      <span>${label}</span>
      <kbd>${computerKey}</kbd>
    </button>`;
}

/** Marks the keys that are held and heard, and names the notes underneath. */
export function showNotes() {
  if (!isInstrumentChosen()) return;
  const held = new Set([...heldNotes(), ...exampleNotesHeld()]);
  const heard = held.size ? soundingNotes : [];
  const showing = `${[...held]}|${heard}`;
  if (showing === lastShown) return;
  lastShown = showing;

  for (const key of keyboard.children) {
    const note = Number(key.dataset.n);
    key.classList.toggle('down', held.has(note));
    key.classList.toggle('ring', !held.has(note) && heard.includes(note));
  }
  byId('say').textContent = whatIsHeard([...held], heard) || presetHint(currentDemo());
}

/** The notes of a chord if the plugin reports them, or else what the keys held down do. */
function whatIsHeard(held, chord) {
  const { describeKey } = currentLayout();
  const names = chord.length
    ? chord.map(noteName)
    : held.map((note) => describeKey(note, currentValues()));
  return names.length ? `You hear ${names.join(', ')}` : '';
}

function presetHint(demo) {
  if (demo.about) return `Inspired by ${demo.preset}, not endorsed by them`;
  return currentLayout().hint;
}

export function setUpKeyboard() {
  onNotesChanged(showNotes);
  playWithPointer();
  playWithFocusedKey();
  playWithComputerKeys();
  byId('lower').addEventListener('click', () => moveKeyboard(-1));
  byId('higher').addEventListener('click', () => moveKeyboard(1));
  addEventListener('blur', silenceInstrument);
  addEventListener('pagehide', silenceInstrument);
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) silenceInstrument();
  });
  addEventListener('resize', () => {
    if (!isInstrumentChosen() || whiteKeyCount === whiteKeysThatFit()) return;
    silenceInstrument();
    drawKeyboard();
  });
}

function silenceInstrument() {
  if (isInstrumentChosen() && isPlayWanted()) stopPlaying();
  releaseAllNotes();
}

function playWithPointer() {
  const holderOf = (event) => `pointer ${event.pointerId}`;
  const noteAt = (event) => {
    const element = document.elementFromPoint(event.clientX, event.clientY);
    const key = element?.closest('#kb button');
    return key ? Number(key.dataset.n) : null;
  };

  keyboard.addEventListener('pointerdown', (event) => {
    const note = noteAt(event);
    if (note === null || event.button !== 0) return;
    event.preventDefault();
    keyboard.setPointerCapture(event.pointerId);
    pressNote(holderOf(event), note);
  });
  keyboard.addEventListener('pointermove', (event) => {
    if (!isHolding(holderOf(event))) return;
    const note = noteAt(event);
    if (note !== null) pressNote(holderOf(event), note);
  });
  for (const type of ['pointerup', 'pointercancel', 'lostpointercapture']) {
    keyboard.addEventListener(type, (event) => releaseNote(holderOf(event)));
  }
  keyboard.addEventListener('contextmenu', (event) => event.preventDefault());
}

const isPressKey = (event) => event.key === ' ' || event.key === 'Enter';

/** Tab reaches the keyboard, the arrow keys move along it, and space or Enter plays. */
function playWithFocusedKey() {
  keyboard.addEventListener('keydown', (event) => {
    const key = event.target.closest('button');
    if (!key) return;
    if (isPressKey(event)) {
      event.preventDefault();
      if (!event.repeat) pressNote('focused key', Number(key.dataset.n));
    } else if (event.key === 'ArrowRight') {
      moveFocus(event, key, 1);
    } else if (event.key === 'ArrowLeft') {
      moveFocus(event, key, -1);
    }
  });
  addEventListener('keyup', (event) => {
    if (isPressKey(event)) releaseNote('focused key');
  });
}

function moveFocus(event, key, step) {
  const nextKey = findKey(Number(key.dataset.n) + step);
  if (!nextKey) return;
  event.preventDefault();
  key.tabIndex = -1;
  nextKey.tabIndex = 0;
  nextKey.focus();
}

const findKey = (note) => keyboard.querySelector(`[data-n="${note}"]`);

function playWithComputerKeys() {
  addEventListener('keydown', (event) => {
    const index = COMPUTER_KEYS.findIndex(([code]) => code === event.code);
    if (index < 0 || !isInstrumentChosen() || !heroLayout.isVisible) return;
    if (event.repeat || event.metaKey || event.ctrlKey || event.altKey) return;
    if (event.target.matches?.('select, textarea, input[type=text]')) return;
    const note = firstShownNote() + index;
    if (!findKey(note)) return;
    pressNote(event.code, note);
    event.preventDefault();
  });
  addEventListener('keyup', (event) => releaseNote(event.code));
}
