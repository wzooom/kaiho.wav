// Fits the title and the star into the room above the player.
import { byId } from '../dom.js';
import { drawLibraryWaveforms } from '../waveforms.js';
import { resizeStarCanvases } from './star-renderer.js';

const NARROW_SCREEN = 640;
const GAP_ABOVE_PLAYER = 20;
/** On a narrow screen the line of text sits between the star and the player. */
const TEXT_HEIGHT_ON_NARROW_SCREEN = 52;

const hero = byId('top');
const player = document.querySelector('.dock');
const menu = document.querySelector('nav');
const title = document.querySelector('.word');
const introduction = document.querySelector('.pitch');

/** In CSS pixels, from the top left of the hero. Only this file changes it. */
export const heroLayout = {
  width: 0,
  height: 0,
  starX: 0,
  starY: 0,
  starRadius: 1,
  isVisible: true,
};

export function layOutHero() {
  const width = hero.clientWidth;
  const height = hero.clientHeight;
  const isNarrow = width <= NARROW_SCREEN;
  const playerHeight = player.offsetHeight + GAP_ABOVE_PLAYER;
  hero.style.setProperty('--dock', `${playerHeight}px`);

  const top = menu.offsetHeight - 8;
  const textHeight = isNarrow ? TEXT_HEIGHT_ON_NARROW_SCREEN : 0;
  const starRoom = height - playerHeight - top - textHeight;
  title.style.fontSize = isNarrow ? '' : `${titleSize(width, height, playerHeight)}px`;

  heroLayout.width = width;
  heroLayout.height = height;
  heroLayout.starX = width * (isNarrow ? 0.52 : 0.5);
  heroLayout.starY = top + starRoom / 2;
  heroLayout.starRadius = Math.min(width * (isNarrow ? 0.42 : 0.36), starRoom * 0.46);
  resizeStarCanvases(width, height);
  drawLibraryWaveforms();
}

/** The title shrinks before it can reach the line of text under it. */
function titleSize(width, height, playerHeight) {
  const firstWordTop = title.firstElementChild.offsetTop;
  const introductionTop = height - playerHeight - 22 - introduction.offsetHeight;
  const roomForFirstWord = introductionTop - firstWordTop - 26;
  return Math.min(width * 0.31, height * 0.46, roomForFirstWord / 0.82);
}

export function watchHeroSize() {
  const sizes = new ResizeObserver(layOutHero);
  sizes.observe(hero);
  sizes.observe(player);
  new IntersectionObserver(([entry]) => {
    heroLayout.isVisible = entry.isIntersecting;
  }).observe(hero);
}
