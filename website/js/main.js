import { startAnimation } from './animation.js';
import { changeSetting, setUpControls, showEverything, showTitle } from './controls.js';
import { setUpControlsView } from './controls-view.js';
import { setUpCopyPath } from './copy-path.js';
import { drawCredits } from './credits.js';
import { byId } from './dom.js';
import { watchInstallerPiece } from './installer-piece.js';
import { setUpKeyboard } from './keyboard.js';
import { setUpPicker } from './picker.js';
import { drawTabs } from './player-view.js';
import { restoreChoices, saveChoices, whenChoicesAreReady } from './saved-choices.js';
import { setUpPlayer } from './sound/player.js';
import { setUpMouseTrail } from './sparkles.js';
import { layOutHero, watchHeroSize } from './star/hero-layout.js';
import { setUpStarInput } from './star/star-input.js';
import { state } from './state.js';
import { drawPaletteMenu } from './theme.js';

drawTabs();
drawPaletteMenu();
drawCredits();

setUpPlayer();
setUpControls();
setUpControlsView(changeSetting);
setUpKeyboard();
setUpPicker(saveChoices);
setUpCopyPath();
setUpStarInput();
setUpMouseTrail();
watchHeroSize();
watchInstallerPiece();

whenChoicesAreReady((savedChoices) => {
  restoreChoices(savedChoices);
  byId(`h${state.paletteIndex}`).checked = true;
  showEverything();
  showTitle();
  // The title and menu change size once their fonts arrive.
  document.fonts?.ready.then(layOutHero);
  startAnimation();
});
