# Code style

Write for a person who has never seen this code and wants to change it.

`tools/lint.sh` checks formatting, and `tools/lint.sh --fix` corrects it. The formatter can't fix the
rest, so these are the rules reviewers look for.

## Layout

- One statement per line. Never pack a function, loop or `if` with a body onto one line to save space.
- Keep functions short enough to read in one go. If you want a comment to title a section of a
  function, make that section its own function.
- One subject per file. Split a file when it covers several unrelated things.
- Don't line things up by hand, except number tables such as presets, inside `// clang-format off`
  and `// clang-format on`.

## Names

- Say what the thing is: `fadeGain`, not `g`; `holdSamples`, not `hs`.
- Short names are fine where everyone expects them: `i` in a small loop, `x` and `y` for coordinates,
  `sr` for the sample rate, `bpm`.
- Give a number a name when its meaning isn't obvious, with its unit: `kFadeSeconds = 0.02`.

## Comments

- Say why, not what. Delete a comment that repeats the code.
- Keep the ones that explain a choice, a unit, a formula's source, or a safety limit.
- Write plain sentences. One short `---- Title ----` line may divide a long file. No jokes, slogans, or notes about how the code was written or changed.
- No commented-out code. Git remembers it.

## Simplicity

- Use the plainest thing that works. No clever one-liners, nested ternaries or assignments inside
  expressions.
- Don't add options, wrappers or fallbacks for cases that can't happen.
- Don't copy a block of code. Share it.
- Sound code runs many times a second: do slow work once per block, and never allocate in `process`.
