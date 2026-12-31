// Notes are MIDI numbers: 60 is middle C, and each step is one semitone.

const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
/** The white keys, in semitones above C. */
export const WHITE_KEYS = [0, 2, 4, 5, 7, 9, 11];

export const noteName = (note) => NOTE_NAMES[note % 12];
export const isWhiteKey = (note) => WHITE_KEYS.includes(note % 12);
export const noteFrequency = (note) => 440 * 2 ** ((note - 69) / 12);

/** How hard every key is pressed, from 0 to 1. */
export const NOTE_VELOCITY = 0.8;
