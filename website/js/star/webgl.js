// Draws a fragment shader over a whole canvas.

const VERTEX_SHADER = `
attribute vec2 position;
void main() {
  gl_Position = vec4(position, 0.0, 1.0);
}
`;
/** One triangle, large enough to cover the canvas. */
const COVERING_TRIANGLE = new Float32Array([-1, -1, 3, -1, -1, 3]);

/** Returns null if the browser can't draw it. The page works without. */
export function createShaderCanvas(canvas, fragmentShader, { transparent }) {
  const gl = canvas.getContext('webgl', {
    alpha: transparent,
    antialias: false,
    premultipliedAlpha: true,
  });
  if (!gl) return null;

  const program = createProgram(gl, fragmentShader);
  gl.useProgram(program);
  fillWithTriangle(gl, program);

  const locations = {};
  const locate = (name) => (locations[name] ??= gl.getUniformLocation(program, name));
  return {
    canvas,
    setNumber: (name, value) => gl.uniform1f(locate(name), value),
    setPoint: (name, x, y) => gl.uniform2f(locate(name), x, y),
    setMatrix: (name, columns) => gl.uniformMatrix3fv(locate(name), false, columns),
    /** One colour or several, as red, green and blue from 0 to 1, one after another. */
    setColors: (name, components) => gl.uniform3fv(locate(name), components),
    draw() {
      gl.viewport(0, 0, canvas.width, canvas.height);
      gl.clearColor(0, 0, 0, 0);
      gl.clear(gl.COLOR_BUFFER_BIT);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
    },
  };
}

function createProgram(gl, fragmentShader) {
  const program = gl.createProgram();
  gl.attachShader(program, compileShader(gl, gl.VERTEX_SHADER, VERTEX_SHADER));
  gl.attachShader(program, compileShader(gl, gl.FRAGMENT_SHADER, fragmentShader));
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

function fillWithTriangle(gl, program) {
  gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
  gl.bufferData(gl.ARRAY_BUFFER, COVERING_TRIANGLE, gl.STATIC_DRAW);
  const position = gl.getAttribLocation(program, 'position');
  gl.enableVertexAttribArray(position);
  gl.vertexAttribPointer(position, 2, gl.FLOAT, false, 0, 0);
}
