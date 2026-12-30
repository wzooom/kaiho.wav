export const clamp = (value, low, high) => Math.min(high, Math.max(low, value));

export const mix = (from, to, amount) => from + (to - from) * amount;
