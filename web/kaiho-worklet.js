// Runs a plugin's real sound code, ear-safety limiter included, on the browser's audio thread.
//
//   const wasm = await (await fetch('easychords.wasm')).arrayBuffer();
//   await ctx.audioWorklet.addModule('kaiho-worklet.js');
//   const node = new AudioWorkletNode(ctx, 'kaiho-plugin', { outputChannelCount: [2], processorOptions: { wasm } });
//   node.port.postMessage({ type: 'on', note: 60, vel: 0.8 });
//
// In:  on {note, vel?, time?}, off {note, time?}, param {index, value}, preset {index}, panic,
//      transport {bpm, beat, playing}, start {values, bpm, time}, sleep {time}.
//      time is ctx.currentTime seconds; without it, now.
//      preset leaves the params marked mine (key, scale) as they are, like the plugin does.
//      start forgets every sound so far, sets all the params, and plays the song from beat 0 at
//      time. sleep goes silent at time and costs nothing until the next start.
// Out: ready {name, version, instrument, params, presets, ...}; params {values} after a preset;
//      chord {key, notes} with the notes a key press really played, for plugins that make chords.

// These match gs::NoteEvent::Type.
const NOTE_ON = 0;
const NOTE_OFF = 1;
const CONTROL = 3;

const ALL_SOUND_OFF = 120;
const DEFAULT_VELOCITY = 0.8;

// The sound code never uses the system functions its compiler lists, so they do nothing here.
function stubImports(module) {
  const imports = {};
  for (const { module: group, name } of WebAssembly.Module.imports(module)) {
    imports[group] ||= {};
    imports[group][name] = () => 0;
  }
  return imports;
}

// tools/web.py stores the plugin's name, knobs and presets inside the wasm file. They are plain
// ASCII, and audio threads have no TextDecoder.
function readInfo(module) {
  const [section] = WebAssembly.Module.customSections(module, 'kaiho');
  let text = '';
  for (const byte of new Uint8Array(section)) text += String.fromCharCode(byte);
  return JSON.parse(text);
}

class KaihoPlugin extends AudioWorkletProcessor {
  constructor({ processorOptions: { wasm } }) {
    super();
    const module = new WebAssembly.Module(wasm);
    this.plugin = new WebAssembly.Instance(module, stubImports(module)).exports;
    this.plugin._initialize?.();
    this.plugin.init(sampleRate);

    this.info = readInfo(module);
    this.queue = []; // notes still to be played, in time order
    this.songStart = null; // { bpm, frame } of a song that is about to start
    this.sleepFrame = Infinity; // when to stop working, until the next start
    this.port.onmessage = ({ data }) => this.receive(data);
    this.port.postMessage({ type: 'ready', ...this.info });
  }

  receive(message) {
    switch (message.type) {
      case 'on':
      case 'off':
        this.queueNote(message);
        break;
      case 'param':
        this.plugin.setParam(message.index, message.value);
        break;
      case 'preset':
        this.choosePreset(message.index);
        break;
      case 'panic':
        this.queue = [];
        this.plugin.event(CONTROL, ALL_SOUND_OFF, 0, 0);
        break;
      case 'transport':
        this.plugin.setTransport(message.bpm, message.beat, message.playing ? 1 : 0);
        break;
      case 'start':
        this.startSong(message);
        break;
      case 'sleep':
        this.sleepFrame = (message.time ?? 0) * sampleRate;
        break;
    }
  }

  queueNote({ type, note, vel, time }) {
    const frame = Number.isFinite(time) ? time * sampleRate : 0;
    let place = this.queue.length;
    while (place > 0 && this.queue[place - 1].frame > frame) place--;
    this.queue.splice(place, 0, { frame, isOn: type === 'on', note, vel: vel ?? DEFAULT_VELOCITY });
  }

  startSong({ values, bpm, time = 0 }) {
    this.queue = [];
    this.plugin.init(sampleRate);
    values.forEach((value, index) => this.plugin.setParam(index, value));
    this.plugin.setTransport(bpm, 0, 0);
    this.songStart = { bpm, frame: Math.round(time * sampleRate) };
    this.sleepFrame = Infinity;
  }

  choosePreset(index) {
    this.plugin.choosePreset(index);
    const values = this.info.params.map((_, i) => this.plugin.getParam(i));
    this.port.postMessage({ type: 'params', values });
  }

  process([input], [output]) {
    if (currentFrame >= this.sleepFrame) return true;
    const frames = output[0].length;
    this.rollSong(frames);
    const pressedKey = this.sendNotes(frames);
    this.copyInput(input, frames);
    this.plugin.process(frames);
    output.forEach((channel, i) => channel.set(this.samplesAt(this.plugin.output(i), frames)));
    if (pressedKey !== null) this.reportChord(pressedKey);
    return true;
  }

  // Sets the song going in the block where it starts.
  rollSong(frames) {
    if (!this.songStart || this.songStart.frame >= currentFrame + frames) return;
    const { bpm, frame } = this.songStart;
    const beat = ((currentFrame - frame) / sampleRate) * (bpm / 60);
    this.plugin.setTransport(bpm, Math.max(0, beat), 1);
    this.songStart = null;
  }

  // Hands over the notes due in this block. Returns the last key pressed, or null.
  sendNotes(frames) {
    let pressedKey = null;
    while (this.queue.length > 0 && this.queue[0].frame < currentFrame + frames) {
      const { frame, isOn, note, vel } = this.queue.shift();
      const offset = Math.max(0, Math.round(frame - currentFrame));
      this.plugin.event(isOn ? NOTE_ON : NOTE_OFF, note, isOn ? vel : 0, offset);
      if (isOn) pressedKey = note;
    }
    return pressedKey;
  }

  copyInput(input, frames) {
    for (let channel = 0; channel < 2; channel++) {
      const target = this.samplesAt(this.plugin.input(channel), frames);
      const source = input?.[channel] || input?.[0]; // mono goes to both sides
      if (source) target.set(source);
      else target.fill(0);
    }
  }

  // A view of the plugin's memory. It is made afresh each time, because growing the memory would
  // leave an old view empty.
  samplesAt(address, frames) {
    return new Float32Array(this.plugin.memory.buffer, address, frames);
  }

  reportChord(key) {
    const count = this.plugin.chordNote(-1);
    if (count === 0) return;
    const notes = Array.from({ length: count }, (_, i) => this.plugin.chordNote(i));
    this.port.postMessage({ type: 'chord', key, notes });
  }
}

registerProcessor('kaiho-plugin', KaihoPlugin);
