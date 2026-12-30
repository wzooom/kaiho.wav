// How each instrument's keyboard is laid out. An instrument in INSTRUMENTS needs an entry here.
//   mainControls  the parameters shown above the keyboard, by their place in the plugin's list
//   firstNote     the leftmost key, as a MIDI note. A demo with lower notes moves it down.
//   level         gain that matches the instrument's loudness to the clips
//   example       what the Play button plays if the demo has no notes of its own. Each note is
//                 [beat, length in beats, note, velocity].
//   hint          the line under the keyboard until a key is pressed
//   keyLabel      the text on a key, from its note and the current parameter values
//   describeKey   what a key does, for the line under the keyboard and for screen readers
import { isWhiteKey, noteName, WHITE_KEYS } from './music.js';

const MAJOR = 0;
const MINOR = 1;

/** Semitones from the key note to each step of the scale. */
const SCALE_STEPS = {
  [MAJOR]: [0, 2, 4, 5, 7, 9, 11],
  [MINOR]: [0, 2, 3, 5, 7, 8, 10],
};

/** The kind of chord on each step: nothing for major, m for minor, ° for diminished. */
const CHORD_SUFFIXES = {
  [MAJOR]: ['', 'm', 'm', '', '', 'm', '°'],
  [MINOR]: ['m', '°', '', 'm', 'm', '', ''],
};

/** Each white key plays the chord on one step of the scale. A black key makes that chord richer. */
function chordLabel(note, [key, scale]) {
  const step = WHITE_KEYS.indexOf(note % 12);
  if (step < 0) return '+';
  return noteName(key + SCALE_STEPS[scale][step]) + CHORD_SUFFIXES[scale][step];
}

const describeChordKey = (note, values) =>
  isWhiteKey(note) ? chordLabel(note, values) : 'a richer chord';

/** The styles of Beat Keys, in the order of its Beats control. */
const BEAT_STYLES = ['Hyperpop', 'Trap', 'House', 'Drum and bass', 'Chip'];
/** The first octave of Beat Keys: the main beat of each style is on the black keys. */
const STYLE_ON_BLACK_KEY = { 1: 0, 3: 1, 6: 2, 8: 3, 10: 4 };
const SHARED_BEATS = { 7: 'Jersey bounce', 9: 'Garage two-step', 11: 'Latin bounce' };
/** The second octave changes the beat while a key is held. */
const BEAT_MOVES = [
  { label: 'Fill', description: 'a fill' },
  { label: 'Tom', description: 'a tom fill' },
  { label: 'Roll', description: 'a snare roll' },
  { label: 'Hat', description: 'a hat roll' },
  { label: 'Kick', description: 'kick only' },
  { label: 'No kick', description: 'no kick' },
  { label: '', description: 'no snare' },
  { label: 'Hats', description: 'hats only' },
  { label: '2x', description: 'double time' },
  { label: 'Half', description: 'half time' },
  { label: 'Clap', description: 'claps on top' },
  { label: 'Stop', description: 'a stop' },
];
const FIRST_BEAT_NOTE = 60;
const FIRST_MOVE_NOTE = 72;
const LAST_MOVE_NOTE = 83;

const isSingleDrum = (note) => note < FIRST_BEAT_NOTE || note > LAST_MOVE_NOTE;

function beatKeyLabel(note) {
  if (isSingleDrum(note)) return isWhiteKey(note) ? 'Drum' : '';
  if (note >= FIRST_MOVE_NOTE) return BEAT_MOVES[note - FIRST_MOVE_NOTE].label;
  const place = WHITE_KEYS.indexOf(note - FIRST_BEAT_NOTE);
  return place < 0 ? '' : `${place + 1}`;
}

function describeBeatKey(note, [style]) {
  if (isSingleDrum(note)) return 'a single drum';
  if (note >= FIRST_MOVE_NOTE) return BEAT_MOVES[note - FIRST_MOVE_NOTE].description;
  const step = note - FIRST_BEAT_NOTE;
  if (SHARED_BEATS[step]) return `the ${SHARED_BEATS[step]} beat`;
  if (isWhiteKey(note)) return `${BEAT_STYLES[style]} beat ${WHITE_KEYS.indexOf(step) + 1}`;
  // The chosen style's main beat is already on the first key.
  const otherStyle = STYLE_ON_BLACK_KEY[step];
  return otherStyle === style ? 'a lazy beat' : `the ${BEAT_STYLES[otherStyle]} beat`;
}

/** The names of the notes, on the white keys only. */
const noteLabel = (note) => (isWhiteKey(note) ? noteName(note) : '');

export const INSTRUMENT_LAYOUTS = {
  'Easy Chords': {
    mainControls: [0, 1, 2],
    firstNote: 60,
    level: 0.7,
    example: [
      [0, 3.8, 60, 0.8],
      [4, 3.8, 69, 0.8],
      [8, 3.8, 65, 0.8],
      [12, 3.8, 67, 0.8],
    ],
    hint: 'Press any key. One finger plays a whole chord.',
    keyLabel: chordLabel,
    describeKey: describeChordKey,
  },
  'Beat Keys': {
    mainControls: [0, 1, 2],
    firstNote: 60,
    level: 0.7,
    hint: 'Hold a numbered key for a beat. Hold another key with it to change the beat.',
    keyLabel: beatKeyLabel,
    describeKey: describeBeatKey,
  },
  'Vowel Chops': {
    mainControls: [0, 1, 4],
    firstNote: 60,
    level: 0.9,
    hint: 'Press any key. Each new note sings the next vowel.',
    keyLabel: noteLabel,
    describeKey: noteName,
  },
  'Sample Keys': {
    mainControls: [0, 1, 2],
    firstNote: 60,
    level: 0.9,
    hint: 'Press any key, then change Length to hear the difference.',
    keyLabel: noteLabel,
    describeKey: noteName,
  },
};
