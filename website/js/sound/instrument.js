// What is known about the instrument being played: its keyboard, and the notes that sound.
import { KEYBOARD_LAYOUTS } from '../keyboard-layouts.js';
import { currentPlugin, currentSound } from '../state.js';

/** The notes the plugin is really playing, which can be more than the keys held down. */
export let soundingNotes = [];

export const currentLayout = () => KEYBOARD_LAYOUTS[currentPlugin().name];

/** The leftmost key: the usual one, or the C below the tune's lowest note if that is lower. */
export function firstKeyboardNote() {
  const lowestNote = Math.min(...currentSound().notes.map(([, , note]) => note));
  return Math.min(currentLayout().firstNote, lowestNote - (lowestNote % 12));
}

let notesListener = () => {};

/** The listener runs whenever the keys held down, or the notes heard, may have changed. */
export function onNotesChanged(listener) {
  notesListener = listener;
}

export function notesChanged() {
  notesListener();
}

export function setSoundingNotes(notes) {
  soundingNotes = notes;
  notesChanged();
}

let glowUntil = 0;

/** Keeps the page in its bright colours for a while after the last note, as the sound dies away. */
export function keepGlowing(milliseconds) {
  glowUntil = performance.now() + milliseconds;
}

export const isGlowing = () => performance.now() < glowUntil;
