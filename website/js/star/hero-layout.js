// Fits the title and the star into the room above the player.
import { byId } from '../dom.js';
import { resizeBackground, resizeTitle } from './star-renderer.js';

const NARROW_SCREEN = 640;
const GAP_ABOVE_PLAYER = 20;
/** So that the two words of a name pass each other, as a part of the width. */
const WIDEST_WORD = 0.56;
/** As parts of the size of the title. */
const LETTER_HEIGHT = 0.68;
const HEIGHT_WITH_TAIL = 0.86;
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
  /** The line of text about the plugin. The title never covers it. */
  text: { left: 0, top: 0, right: 0, bottom: 0 },
  menuBottom: 0,
  /** The top of the player, where the drawings end. */
  playerTop: 0,
  isVisible: true,
};

/** Set by layOutHero until the canvases have their new sizes. */
let hasNewSize = false;

/** Changing the size of a canvas empties it, so call this right before drawing. */
export function resizeCanvases() {
  if (!hasNewSize) return;
  hasNewSize = false;
  resizeBackground();
  resizeTitle(heroLayout.width, heroLayout.height);
}

export function layOutHero() {
  const width = hero.clientWidth;
  const height = hero.clientHeight;
  const isNarrow = width <= NARROW_SCREEN;
  const playerHeight = player.offsetHeight + GAP_ABOVE_PLAYER;
  hero.style.setProperty('--dock', `${playerHeight}px`);

  const top = menu.offsetHeight - 8;
  const textHeight = isNarrow ? TEXT_HEIGHT_ON_NARROW_SCREEN : 0;
  const starRoom = height - playerHeight - top - textHeight;
  title.style.fontSize = `${titleSize(width, height, playerHeight, isNarrow)}px`;

  heroLayout.width = width;
  heroLayout.height = height;
  heroLayout.starX = width * (isNarrow ? 0.52 : 0.5);
  heroLayout.starY = top + starRoom / 2;
  heroLayout.starRadius = Math.min(width * (isNarrow ? 0.42 : 0.36), starRoom * 0.46);
  heroLayout.menuBottom = menu.offsetHeight;
  heroLayout.playerTop = player.offsetTop;
  const { offsetLeft: left, offsetTop: textTop } = introduction;
  heroLayout.text = {
    left,
    top: textTop,
    right: left + introduction.offsetWidth,
    bottom: textTop + introduction.offsetHeight,
  };
  hasNewSize = true;
}

/** The title shrinks before a long name gets too wide, or reaches the player or the text. */
function titleSize(width, height, playerHeight, isNarrow) {
  title.style.fontSize = '100px';
  const widest = Math.max(...[...title.children].map((word) => word.offsetWidth)) / 100;
  const widthLimit = Math.min(width * 0.37, (width * 0.9) / widest);
  if (isNarrow) return widthLimit;

  // The first word is at the top left. The second is at the bottom right, under the text.
  const playerTop = height - playerHeight;
  const introductionBottom = introduction.offsetTop + introduction.offsetHeight;
  return Math.min(
    width * 0.31,
    (width * WIDEST_WORD) / widest,
    (playerTop - title.firstElementChild.offsetTop - GAP_ABOVE_PLAYER) / HEIGHT_WITH_TAIL,
    (playerTop - introductionBottom - GAP_ABOVE_PLAYER * 2) / LETTER_HEIGHT,
  );
}

export function watchHeroSize() {
  const sizes = new ResizeObserver(layOutHero);
  sizes.observe(hero);
  sizes.observe(player);
  addEventListener('resize', layOutHero);
  new IntersectionObserver(([entry]) => {
    heroLayout.isVisible = entry.isIntersecting;
  }).observe(hero);
}
