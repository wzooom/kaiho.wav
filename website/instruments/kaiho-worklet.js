// Runs a plugin's real sound code, ear-safety limiter included, on the browser's audio thread.
//
//   const wasm = await (await fetch('easychords.wasm')).arrayBuffer();
//   await ctx.audioWorklet.addModule('kaiho-worklet.js');
//   const node = new AudioWorkletNode(ctx, 'kaiho-plugin', { outputChannelCount: [2], processorOptions: { wasm } });
//   node.port.postMessage({ type: 'on', note: 60, vel: 0.8 });
//
// In:  on {note, vel?, time?}, off {note, time?}, param {index, value}, preset {index}, panic,
//      transport {bpm, beat, playing}. time is ctx.currentTime seconds; without it, now.
//      preset leaves the params marked mine (key, scale) as they are, like the plugin does.
// Out: ready {name, version, instrument, params, presets, ...}; params {values} after a preset;
//      chord {key, notes} with the notes a key press really played, for plugins that make chords.
const ON = 0, OFF = 1, CONTROL = 3, ALL_SOUND_OFF = 120;
class KaihoPlugin extends AudioWorkletProcessor {
  constructor({ processorOptions: { wasm } }) {
    super();
    const module = new WebAssembly.Module(wasm), imports = {};
    for (const i of WebAssembly.Module.imports(module)) (imports[i.module] ||= {})[i.name] = () => 0;
    const x = this.x = new WebAssembly.Instance(module, imports).exports;
    x._initialize?.(); x.init(sampleRate);
    let text = ''; for (const c of new Uint8Array(WebAssembly.Module.customSections(module, 'kaiho')[0])) text += String.fromCharCode(c);
    this.info = JSON.parse(text); this.queue = [];
    this.port.onmessage = ({ data: m }) => {
      if (m.type === 'on' || m.type === 'off') {
        const at = Number.isFinite(m.time) ? m.time * sampleRate : 0; let i = this.queue.length;
        while (i && this.queue[i - 1].at > at) i--;
        this.queue.splice(i, 0, { at, on: m.type === 'on', note: m.note, vel: m.vel ?? 0.8 });
      }
      else if (m.type === 'param') x.setParam(m.index, m.value);
      else if (m.type === 'preset') { x.choosePreset(m.index); this.port.postMessage({ type: 'params', values: this.info.params.map((_, i) => x.getParam(i)) }); }
      else if (m.type === 'panic') { this.queue = []; x.event(CONTROL, ALL_SOUND_OFF, 0, 0); }
      else if (m.type === 'transport') x.setTransport(m.bpm, m.beat, m.playing ? 1 : 0);
    };
    this.port.postMessage({ type: 'ready', ...this.info });
  }
  process([input], [out]) {
    const n = out[0].length, x = this.x; let key = -1;
    while (this.queue.length && this.queue[0].at < currentFrame + n) {
      const e = this.queue.shift(); x.event(e.on ? ON : OFF, e.note, e.on ? e.vel : 0, Math.max(0, Math.round(e.at - currentFrame)));
      if (e.on) key = e.note;
    }
    for (let c = 0; c < 2; c++) {
      const src = input?.[c] || input?.[0], dst = new Float32Array(x.memory.buffer, x.input(c), n);
      if (src) dst.set(src); else dst.fill(0);
    }
    x.process(n);
    for (let c = 0; c < out.length; c++) out[c].set(new Float32Array(x.memory.buffer, x.output(c), n));
    const count = key < 0 ? 0 : x.chordNote(-1);
    if (count) { const notes = Array.from({ length: count }, (_, i) => x.chordNote(i)); this.port.postMessage({ type: 'chord', key, notes }); }
    return true;
  }
}
registerProcessor('kaiho-plugin', KaihoPlugin);
