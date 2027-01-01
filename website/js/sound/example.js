// The tune the Play button plays on an instrument, over and over.
import { audio } from './audio-engine.js';
import { keepGlowing, setSoundingNotes } from './instrument.js';
import { sendTempo, sendToPlugin } from './plugin-node.js';

/** Beat Keys starts its bar again only after more than 0.12 seconds without a key. */
const START_DELAY_SECONDS = 0.2;
/** Notes are sent this far ahead, so a busy page can't make them late. */
const SEND_AHEAD_SECONDS = 0.3;
const SEND_EVERY_MS = 80;
const GLOW_AFTER_MS = 1500;

let example = null;

export const isExamplePlaying = () => example !== null;

/** Starts a tune and returns the time its loop starts. */
export function startExample({ notes, beats, bpm }) {
  sendTempo();
  example = {
    notes,
    startTime: audio.context.currentTime + START_DELAY_SECONDS,
    beats,
    loopSeconds: (beats * 60) / bpm,
    beatSeconds: 60 / bpm,
    notesSent: 0,
  };
  sendDueNotes();
  example.timer = setInterval(sendDueNotes, SEND_EVERY_MS);
  return example.startTime;
}

function sendDueNotes() {
  const sendUntil = audio.context.currentTime + SEND_AHEAD_SECONDS;
  let next = nextNote();
  while (next.time <= sendUntil) {
    const { note, velocity, time, endTime } = next;
    sendToPlugin({ type: 'on', note, vel: velocity, time });
    sendToPlugin({ type: 'off', note, time: endTime });
    example.notesSent += 1;
    next = nextNote();
  }
}

function nextNote() {
  const { notes, startTime, beatSeconds } = example;
  const loop = Math.floor(example.notesSent / notes.length);
  const [beat, beatsLong, note, velocity] = notes[example.notesSent % notes.length];
  const time = startTime + loop * example.loopSeconds + beat * beatSeconds;
  return { note, velocity, time, endTime: time + beatsLong * beatSeconds };
}

export function stopExample() {
  if (!example) return;
  clearInterval(example.timer);
  example = null;
  sendToPlugin({ type: 'panic' });
  keepGlowing(GLOW_AFTER_MS);
  setSoundingNotes([]);
}

/** The example notes that are held down at this moment. */
export function exampleNotesHeld() {
  if (!example) return [];
  const { notes, startTime, beats } = example;
  const loopsPlayed = (audio.context.currentTime - startTime) / example.loopSeconds;
  // Before the first loop starts this is negative, so wrap it to stay between 0 and 1.
  const position = ((loopsPlayed % 1) + 1) % 1;
  const beatNow = position * beats;
  return notes
    .filter(([beat, beatsLong]) => beatNow >= beat && beatNow < beat + beatsLong)
    .map(([, , note]) => note);
}
