/* The "Take what you want" section: choose any plugins and get them in one installer.
   setupPicker(plugins, changed) draws the list; it returns { get, set } for remembering the choice. */
function setupPicker(plugins, changed) {
  const byId = id => document.getElementById(id);
  const list = byId('picks'), selectAll = byId('every'), button = byId('take'), message = byId('told');
  const addButtons = [...document.querySelectorAll('[data-add]')];
  const ready = plugins.every(plugin => DOWNLOADS[plugin.name]);
  const count = n => (n === 1 ? '1 plugin' : n + ' plugins');

  const boxes = plugins.map((plugin, i) => {
    const row = document.createElement('label');
    row.htmlFor = 'pick' + i;
    row.innerHTML = '<input type="checkbox"><b></b><span></span><small></small>';
    const [box, name, tagline, version] = row.children;
    box.id = 'pick' + i;
    name.textContent = plugin.name;
    tagline.textContent = plugin.tagline;
    version.textContent = 'Version ' + plugin.version;
    list.append(row);
    return box;
  });

  function refresh() {
    const chosen = plugins.filter((_, i) => boxes[i].checked);
    const size = chosen.reduce((total, plugin) => total + (DOWNLOADS[plugin.name]?.mb || 0), 0);
    selectAll.checked = chosen.length === plugins.length;
    selectAll.indeterminate = chosen.length > 0 && chosen.length < plugins.length;
    button.disabled = !chosen.length || !ready;
    button.textContent = chosen.length ? 'Download ' + count(chosen.length) : 'Download';
    if (!ready) message.textContent = (chosen.length ? count(chosen.length) + ' chosen. ' : '') + 'Downloads open once the plugins have been built and tested on a Mac.';
    else if (chosen.length) message.textContent = `One installer, about ${Math.max(1, Math.round(size))} MB.`;
    else message.textContent = 'Choose at least one plugin.';
    addButtons.forEach((add, i) => {
      add.setAttribute('aria-pressed', boxes[i].checked);
      add.textContent = boxes[i].checked ? 'Added to download' : 'Add to download';
    });
  }

  async function download() {
    const chosen = plugins.filter((_, i) => boxes[i].checked);
    button.disabled = true;
    button.textContent = 'Putting it together';
    try {
      const parts = await Promise.all(chosen.map(async plugin => {
        const response = await fetch('downloads/' + DOWNLOADS[plugin.name].file);
        if (!response.ok) throw Error(response.status);
        return { name: plugin.name, buf: await response.arrayBuffer() };
      }));
      const link = document.createElement('a');
      link.href = URL.createObjectURL(await joinPkgs(parts));
      link.download = chosen.length === 1 ? `${chosen[0].name} (kaiho.wav).pkg` : 'kaiho.wav plugins.pkg';
      document.body.append(link);
      link.click();
      link.remove();
      setTimeout(() => URL.revokeObjectURL(link.href), 60000);
      refresh();
      message.textContent = 'Your installer is in your downloads. The steps below show how to open it.';
    } catch {
      refresh();
      message.textContent = "The download didn't finish. Check your connection and try again.";
    }
  }

  const update = () => { refresh(); changed(); };
  list.addEventListener('change', update);
  selectAll.addEventListener('change', () => { boxes.forEach(box => { box.checked = selectAll.checked; }); update(); });
  addButtons.forEach((add, i) => add.addEventListener('click', () => boxes[i].click()));
  button.addEventListener('click', download);
  refresh();
  return {
    get: () => boxes.map(box => box.checked),
    set: saved => { if (Array.isArray(saved)) boxes.forEach((box, i) => { box.checked = !!saved[i]; }); refresh(); },
  };
}
