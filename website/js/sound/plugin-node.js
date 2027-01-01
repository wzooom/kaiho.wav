// Runs a plugin's real sound code: WebAssembly in an audio worklet, one for each plugin that has
// been used. An instrument makes its own sound. An effect is sent the clip by clip-player.js.
//
// Ear safety: the plugin has its own limiter, and the page's level, ceiling and volume follow it.
import { KEYBOARD_LAYOUTS } from '../keyboard-layouts.js';
import { currentValues } from '../settings.js';
import { currentPlugin, currentSound, isInstrumentChosen } from '../state.js';
import { audio } from './audio-engine.js';
import { loadSoundCode } from './files.js';

const LOAD_TIMEOUT_MS = 8000;
const METER_SAMPLES = 1024;

const loadingNodes = {};
const meterSamples = new Float32Array(METER_SAMPLES);
let meter = null;
let current = null;
let notesListener = () => {};

/** Runs with the notes the plugin is really playing, which can be more than the keys held down. */
export function onPluginNotes(listener) {
  notesListener = listener;
}

/** The messages are listed at the top of plugins/kaiho-worklet.js. */
export function sendToPlugin(message) {
  current?.node.port.postMessage(message);
}

export function leavePlugin() {
  current = null;
}

/** Beats and repeats follow the tune's tempo. They start when a key is pressed. */
export function sendTempo() {
  sendToPlugin({ type: 'transport', bpm: currentSound().bpm, beat: 0, playing: false });
}

/**
 * Resolves to { node, level } once the current plugin can play. The level is a gain after it. Call
 * startAudio() first.
 */
export async function loadPluginNode() {
  const plugin = currentPlugin();
  const { name } = plugin;
  loadingNodes[name] ??= createNode(plugin).catch((error) => {
    loadingNodes[name] = null;
    throw error;
  });
  const loaded = await loadingNodes[name];
  const isStillChosen = currentPlugin().name === name;
  if (isStillChosen && current !== loaded) usePlugin(loaded);
  return loaded;
}

/** Its controls may have been changed while it was loading, or while another one was chosen. */
function usePlugin(loaded) {
  current = loaded;
  if (!isInstrumentChosen()) return; // An effect gets its settings each time a clip starts.
  currentValues().forEach((value, index) => sendToPlugin({ type: 'param', index, value }));
  sendTempo();
}

async function createNode({ name, type, file }) {
  const [wasm] = await Promise.all([
    loadSoundCode(file),
    audio.context.audioWorklet.addModule('plugins/kaiho-worklet.js'),
  ]);
  const isInstrument = type === 'instrument';
  const node = new AudioWorkletNode(audio.context, 'kaiho-plugin', {
    numberOfInputs: isInstrument ? 0 : 1,
    numberOfOutputs: 1,
    outputChannelCount: [2],
    processorOptions: { wasm },
  });
  const level = audio.context.createGain();
  await waitUntilReady(node, name);

  node.connect(level);
  if (isInstrument) {
    level.gain.value = KEYBOARD_LAYOUTS[name].level;
    meter ??= createMeter();
    level.connect(audio.ceiling);
    level.connect(meter);
  } else {
    level.connect(audio.withEffect);
  }
  return { node, level };
}

function waitUntilReady(node, name) {
  return new Promise((resolve, reject) => {
    const timeout = setTimeout(() => reject(Error('slow')), LOAD_TIMEOUT_MS);
    node.port.onmessage = ({ data: message }) => {
      if (message.type === 'ready') {
        clearTimeout(timeout);
        resolve();
      } else if (message.type === 'chord') {
        notesListener(message.notes);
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
