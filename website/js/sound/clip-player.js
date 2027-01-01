// Plays a clip in a loop, untouched and through the effect at the same time, so switching is
// instant. The effect runs live, so its controls can be turned while it plays.
//
// Ear safety: an effect only starts once its loudness with these settings is known, and its level
// makes it no louder than the clip. While a control is being turned, the level never goes up.
import { setupOf } from '../plugin-setups.js';
import { currentValues } from '../settings.js';
import { currentPlugin, currentSound } from '../state.js';
import { audio, crossfadeEffect } from './audio-engine.js';
import { bufferFrom, loadClip, loadKicks } from './files.js';
import { loadPluginNode } from './plugin-node.js';
import { currentRendering, isRenderingCurrent, renderEffect } from './renderings.js';

/** Long enough for the effect to hear about it too. */
const START_DELAY_SECONDS = 0.1;
const FADE_IN_SECONDS = 0.12;
const FADE_OUT_SECONDS = 0.02;
/** Long enough for the fade out to finish before the clips stop. */
const STOP_DELAY_SECONDS = 0.15;
/** Lets the last clip fade out before the next one starts. */
const SHORTEST_LOAD_MS = 120;
const LEVEL_FADE_SECONDS = 0.05;
/** Makes room for the kick. */
const LEVEL_WITH_KICK = 0.8;

/** What is playing, as { source, level }. */
let loops = [];
let startTime = 0;
/** The effect that is running live, as { node, level }. */
let liveEffect = null;
/** The level it is fading to. */
let wantedLevel = 1;
/** For Note Catcher instead, the loop of the clip with its notes. */
let caughtLoop = null;

/** Resolves to a function that starts the clip and returns the time its loop starts. */
export async function prepareClip() {
  const plugin = currentPlugin();
  const sound = currentSound();
  const { hasKick, catchesNotes } = setupOf(plugin);
  const [clip, kicks, effect] = await Promise.all([
    loadClip(sound),
    hasKick ? loadKicks(sound) : null,
    catchesNotes ? null : loadPluginNode(),
    new Promise((resolve) => setTimeout(resolve, SHORTEST_LOAD_MS)),
  ]);
  // Last, because the controls may have been turned while the files were loading.
  while (currentPlugin() === plugin && currentSound() === sound && !isRenderingCurrent()) {
    await renderEffect();
  }
  return () => startClip({ clip, kicks, effect, bpm: sound.bpm });
}

function startClip({ clip, kicks, effect, bpm }) {
  crossfadeEffect(0);
  const now = audio.context.currentTime;
  startTime = now + START_DELAY_SECONDS;

  const original = startLoop(clip, kicks ? LEVEL_WITH_KICK : 1);
  original.level.connect(audio.withoutEffect);
  if (kicks) startLoop(kicks, 1).level.connect(audio.clips);
  if (effect) {
    original.level.connect(effect.node);
    wantedLevel = currentRendering().trim;
    effect.level.gain.value = wantedLevel;
    liveEffect = effect;
    sendToEffect({ type: 'start', values: [...currentValues()], bpm, time: startTime });
  } else {
    playCaughtNotes();
  }

  const fade = audio.clips.gain;
  fade.cancelScheduledValues(now);
  fade.setValueAtTime(0, now);
  fade.setTargetAtTime(1, startTime, FADE_IN_SECONDS);
  return startTime;
}

/** Starts a buffer over and over, in step with the others, into a level of its own. */
function startLoop(buffer, gain) {
  const { context } = audio;
  const source = context.createBufferSource();
  const level = context.createGain();
  source.buffer = buffer;
  source.loop = true;
  level.gain.value = gain;
  source.connect(level);
  const late = Math.max(0, context.currentTime - startTime);
  source.start(Math.max(startTime, context.currentTime), late % buffer.duration);
  source.onended = () => level.disconnect();
  const loop = { source, level };
  loops.push(loop);
  return loop;
}

const sendToEffect = (message) => liveEffect?.node.port.postMessage(message);

/** Plays the clip with the notes that were caught last, in place of the ones before. */
function playCaughtNotes() {
  const { channels, trim } = currentRendering();
  const now = audio.context.currentTime;
  const next = startLoop(bufferFrom(channels), 0);
  next.level.connect(audio.withEffect);
  next.level.gain.setTargetAtTime(trim, now, LEVEL_FADE_SECONDS / 3);
  if (caughtLoop) {
    const { source, level } = caughtLoop;
    level.gain.setTargetAtTime(0, now, LEVEL_FADE_SECONDS / 3);
    source.stop(now + STOP_DELAY_SECONDS);
    loops = loops.filter((loop) => loop !== caughtLoop);
  }
  caughtLoop = next;
}

/** Call this when a control is turned while a clip plays. */
export function changeEffect(index, value) {
  sendToEffect({ type: 'param', index, value });
  if (liveEffect) fadeEffectLevel(Math.min(1, wantedLevel));
}

/** Call this after every rendering while a clip plays. */
export function followRendering() {
  if (!currentRendering()) return;
  if (caughtLoop) playCaughtNotes();
  else if (liveEffect) {
    const { trim } = currentRendering();
    // The controls may have moved on since, and then it can only ask for less.
    fadeEffectLevel(isRenderingCurrent() ? trim : Math.min(trim, wantedLevel));
  }
}

function fadeEffectLevel(level) {
  wantedLevel = level;
  const { gain } = liveEffect.level;
  gain.setTargetAtTime(level, audio.context.currentTime, LEVEL_FADE_SECONDS / 3);
}

export function stopClip() {
  if (!loops.length) return;
  const now = audio.context.currentTime;
  audio.clips.gain.cancelScheduledValues(now);
  audio.clips.gain.setTargetAtTime(0, now, FADE_OUT_SECONDS);
  for (const { source } of loops) source.stop(now + STOP_DELAY_SECONDS);
  sendToEffect({ type: 'sleep', time: now + STOP_DELAY_SECONDS });
  loops = [];
  liveEffect = null;
  caughtLoop = null;
}
