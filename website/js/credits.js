// SOUNDS is a global from sounds.js, which mksounds.py generates.
import { byId, escapeHtml } from './dom.js';

/** Who made the song or samples in a clip, with links to them and to the licence. */
export function creditMarkup({ credit, url, licence }) {
  if (!credit || credit.startsWith('Made for')) return 'Made for this site';
  const author = url
    ? `<a href="${escapeHtml(url)}">${escapeHtml(credit)}</a>`
    : escapeHtml(credit);
  const terms = licenceUrl(licence);
  if (!terms) return `${author}, ${escapeHtml(licence)}`;
  return `${author}, <a href="${terms}">${escapeHtml(licence)}</a>`;
}

/** Licences are written like "CC-BY 4.0" or "CC0 1.0". Public domain has no terms to link to. */
function licenceUrl(licence) {
  if (licence.startsWith('CC-BY')) {
    const version = licence.split(' ')[1];
    return `https://creativecommons.org/licenses/by/${version}/`;
  }
  if (licence.startsWith('CC0')) return 'https://creativecommons.org/publicdomain/zero/1.0/';
  return '';
}

/** Everyone whose sounds the page plays, near the bottom of it. */
export function drawCredits() {
  const credits = SOUNDS.filter((sound) => sound.url).map(creditMarkup);
  byId('songs').innerHTML = [...new Set(credits)].map((credit) => `<li>${credit}</li>`).join('');
}
