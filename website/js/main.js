import { startAnimation } from './animation.js';
import { setUpControls } from './controls.js';
import { setUpCopyPath } from './copy-path.js';
import { byId } from './dom.js';
import { watchInstallerPiece } from './installer-piece.js';
import { setUpInstrumentControls, showInstrument } from './instrument-controls.js';
import { setUpKeyboard } from './keyboard.js';
import { drawLibrary, setUpLibrary } from './library.js';
import { setUpPicker } from './picker.js';
import { drawTabs, showPlayer } from './player-view.js';
import { restoreChoices, saveChoices, whenChoicesAreReady } from './saved-choices.js';
import { applyPreset } from './sound/instrument.js';
import { setUpPlayer } from './sound/player.js';
import { setUpMouseTrail } from './sparkles.js';
import { layOutHero, watchHeroSize } from './star/hero-layout.js';
import { setUpStarInput } from './star/star-input.js';
import { currentDemo, isInstrumentChosen, state } from './state.js';
import { drawPaletteMenu } from './theme.js';

drawTabs();
drawPaletteMenu();
drawLibrary();

setUpPlayer();
setUpControls();
setUpKeyboard();
setUpInstrumentControls();
setUpLibrary();
setUpPicker(saveChoices);
setUpCopyPath();
setUpStarInput();
setUpMouseTrail();
watchHeroSize();
watchInstallerPiece();

whenChoicesAreReady((savedChoices) => {
  restoreChoices(savedChoices);
  byId(`h${state.paletteIndex}`).checked = true;
  if (isInstrumentChosen()) applyPreset(currentDemo());
  showPlayer();
  showInstrument();
  layOutHero();
  // The title and menu change size once their fonts arrive.
  document.fonts?.ready.then(layOutHero);
  startAnimation();
});
