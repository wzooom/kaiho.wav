// Draws fragment shaders over a whole canvas, or into a picture that another shader can use.

const VERTEX_SHADER = `
attribute vec2 position;
void main() {
  gl_Position = vec4(position, 0.0, 1.0);
}
`;
/** One triangle, large enough to cover the canvas. */
const COVERING_TRIANGLE = new Float32Array([-1, -1, 3, -1, -1, 3]);

/** Returns null if the browser can't draw it. The page works without. */
export function createDrawingContext(canvas, { transparent }) {
  const gl = canvas.getContext('webgl', {
    alpha: transparent,
    antialias: false,
    premultipliedAlpha: true,
  });
  if (!gl) return null;
  gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
  gl.bufferData(gl.ARRAY_BUFFER, COVERING_TRIANGLE, gl.STATIC_DRAW);
  // Every program below keeps its position in slot 0.
  gl.enableVertexAttribArray(0);
  gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
  return gl;
}

/** Returns functions that set the shader's inputs and draw it. */
export function createShader(gl, fragmentShader) {
  const program = createProgram(gl, fragmentShader);
  const locations = {};
  /** Inputs belong to a program, so it has to be the one in use. */
  const locate = (name) => {
    gl.useProgram(program);
    locations[name] ??= gl.getUniformLocation(program, name);
    return locations[name];
  };
  return {
    setNumber: (name, value) => gl.uniform1f(locate(name), value),
    setPoint: (name, x, y) => gl.uniform2f(locate(name), x, y),
    setMatrix: (name, columns) => gl.uniformMatrix3fv(locate(name), false, columns),
    /** One colour or several, as red, green and blue from 0 to 1, one after another. */
    setColors: (name, components) => gl.uniform3fv(locate(name), components),
    /** Several groups of four numbers, one after another. */
    setQuads: (name, numbers) => gl.uniform4fv(locate(name), numbers),
    /** Slot tells the pictures of one shader apart, from 0. */
    setPicture(name, slot, texture) {
      gl.uniform1i(locate(name), slot);
      gl.activeTexture(gl.TEXTURE0 + slot);
      gl.bindTexture(gl.TEXTURE_2D, texture);
    },
    /** Draws on the canvas, or into a target from createTarget. */
    draw(target = null) {
      const { width, height } = target ?? gl.canvas;
      gl.useProgram(program);
      gl.bindFramebuffer(gl.FRAMEBUFFER, target?.framebuffer ?? null);
      gl.viewport(0, 0, width, height);
      gl.clearColor(0, 0, 0, 0);
      gl.clear(gl.COLOR_BUFFER_BIT);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
    },
  };
}

/** A picture for a shader to use. Give it a drawing with fillTexture. */
export function createTexture(gl) {
  const texture = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, texture);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
  return texture;
}

/** The first row of the drawing ends up at 0, so shaders read it from the top down. */
export function fillTexture(gl, texture, canvas) {
  gl.bindTexture(gl.TEXTURE_2D, texture);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGB, gl.RGB, gl.UNSIGNED_BYTE, canvas);
}

/** A picture that shaders can draw into. */
export function createTarget(gl) {
  const texture = createTexture(gl);
  const framebuffer = gl.createFramebuffer();
  const target = { texture, framebuffer, width: 0, height: 0 };
  target.resize = (width, height) => {
    if (width === target.width && height === target.height) return;
    target.width = width;
    target.height = height;
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, width, height, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
    gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, texture, 0);
  };
  return target;
}

function createProgram(gl, fragmentShader) {
  const program = gl.createProgram();
  gl.attachShader(program, compileShader(gl, gl.VERTEX_SHADER, VERTEX_SHADER));
  gl.attachShader(program, compileShader(gl, gl.FRAGMENT_SHADER, fragmentShader));
  gl.bindAttribLocation(program, 0, 'position');
  gl.linkProgram(program);
  return program;
}

function compileShader(gl, type, source) {
  const shader = gl.createShader(type);
  gl.shaderSource(shader, source);
  gl.compileShader(shader);
  if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) console.error(gl.getShaderInfoLog(shader));
  return shader;
}
