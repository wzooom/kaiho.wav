// Runs an instrument's real sound code: WebAssembly in an audio worklet. Works for any plugin in
// INSTRUMENTS, a global from instruments.js, which mkinstruments.cjs generates.
//
// Ear safety: the plugin has its own limiter, and the page's level, ceiling and volume follow it.
import { currentDemo, currentPlugin } from '../state.js';
import { audio } from './audio-engine.js';
import { INSTRUMENT_LAYOUTS } from './instrument-layouts.js';

const LOAD_TIMEOUT_MS = 8000;
const METER_SAMPLES = 1024;

const loadingNodes = {};
const parameterValues = {};
const meterSamples = new Float32Array(METER_SAMPLES);
let meter = null;
let currentNode = null;

/** The notes the plugin is really playing, which can be more than the keys held down. */
export let soundingNotes = [];

export const currentInstrument = () => INSTRUMENTS[currentPlugin().name];
export const currentLayout = () => INSTRUMENT_LAYOUTS[currentPlugin().name];
export const exampleNotes = () => currentDemo().notes ?? currentLayout().example;

/** The leftmost key: the usual one, or the C below the demo's lowest note if that is lower. */
export function firstKeyboardNote() {
  const lowestNote = Math.min(...exampleNotes().map(([, , note]) => note));
  return Math.min(currentLayout().firstNote, lowestNote - (lowestNote % 12));
}

/** The value of every parameter, in the plugin's order. Kept when the visitor changes plugin. */
export function currentValues() {
  const { name } = currentPlugin();
  parameterValues[name] ??= INSTRUMENTS[name].params.map((parameter) => parameter.default);
  return parameterValues[name];
}

export function setParameter(index, value) {
  currentValues()[index] = value;
  sendToInstrument({ type: 'param', index, value });
}

/** A preset changes the sound, but leaves the visitor's own key and scale alone. */
export function applyPreset(demo) {
  const { params, presets } = currentInstrument();
  // A preset named after an artist has the plugin's own name for it in "about".
  const preset = presets.find(({ name }) => name === (demo.about || demo.preset));
  preset?.values.forEach((value, index) => {
    if (!params[index].mine) setParameter(index, value);
  });
  sendTempo();
}

/** Beats and repeats follow the demo's tempo. They start when a key is pressed. */
function sendTempo() {
  sendToInstrument({ type: 'transport', bpm: currentDemo().bpm, beat: 0, playing: false });
}

/** The messages are listed at the top of instruments/kaiho-worklet.js. */
export function sendToInstrument(message) {
  currentNode?.port.postMessage(message);
}

export function leaveInstrument() {
  currentNode = null;
}

/** Resolves once the current instrument can play. Call startAudio() first. */
export async function loadInstrument() {
  const { name } = currentPlugin();
  loadingNodes[name] ??= createNode(name).catch((error) => {
    loadingNodes[name] = null;
    throw error;
  });
  const node = await loadingNodes[name];
  const isStillChosen = currentPlugin().name === name;
  if (isStillChosen && currentNode !== node) useNode(node);
}

/** Its controls may have been changed while it was loading, or while another one was chosen. */
function useNode(node) {
  currentNode = node;
  currentValues().forEach((value, index) => sendToInstrument({ type: 'param', index, value }));
  sendTempo();
}

async function createNode(name) {
  const [wasm] = await Promise.all([
    fetchSoundCode(INSTRUMENTS[name].file),
    audio.context.audioWorklet.addModule('instruments/kaiho-worklet.js'),
  ]);
  const node = new AudioWorkletNode(audio.context, 'kaiho-plugin', {
    numberOfInputs: 0,
    numberOfOutputs: 1,
    outputChannelCount: [2],
    processorOptions: { wasm },
  });
  const level = audio.context.createGain();
  await waitUntilReady(node, name);

  level.gain.value = INSTRUMENT_LAYOUTS[name].level;
  meter ??= createMeter();
  node.connect(level);
  level.connect(audio.ceiling);
  level.connect(meter);
  return node;
}

async function fetchSoundCode(file) {
  const response = await fetch(`instruments/${file}.wasm`);
  if (!response.ok) throw Error(response.status);
  return response.arrayBuffer();
}

function waitUntilReady(node, name) {
  return new Promise((resolve, reject) => {
    const timeout = setTimeout(() => reject(Error('slow')), LOAD_TIMEOUT_MS);
    node.port.onmessage = ({ data: message }) => {
      if (message.type === 'ready') {
        clearTimeout(timeout);
        resolve();
      } else if (message.type === 'error') {
        clearTimeout(timeout);
        reject(Error(message.message));
      } else if (message.type === 'chord') {
        setSoundingNotes(message.notes);
      }
    };
    node.onprocessorerror = () => {
      loadingNodes[name] = null;
      reject(Error('stopped'));
    };
  });
}

function createMeter() {
  const analyser = audio.context.createAnalyser();
  analyser.fftSize = METER_SAMPLES;
  return analyser;
}

/** How loud the instrument is right now, from 0 to 1, for the star to move with. */
export function instrumentLoudness() {
  if (!meter) return 0;
  meter.getFloatTimeDomainData(meterSamples);
  let peak = 0;
  for (const sample of meterSamples) peak = Math.max(peak, Math.abs(sample));
  return Math.min(1, peak * 2.4);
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
