// The short piano-like note that plays when the visitor taps the star.
import { audio } from './audio-engine.js';
import { noteFrequency } from './music.js';

/** From left to right across the screen. */
const TAP_NOTES = [60, 62, 64, 67, 69, 72, 74, 76, 79, 84];
const ATTACK_SECONDS = 0.004;
const PARTIALS = [
  { ratio: 1, level: 0.3, seconds: 1.1 },
  { ratio: 2, level: 0.13, seconds: 0.7 },
  { ratio: 3, level: 0.07, seconds: 0.45 },
  { ratio: 4.01, level: 0.04, seconds: 0.3 },
  { ratio: 6.03, level: 0.02, seconds: 0.18 },
];

/** Position is across the screen, from 0 to 1. Call startAudio() first. */
export function playStarNote(position) {
  const index = Math.floor(position * TAP_NOTES.length);
  const note = TAP_NOTES[Math.min(TAP_NOTES.length - 1, Math.max(0, index))];
  const startTime = audio.context.currentTime + 0.02;
  for (const partial of PARTIALS) playPartial(noteFrequency(note), partial, startTime);
}

function playPartial(frequency, { ratio, level, seconds }, startTime) {
  const oscillator = audio.context.createOscillator();
  const envelope = audio.context.createGain();
  const peakTime = startTime + ATTACK_SECONDS;
  oscillator.frequency.value = frequency * ratio;
  envelope.gain.setValueAtTime(0, startTime);
  envelope.gain.linearRampToValueAtTime(level, peakTime);
  envelope.gain.setTargetAtTime(0, peakTime, seconds / 4);
  oscillator.connect(envelope).connect(audio.starNotes);
  oscillator.start(startTime);
  oscillator.stop(startTime + seconds * 1.6);
}
