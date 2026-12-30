// The short example the Play button plays on an instrument, over and over.
import { loopSeconds } from '../demo-info.js';
import { audio } from './audio-engine.js';
import { currentLayout, keepGlowing, sendToInstrument, setSoundingNotes } from './instrument.js';
import { NOTE_VELOCITY } from './music.js';

const START_DELAY_SECONDS = 0.1;
/** Notes are sent this far ahead, so a busy page can't make them late. */
const SEND_AHEAD_SECONDS = 0.3;
const SEND_EVERY_MS = 80;
const LOOP_BEATS = 16;
const GLOW_AFTER_MS = 1500;

let example = null;

export const isExamplePlaying = () => example !== null;

/** Starts the example at the speed of the demo, and returns the time its loop starts. */
export function startExample(demo) {
  example = {
    layout: currentLayout(),
    startTime: audio.context.currentTime + START_DELAY_SECONDS,
    loopSeconds: loopSeconds(demo),
    beatSeconds: 60 / demo.bpm,
    notesSent: 0,
  };
  sendDueNotes();
  example.timer = setInterval(sendDueNotes, SEND_EVERY_MS);
  return example.startTime;
}

function sendDueNotes() {
  const { layout, beatSeconds } = example;
  const holdSeconds = layout.exampleHold * beatSeconds;
  const sendUntil = audio.context.currentTime + SEND_AHEAD_SECONDS;
  let next = nextNote();
  while (next.time <= sendUntil) {
    const { note, time } = next;
    sendToInstrument({ type: 'on', note, vel: NOTE_VELOCITY, time });
    sendToInstrument({ type: 'off', note, time: time + holdSeconds });
    example.notesSent += 1;
    next = nextNote();
  }
}

function nextNote() {
  const notes = example.layout.example;
  const loop = Math.floor(example.notesSent / notes.length);
  const { beat, note } = notes[example.notesSent % notes.length];
  const time = example.startTime + loop * example.loopSeconds + beat * example.beatSeconds;
  return { note, time };
}

export function stopExample() {
  if (!example) return;
  clearInterval(example.timer);
  example = null;
  sendToInstrument({ type: 'panic' });
  keepGlowing(GLOW_AFTER_MS);
  setSoundingNotes([]);
}

/** The example notes that are held down at this moment. */
export function exampleNotesHeld() {
  if (!example) return [];
  const { layout, startTime } = example;
  const loopsPlayed = (audio.context.currentTime - startTime) / example.loopSeconds;
  // Before the first loop starts this is negative, so wrap it to stay between 0 and 1.
  const position = ((loopsPlayed % 1) + 1) % 1;
  const beatNow = position * LOOP_BEATS;
  return layout.example
    .filter(({ beat }) => beatNow >= beat && beatNow < beat + layout.exampleHold)
    .map(({ note }) => note);
}
