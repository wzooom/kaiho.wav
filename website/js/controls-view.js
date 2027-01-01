// The controls of the current plugin, drawn from the parameter list in its sound code.
import { byId, escapeHtml } from './dom.js';
import { shownControls } from './plugin-setups.js';
import { currentValues } from './settings.js';
import { currentPlugin } from './state.js';

const SLIDER_STEPS = 1000;

const controls = byId('controls');
const opener = byId('opener');

/** The skew gives the small values of a control more of the slider. */
const sliderToValue = ({ min, max, skew }, position) =>
  min + (max - min) * (position / SLIDER_STEPS) ** skew;
const valueToSlider = ({ min, max, skew }, value) =>
  ((value - min) / (max - min)) ** (1 / skew) * SLIDER_STEPS;

const valueText = ({ unit }, value) => `${Math.round(value)}${unit === '%' ? '' : ' '}${unit}`;

export function showControls() {
  const { params } = currentPlugin();
  const { main, others } = shownControls(currentPlugin());
  byId('set').innerHTML = [
    ...main.map((index) => controlMarkup(params[index], index)),
    ...others.map((index) => controlMarkup(params[index], index, 'other')),
  ].join('');
  opener.hidden = !others.length;
}

const controlMarkup = (parameter, index, kind = 'main') => `
  <label class="${kind} ${parameter.kind}" for="par${index}" title="${escapeHtml(parameter.help)}">
    <span>${escapeHtml(parameter.name)}</span>
    ${inputMarkup(parameter, index)}
  </label>`;

function inputMarkup(parameter, index) {
  const id = `par${index}`;
  const value = currentValues()[index];
  if (parameter.kind === 'choice') {
    const options = parameter.choices.map((choice, choiceIndex) => {
      const selected = choiceIndex === Math.round(value) ? ' selected' : '';
      return `<option value="${choiceIndex}"${selected}>${escapeHtml(choice)}</option>`;
    });
    return `<select id="${id}">${options.join('')}</select>`;
  }
  if (parameter.kind === 'switch') {
    return `<input type="checkbox" id="${id}" ${value >= 0.5 ? 'checked' : ''}>`;
  }
  return `
    <output id="o${index}" for="${id}" aria-live="off">${valueText(parameter, value)}</output>
    <input type="range" id="${id}" min="0" max="${SLIDER_STEPS}"
      value="${valueToSlider(parameter, value)}" aria-valuetext="${valueText(parameter, value)}">`;
}

/** Updates the number beside a slider that is being moved. */
export function showChangedSettings(index) {
  const parameter = currentPlugin().params[index];
  if (parameter.kind !== 'knob') return;
  const text = valueText(parameter, currentValues()[index]);
  byId(`o${index}`).textContent = text;
  byId(`par${index}`).setAttribute('aria-valuetext', text);
}

function readInput(parameter, input) {
  if (parameter.kind === 'choice') return Number(input.value);
  if (parameter.kind === 'switch') return Number(input.checked);
  return sliderToValue(parameter, input.value);
}

/** Calls onChange with the place of a control and its new value. */
export function setUpControlsView(onChange) {
  controls.addEventListener('input', ({ target: input }) => {
    const index = Number(input.id.replace('par', ''));
    const parameter = currentPlugin().params[index];
    onChange(index, readInput(parameter, input));
    // Give the computer keys back to the keyboard.
    if (parameter.kind === 'choice') input.blur();
  });
  opener.addEventListener('click', () => {
    const isOpen = controls.classList.toggle('open');
    opener.setAttribute('aria-expanded', isOpen);
    opener.textContent = isOpen ? 'Fewer controls' : 'All controls';
  });
}
