// How each instrument's keyboard is laid out. An instrument in INSTRUMENTS needs an entry here.
//   mainControls  the parameters shown above the keyboard, by their place in the plugin's list
//   firstNote     the leftmost key, as a MIDI note
//   level         gain that matches the instrument's loudness to the clips
//   example       what the Play button plays: a note and the beat of the loop it starts on
//   exampleHold   how many beats each example note is held
//   hint          the line under the keyboard until a key is pressed
//   keyLabel      the text on a key, from its note and the current parameter values
import { noteName, WHITE_KEYS } from './music.js';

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

export const INSTRUMENT_LAYOUTS = {
  'Easy Chords': {
    mainControls: [0, 1, 2],
    firstNote: 60,
    level: 0.7,
    example: [
      { beat: 0, note: 60 },
      { beat: 4, note: 69 },
      { beat: 8, note: 65 },
      { beat: 12, note: 67 },
    ],
    exampleHold: 3.8,
    hint: 'Press any key. One finger plays a whole chord.',
    keyLabel: chordLabel,
  },
};
