/* Draws the site's pixel cursors in the current colors. They are real CSS cursors, so they move without lag,
   and a browser that can't show them falls back to the normal ones. cursor.css says which one goes where.
   updateCursors(ink, fill) redraws them: fill is white while the effect is off and a color while it is on. */
const updateCursors = (() => {
  const PIXEL = 2; // each drawn pixel is 2 by 2, so 16 rows make a 32 pixel cursor
  const SIZE = 16;

  // # is ink, o is the fill. The hot spot is the exact point that clicks, in drawn pixels.
  const SHAPES = {
    arrow: {
      hotSpot: [0, 0],
      fallback: 'default',
      rows: [
        '##..............',
        '#o##............',
        '.#oo##..........',
        '.#oooo##........',
        '..#ooooo##......',
        '..#ooooooo#.....',
        '...#oooo##......',
        '...#ooo#........',
        '....#o#....#....',
        '....#o#....#....',
        '.....#....#o#...',
        '........##ooo##.',
        '..........#o#...',
        '...........#....',
        '...........#....',
        '................',
      ],
    },
    star: {
      hotSpot: [7, 7],
      fallback: 'pointer',
      rows: [
        '.......#........',
        '.......#........',
        '......#o#.......',
        '......#o#.......',
        '.....#ooo#......',
        '....#ooooo#.....',
        '..##ooooooo##...',
        '##ooooooooooo##.',
        '..##ooooooo##...',
        '....#ooooo#.....',
        '.....#ooo#......',
        '......#o#.......',
        '......#o#.......',
        '.......#........',
        '.......#........',
        '................',
      ],
    },
    spin: {
      hotSpot: [7, 7],
      fallback: 'grab',
      rows: [
        '.......#........',
        '......#o#.......',
        '.....#ooo#......',
        '......###.......',
        '................',
        '..#....#....#...',
        '.#o#..#o#..#o#..',
        '#oo#.#ooo#.#oo#.',
        '.#o#..#o#..#o#..',
        '..#....#....#...',
        '................',
        '......###.......',
        '.....#ooo#......',
        '......#o#.......',
        '.......#........',
        '................',
      ],
    },
    slide: {
      hotSpot: [7, 7],
      fallback: 'ew-resize',
      rows: [
        '................',
        '................',
        '................',
        '................',
        '...#.......#....',
        '..##...#...##...',
        '.#o#..#o#..#o#..',
        '#oo#.#ooo#.#oo#.',
        '.#o#..#o#..#o#..',
        '..##...#...##...',
        '...#.......#....',
        '................',
        '................',
        '................',
        '................',
        '................',
      ],
    },
  };

  function draw(rows, colors, scale) {
    const canvas = document.createElement('canvas');
    canvas.width = canvas.height = SIZE * scale;
    const context = canvas.getContext('2d');
    rows.forEach((row, y) => [...row].forEach((mark, x) => {
      if (mark === '.') return;
      context.fillStyle = colors[mark];
      context.fillRect(x * scale, y * scale, scale, scale);
    }));
    return `url(${canvas.toDataURL()})`;
  }

  let drawn = '';

  return function updateCursors(ink, fill) {
    if (drawn === ink + fill) return;
    drawn = ink + fill;
    const colors = { '#': ink, o: fill };
    for (const [name, { rows, hotSpot, fallback }] of Object.entries(SHAPES)) {
      const [x, y] = hotSpot.map(point => point * PIXEL + (point ? 1 : 0));
      const image = draw(rows, colors, PIXEL);
      const sharpImage = `image-set(${image} 1x, ${draw(rows, colors, PIXEL * 2)} 2x)`;
      const canUseSharp = CSS.supports('cursor', `${sharpImage} 0 0, auto`);
      document.documentElement.style.setProperty(`--cursor-${name}`, `${canUseSharp ? sharpImage : image} ${x} ${y}, ${fallback}`);
    }
  };
})();
