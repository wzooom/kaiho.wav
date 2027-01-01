// The value of every control of every plugin, in the plugin's own order. They are kept when the
// visitor changes plugin. Only controls.js and saved-choices.js change them.
import { shownPresets } from './plugin-setups.js';
import { currentPlugin, currentPreset } from './state.js';

/** From each plugin's name to its values. */
const settings = new Map(PLUGINS.map((plugin) => [plugin.name, firstValues(plugin)]));

/** As the plugin opens: with its first preset. */
function firstValues(plugin) {
  const { values } = plugin.presets[shownPresets(plugin)[0]];
  return plugin.params.map((param, index) => (param.mine ? param.default : values[index]));
}

export const currentValues = () => settings.get(currentPlugin().name);
export const valuesOf = ({ name }) => settings.get(name);

export function setValue(index, value) {
  currentValues()[index] = value;
}

/** A preset leaves the visitor's own key and scale alone, like the plugin does. */
export function usePresetValues() {
  const { params } = currentPlugin();
  currentPreset().values.forEach((value, index) => {
    if (!params[index].mine) setValue(index, value);
  });
}

/** Whether the visitor has changed something since choosing the preset. */
export function isPresetChanged() {
  const { params } = currentPlugin();
  return currentPreset().values.some(
    (value, index) => !params[index].mine && currentValues()[index] !== value,
  );
}

/** Ignores saved values that don't fit the plugin as it is now. */
export function restoreValues(plugin, saved) {
  const values = valuesOf(plugin);
  if (!Array.isArray(saved) || saved.length !== values.length) return;
  plugin.params.forEach(({ min, max }, index) => {
    const value = saved[index];
    if (Number.isFinite(value) && value >= min && value <= max) values[index] = value;
  });
}
