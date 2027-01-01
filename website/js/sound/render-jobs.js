// One job for render-loop.js: a plugin, a sound and the values of the controls. Used by
// render-worker.js, and by the page itself if it can't have a worker.
import { catchNotes, loadPlugin, renderLoop } from './render-loop.js';

const plugins = new Map();

/** Resolves to what renderLoop or catchNotes returns. The code is a plugin's .wasm. */
export async function runJob({ file, code, sound, values, previewValues, highestTrim }) {
  if (!plugins.has(file)) plugins.set(file, loadPlugin(code));
  const plugin = await plugins.get(file);
  if (previewValues) return catchNotes(plugin, sound, values, previewValues);
  return renderLoop(plugin, sound, values, highestTrim);
}
