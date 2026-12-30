// The button that copies the folder path in the install steps.
import { byId } from './dom.js';

const SHOW_RESULT_MS = 1800;

export function setUpCopyPath() {
  const button = byId('copy');
  button.addEventListener('click', async () => {
    button.textContent = await copyPath();
    setTimeout(() => {
      button.textContent = 'Copy path';
    }, SHOW_RESULT_MS);
  });
}

/** Returns what to tell the visitor. If copying isn't allowed, the path is selected instead. */
async function copyPath() {
  const path = byId('path');
  try {
    await navigator.clipboard.writeText(path.textContent);
    return 'Copied';
  } catch {
    getSelection().selectAllChildren(path);
    return 'Selected, press ⌘C';
  }
}
