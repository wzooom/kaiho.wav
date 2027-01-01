// The drawing in the player, all from real measurements: the clip as hollow bars, the same clip
// through the effect as solid ones, and under it the notes that Note Catcher has caught.
import { byId, prepareCanvas } from './dom.js';
import { noteName } from './sound/music.js';
import { isPlayWanted, loopPosition, loopsPlayed } from './sound/player.js';
import { currentRendering } from './sound/renderings.js';
import {
  currentPalette,
  currentSound,
  isCatcherChosen,
  isEffectHeard,
  isInstrumentChosen,
} from './state.js';

const BAR_SPACING = 7;
const BAR_WIDTH = 5;
const OUTLINE = 1.5;
const SHORTEST_BAR = 4;
/** The clip behind its solid version. */
const FAINT = 0.45;
const MARK_SIZE = 11;

/** The lane always shows at least this many semitones, so small steps look small. */
const FEWEST_SEMITONES = 12;
const ROOM_AROUND_NOTES = 2;
const THICKEST_NOTE = 13;
const BEATS_PER_BAR = 4;

const scope = byId('scope');
const lane = byId('lane');
const laneText = byId('caught');

/** The sound whose notes were all caught, so that they stay there after stopping. */
let caughtSound = null;
let shownText = '';

const loudestPeak = (peaks) => Math.max(...peaks, 0.01);

/** How loud what is heard is at a position in the loop, and the loudest it gets. */
export function heardLoudness(position) {
  const { peaks } = currentSound();
  const heard = heardPeaks();
  return heard[placeIn(heard, position)] / loudestPeak(peaks);
}

const placeIn = (peaks, position) =>
  Math.min(peaks.length - 1, Math.floor(position * peaks.length));

/** Until the effect has been measured, its bars are those of the clip. */
function heardPeaks() {
  const { peaks } = currentSound();
  const rendering = isEffectHeard() && currentRendering();
  return rendering ? rendering.heardPeaks : peaks;
}

/** Draws the clip, with a mark at the position in its loop from 0 to 1. */
export function drawScope(position) {
  if (isInstrumentChosen()) return;
  const context = prepareCanvas(scope);
  const { clientWidth: width, clientHeight: height } = scope;
  const { ink } = currentPalette();
  const { peaks } = currentSound();
  const loudest = loudestPeak(peaks);
  const heard = heardPeaks();
  const isSolid = isEffectHeard();
  const barHeight = (bars, x) =>
    Math.max(SHORTEST_BAR, Math.min(1, bars[placeIn(bars, x / width)] / loudest) * (height - 4));

  context.fillStyle = ink;
  context.strokeStyle = ink;
  context.lineWidth = OUTLINE;
  for (let x = 1; x + BAR_WIDTH < width; x += BAR_SPACING) {
    const original = barHeight(peaks, x);
    context.globalAlpha = isSolid ? FAINT : 1;
    context.strokeRect(x, (height - original) / 2, BAR_WIDTH - OUTLINE, original);
    if (!isSolid) continue;
    const tall = barHeight(heard, x);
    context.globalAlpha = 1;
    context.fillRect(x - OUTLINE / 2, (height - tall) / 2, BAR_WIDTH, tall);
  }
  context.globalAlpha = 1;
  drawMark(context, position * width, height);
}

/** A line with a diamond on it. */
function drawMark(context, x, height) {
  const { ink, vivid } = currentPalette();
  context.fillStyle = ink;
  context.fillRect(x - 1.5, 0, 3, height);
  context.save();
  context.translate(x, height / 2);
  context.rotate(Math.PI / 4);
  context.fillRect(-MARK_SIZE, -MARK_SIZE, MARK_SIZE * 2, MARK_SIZE * 2);
  context.fillStyle = isEffectHeard() ? vivid[1] : '#fff';
  context.fillRect(-MARK_SIZE / 2, -MARK_SIZE / 2, MARK_SIZE, MARK_SIZE);
  context.restore();
}

/** Draws the notes caught so far. In the first loop each one grows as the clip passes it. */
export function drawLane() {
  if (!isCatcherChosen()) return;
  const context = prepareCanvas(lane);
  const { clientWidth: width, clientHeight: height } = lane;
  const { beats } = currentSound();
  const notes = currentRendering()?.notes ?? [];
  const loops = loopsPlayed();
  const isPlaying = loops > 0;
  const beatNow = loopPosition() * beats;
  if (loops >= 1) caughtSound = currentSound();
  let caughtUntil = isPlaying ? beatNow : 0;
  if (caughtSound === currentSound()) caughtUntil = beats;

  drawGrid(context, width, height, beats);
  const caught = notes.filter(({ start }) => start < caughtUntil);
  const places = notePlaces(notes, height);
  for (const note of caught) {
    const end = Math.min(note.start + note.length, caughtUntil);
    const isSounding = isPlaying && beatNow >= note.start && beatNow < note.start + note.length;
    drawNote(context, note, {
      x: (note.start / beats) * width,
      width: ((end - note.start) / beats) * width,
      isSounding,
      ...places(note.note),
    });
  }
  if (isPlaying) drawMark(context, (beatNow / beats) * width, height);
  showLaneText(caught);
}

function drawGrid(context, width, height, beats) {
  context.fillStyle = currentPalette().ink;
  for (let beat = 0; beat <= beats; beat++) {
    context.globalAlpha = beat % BEATS_PER_BAR ? 0.14 : 0.4;
    context.fillRect(Math.min(width - 1, (beat / beats) * width), 0, 1, height);
  }
  context.globalAlpha = 1;
}

/** Returns a function from a note to where it is from top to bottom. */
function notePlaces(notes, height) {
  const pitches = notes.map(({ note }) => note);
  const middle = (Math.max(...pitches) + Math.min(...pitches)) / 2;
  const range = Math.max(FEWEST_SEMITONES, Math.max(...pitches) - Math.min(...pitches));
  const row = height / (range + ROOM_AROUND_NOTES * 2);
  const tall = Math.min(THICKEST_NOTE, row * 1.7);
  return (note) => ({ y: height / 2 - (note - middle) * row - tall / 2, height: tall });
}

/** Solid when its sound is heard, and hollow when the switch is off. A harmony has the colour. */
function drawNote(context, { isHarmony }, { x, y, width, height, isSounding }) {
  const { ink, vivid } = currentPalette();
  const color = isHarmony || isSounding ? vivid[isHarmony ? 0 : 1] : ink;
  const wide = Math.max(3, width - 2);
  context.fillStyle = color;
  context.strokeStyle = color;
  context.lineWidth = 2;
  if (isEffectHeard()) context.fillRect(x + 1, y, wide, height);
  else context.strokeRect(x + 2, y + 1, Math.max(1, wide - 2), height - 2);
}

function showLaneText(caught) {
  const tune = caught.filter(({ isHarmony }) => !isHarmony);
  let text = 'Press play, and every note lands here as Note Catcher hears it.';
  if (caught.length) {
    const count = `${caught.length} ${caught.length === 1 ? 'note' : 'notes'} caught`;
    text = `${count}. Last one: ${noteName(tune.at(-1).note)}${octaveOf(tune.at(-1).note)}`;
  } else if (isPlayWanted()) {
    text = 'Listening';
  }
  if (text === shownText) return;
  shownText = text;
  laneText.textContent = text;
}

/** Middle C is C3 in GarageBand. */
const octaveOf = (note) => Math.floor(note / 12) - 2;
