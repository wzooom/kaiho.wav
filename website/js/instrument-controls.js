// The controls of an instrument, drawn from the parameter list in its sound code.
import { byId, escapeHtml } from './dom.js';
import { drawKeyboard, resetKeyboard } from './keyboard.js';
import { saveChoices } from './saved-choices.js';
import {
  currentInstrument,
  currentLayout,
  currentValues,
  setParameter,
} from './sound/instrument.js';
import { isInstrumentChosen } from './state.js';

const SLIDER_STEPS = 1000;
/** Visitors already have a volume control, so the plugin's own one is not shown. */
const HIDDEN_CONTROL = 'Output';

const player = document.querySelector('.dock');
const mainControls = byId('set');
const otherControls = byId('more');

/** The skew gives the small values of a control more of the slider. */
const sliderToValue = ({ min, max, skew }, position) =>
  min + (max - min) * (position / SLIDER_STEPS) ** skew;
const valueToSlider = ({ min, max, skew }, value) =>
  ((value - min) / (max - min)) ** (1 / skew) * SLIDER_STEPS;

const valueText = ({ unit }, value) => `${Math.round(value)} ${unit}`;
const openerText = (isOpen) => (isOpen ? 'Fewer controls' : 'All controls');

/** Switches the player between its effect and instrument layouts, and draws the instrument. */
export function showInstrument() {
  player.classList.toggle('plays', isInstrumentChosen());
  if (!isInstrumentChosen()) return;

  const { params } = currentInstrument();
  const layout = currentLayout();
  const isOpen = player.classList.contains('open');
  mainControls.innerHTML = `
    ${layout.mainControls.map((index) => mainControl(params[index], index)).join('')}
    <button id="opener" aria-expanded="${isOpen}" aria-controls="more">${openerText(isOpen)}</button>`;
  otherControls.innerHTML = params
    .map((parameter, index) => {
      const isShownElsewhere = layout.mainControls.includes(index);
      if (isShownElsewhere || parameter.name === HIDDEN_CONTROL) return '';
      return otherControl(parameter, index);
    })
    .join('');
  resetKeyboard();
}

const mainControl = (parameter, index) => `
  <label for="par${index}" title="${escapeHtml(parameter.help)}">
    <span>${escapeHtml(parameter.name)}</span>
    ${controlInput(parameter, index)}
  </label>`;

const otherControl = (parameter, index) => `
  <label for="par${index}">
    <span>${escapeHtml(parameter.name)}</span>
    ${controlInput(parameter, index)}
    <small>${escapeHtml(parameter.help)}</small>
  </label>`;

function controlInput(parameter, index) {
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
    <output id="o${index}">${valueText(parameter, value)}</output>
    <input type="range" id="${id}" min="0" max="${SLIDER_STEPS}" value="${valueToSlider(parameter, value)}">`;
}

function readInput(parameter, input) {
  if (parameter.kind === 'choice') return Number(input.value);
  if (parameter.kind === 'switch') return Number(input.checked);
  return sliderToValue(parameter, input.value);
}

function changeParameter({ target: input }) {
  const index = Number(input.id.replace('par', ''));
  const parameter = currentInstrument().params[index];
  const value = readInput(parameter, input);
  setParameter(index, value);
  if (parameter.kind === 'knob') byId(`o${index}`).textContent = valueText(parameter, value);
  // Choices such as key, scale and style change what the keys play.
  else if (parameter.mine || parameter.kind === 'choice') drawKeyboard();
  // Give the computer keys back to the keyboard.
  if (parameter.kind === 'choice') input.blur();
  saveChoices();
}

function toggleOtherControls(event) {
  if (event.target.id !== 'opener') return;
  const isOpen = player.classList.toggle('open');
  event.target.setAttribute('aria-expanded', isOpen);
  event.target.textContent = openerText(isOpen);
}

export function setUpInstrumentControls() {
  mainControls.addEventListener('input', changeParameter);
  otherControls.addEventListener('input', changeParameter);
  mainControls.addEventListener('click', toggleOtherControls);
}
