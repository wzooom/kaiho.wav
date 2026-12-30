/* The "Take what you want" section: choose any plugins and get them in one installer.
   setupPicker(plugins, onChange) draws the list. It returns get and set, which read and restore the chosen names. */
function setupPicker(plugins, onChange) {
  const byId = id => document.getElementById(id);
  const list = byId('picks');
  const selectAll = byId('every');
  const button = byId('take');
  const message = byId('told');
  const addButtons = [...document.querySelectorAll('[data-add]')];
  const downloadsOpen = plugins.every(plugin => DOWNLOADS[plugin.name]);
  const boxes = plugins.map(addRow);
  let downloading = false;

  const count = n => (n === 1 ? '1 plugin' : `${n} plugins`);
  const chosenPlugins = () => plugins.filter((_, i) => boxes[i].checked);

  function addRow(plugin, i) {
    const row = document.createElement('label');
    row.htmlFor = `pick${i}`;
    row.innerHTML = '<input type="checkbox" autocomplete="off"><b></b><span></span><small></small>';
    const [box, name, tagline, version] = row.children;
    box.id = row.htmlFor;
    name.textContent = plugin.name;
    tagline.textContent = plugin.tagline;
    version.textContent = `Version ${plugin.version}`;
    list.append(row);
    return box;
  }

  function statusText(chosen) {
    if (downloading) return 'Putting your installer together.';
    if (!downloadsOpen) {
      const soFar = chosen.length ? `${count(chosen.length)} chosen. ` : '';
      return `${soFar}Downloads open once the plugins have been built and tested on a Mac.`;
    }
    if (!chosen.length) return 'Choose at least one plugin.';
    const megabytes = chosen.reduce((total, plugin) => total + DOWNLOADS[plugin.name].mb, 0);
    return `One installer, about ${Math.max(1, Math.round(megabytes))} MB.`;
  }

  function refresh() {
    const chosen = chosenPlugins();
    selectAll.checked = chosen.length === plugins.length;
    selectAll.indeterminate = chosen.length > 0 && chosen.length < plugins.length;
    // aria-disabled, not disabled, so keyboard users keep their place while it works.
    button.setAttribute('aria-disabled', downloading || !downloadsOpen || !chosen.length);
    button.textContent = chosen.length ? `Download ${count(chosen.length)}` : 'Download';
    message.textContent = statusText(chosen);
    addButtons.forEach((addButton, i) => {
      addButton.setAttribute('aria-pressed', boxes[i].checked);
      addButton.textContent = boxes[i].checked ? 'Added to download' : 'Add to download';
    });
  }

  async function fetchPart(plugin) {
    const response = await fetch(`downloads/${DOWNLOADS[plugin.name].file}`);
    if (!response.ok) throw Error(`${response.url} answered ${response.status}`);
    return { name: plugin.name, buf: await response.arrayBuffer() };
  }

  function saveFile(blob, filename) {
    const link = document.createElement('a');
    link.href = URL.createObjectURL(blob);
    link.download = filename;
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(link.href), 60000);
  }

  /* Returns what to tell the visitor. */
  async function buildInstaller(chosen) {
    if (!('DecompressionStream' in window)) return 'This browser is too old to put the installer together. Please update it, or use another one.';
    let parts;
    try {
      parts = await Promise.all(chosen.map(fetchPart));
    } catch (error) {
      console.error(error);
      return "The download didn't finish. Check your connection and try again.";
    }
    try {
      const filename = chosen.length === 1 ? `${chosen[0].name} (kaiho.wav).pkg` : 'kaiho.wav plugins.pkg';
      saveFile(await joinPkgs(parts), filename);
      return 'Your installer is in your downloads. The steps below show how to open it.';
    } catch (error) {
      console.error(error);
      return 'One of the plugin files arrived damaged, so nothing was saved. Please try again.';
    }
  }

  async function download() {
    if (button.getAttribute('aria-disabled') === 'true') return;
    downloading = true;
    refresh();
    const result = await buildInstaller(chosenPlugins());
    downloading = false;
    refresh();
    message.textContent = result;
  }

  function changed() {
    refresh();
    onChange();
  }

  list.addEventListener('change', changed);
  selectAll.addEventListener('change', () => {
    for (const box of boxes) box.checked = selectAll.checked;
    changed();
  });
  addButtons.forEach((addButton, i) => {
    addButton.setAttribute('aria-label', `Add to download: ${plugins[i].name}`);
    addButton.addEventListener('click', () => boxes[i].click());
  });
  button.addEventListener('click', download);
  refresh();

  return {
    get: () => chosenPlugins().map(plugin => plugin.name),
    set(names) {
      if (!Array.isArray(names)) return;
      plugins.forEach((plugin, i) => { boxes[i].checked = names.includes(plugin.name); });
      refresh();
    },
  };
}
