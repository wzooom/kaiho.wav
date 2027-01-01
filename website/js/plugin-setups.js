// How each plugin is shown on the page. Every plugin in PLUGINS needs an entry here. PLUGINS is a
// global from plugins.js, which mkplugins.cjs generates, and SOUNDS one from sounds.js.
//   mainControls    the controls shown at once, most interesting first. The rest come with "All
//                   controls". Six fill the space.
//   hiddenControls  controls that make no sense on the page
//   hiddenPresets   presets that make no sense on the page
//   sounds          for an effect, what it can be tried on, by id. The first is there at the start.
//   hasKick         adds a kick on every beat after the plugin, for one that makes room for a kick
//   rateControl     the control for how often the sound dips, and timesPerBeat what each of its
//                   choices means, so that the drawings never flash too fast
//   catchesNotes    the plugin turns sound into notes, which the page draws and plays

/** Visitors already have a volume control, so a plugin's own one is never shown. */
const ALWAYS_HIDDEN = ['Output'];

const SETUPS = {
  Dotto: {
    mainControls: ['Depth', 'Rate', 'Release', 'Curve', 'Hold', 'Lows only'],
    // These are for following a real kick on another track, and there is only one track here.
    hiddenControls: ['Mode', 'Sensitivity', 'Link'],
    hiddenPresets: ['Everything Ducks', 'Follow the kick', "I'm the kick"],
    sounds: [
      'supersaw',
      'robot-lover',
      'ecstasy-x',
      'night-owl',
      'cherubs',
      'piano-chords',
      'bass-line',
    ],
    hasKick: true,
    rateControl: 'Rate',
    timesPerBeat: [0.25, 0.5, 1, 2, 3, 4],
  },
  'Half Speed': {
    mainControls: ['Cycle', 'Speed', 'Mix', 'Keep highs', 'Tone', 'Fade'],
    // The page has its own switch, and sends the tempo of each sound.
    hiddenControls: ['Half-time', 'Tempo source', 'Manual tempo'],
    sounds: ['beat', 'robot-lover', 'night-owl', 'piano-chords', 'cherubs', 'supersaw'],
  },
  'Robot Choir': {
    mainControls: ['Voice', 'Chord', 'Formant', 'Octave', 'Clarity', 'Mix'],
    sounds: ['voice-spoken', 'cherubs', 'sung-tune', 'hummed-tune', 'beat'],
  },
  Slowed: {
    mainControls: ['Amount', 'Reverb', 'Reverb length', 'Darkness', 'Wobble', 'Mode'],
    sounds: ['night-owl', 'cherubs', 'ecstasy-x', 'robot-lover', 'piano-chords', 'supersaw'],
  },
  'Note Catcher': {
    mainControls: [
      'Add harmony',
      'Snap to grid',
      'Octave',
      'Snap to key',
      'Shortest note',
      'Sensitivity',
    ],
    hiddenControls: ['Hold notes', 'Preview', 'Preview level'],
    // One note at a time, because that is what it can hear.
    sounds: ['sung-tune', 'hummed-tune', 'bass-line', 'lead-line', 'piano-scale'],
    catchesNotes: true,
  },
  'Easy Chords': {
    mainControls: ['Sound', 'Key', 'Scale', 'Chord size', 'Strum', 'Brightness'],
  },
  'Beat Keys': {
    mainControls: ['Beats', 'Kit', 'Energy', 'Swing', 'Pitch', 'Crunch'],
    hiddenControls: ['Tempo source', 'Manual tempo'],
  },
  'Vowel Chops': {
    mainControls: ['Vowels', 'Formant', 'Repeat', 'Glide', 'Breath', 'Crush'],
  },
  'Sample Keys': {
    mainControls: ['Sound', 'Length', 'Play', 'Octave', 'Glide', 'Crush'],
  },
};

/** One note at a time, for an instrument that makes the rest itself. Notes are
    [beat, length in beats, note, velocity]. */
const EASY_TUNES = [
  {
    title: 'Four single notes',
    bpm: 128,
    beats: 16,
    notes: [60, 69, 65, 67].map((note, index) => [index * 4, 3.8, note, 0.8]),
  },
  {
    title: 'Up and down the scale',
    bpm: 110,
    beats: 16,
    notes: [60, 62, 64, 65, 67, 69, 71, 72].map((note, index) => [index * 2, 1.8, note, 0.8]),
  },
  {
    title: 'A bouncy drop',
    bpm: 138,
    beats: 16,
    notes: [65, 67, 69, 64].flatMap((note, bar) =>
      [0, 0.75, 1.5, 2.5, 3.25].map((beat) => [bar * 4 + beat, 0.5, note, 0.85]),
    ),
  },
];

export const setupOf = ({ name }) => SETUPS[name];

/** The places in the plugin's list of its main controls, then of the others that are shown. */
export function shownControls(plugin) {
  const { mainControls, hiddenControls = [] } = setupOf(plugin);
  const hidden = [...ALWAYS_HIDDEN, ...hiddenControls];
  const names = plugin.params.map(({ name }) => name);
  const main = mainControls.map((name) => names.indexOf(name));
  const others = names.flatMap((name, index) =>
    main.includes(index) || hidden.includes(name) ? [] : [index],
  );
  return { main, others };
}

/** The places in the plugin's list of the presets that are shown. */
export function shownPresets(plugin) {
  const { hiddenPresets = [] } = setupOf(plugin);
  return plugin.presets.flatMap(({ name }, index) => (hiddenPresets.includes(name) ? [] : [index]));
}

/** What the plugin can be tried on: clips for an effect, tunes for an instrument. */
export function soundsFor(plugin) {
  if (plugin.type === 'instrument') return plugin.tunes.length ? plugin.tunes : EASY_TUNES;
  return setupOf(plugin).sounds.map((id) => SOUNDS.find((sound) => sound.id === id));
}
