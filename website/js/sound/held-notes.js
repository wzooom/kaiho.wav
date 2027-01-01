// The notes the visitor is holding down. Each is remembered by who holds it: a finger, the mouse or
// a computer key. That way lifting one never cuts off another on the same note.
//
// Ear safety: every note ends when its key lifts, the page loses focus, the tab hides, the plugin
// changes, or after 20 seconds.
import { byId } from '../dom.js';
import { nudgeStar } from '../star/star-motion.js';
import { startAudio } from './audio-engine.js';
import { keepGlowing, notesChanged, setSoundingNotes } from './instrument.js';
import { NOTE_VELOCITY } from './music.js';
import { isPlayWanted, stopPlaying } from './player.js';
import { loadPluginNode, sendToPlugin } from './plugin-node.js';

const LONGEST_HOLD_MS = 20000;
/** How long to play a key that was let go while the sound was still loading. */
const LATE_NOTE_MS = 220;
const GLOW_AFTER_MS = 2200;

/** From who is holding to { note, isSounding, releasedWhileLoading, silenceCount, timeout }. */
const holds = new Map();
/** Counts how often everything was silenced, so a note still loading then is never played. */
let silenceCount = 0;

export const heldNotes = () => [...holds.values()].map((hold) => hold.note);
export const isHolding = (holder) => holds.has(holder);
export const isAnyNoteHeld = () => holds.size > 0;

export function pressNote(holder, note) {
  if (holds.get(holder)?.note === note) return;
  releaseNote(holder);
  if (isPlayWanted()) stopPlaying();
  startAudio();

  const hold = { note, isSounding: false, releasedWhileLoading: false, silenceCount };
  hold.timeout = setTimeout(() => releaseNote(holder), LONGEST_HOLD_MS);
  holds.set(holder, hold);
  nudgeStar(0.5);
  notesChanged();

  loadPluginNode().then(
    () => playLoadedNote(holder, hold),
    () => {
      releaseNote(holder);
      byId('say').textContent =
        "The sound didn't load. Check your connection and press a key again.";
    },
  );
}

function playLoadedNote(holder, hold) {
  if (hold.silenceCount !== silenceCount) return;
  const { note } = hold;
  const isStillHeld = holds.get(holder) === hold;
  if (!isStillHeld && !hold.releasedWhileLoading) return;
  sendToPlugin({ type: 'on', note, vel: NOTE_VELOCITY });
  if (isStillHeld) hold.isSounding = true;
  else setTimeout(() => sendToPlugin({ type: 'off', note }), LATE_NOTE_MS);
}

export function releaseNote(holder) {
  const hold = holds.get(holder);
  if (!hold) return;
  clearTimeout(hold.timeout);
  holds.delete(holder);
  if (!hold.isSounding) hold.releasedWhileLoading = true;
  else if (!heldNotes().includes(hold.note)) sendToPlugin({ type: 'off', note: hold.note });
  keepGlowing(GLOW_AFTER_MS);
  if (isAnyNoteHeld()) notesChanged();
  else setSoundingNotes([]);
}

export function releaseAllNotes() {
  silenceCount += 1;
  for (const holder of [...holds.keys()]) releaseNote(holder);
  sendToPlugin({ type: 'panic' });
  setSoundingNotes([]);
}
