// One visual language for every screen: dark, high-contrast, and sized to be
// read from a sofa on a 1080p TV.

export const colors = {
  background: '#0a0e15',
  surface: '#141a24',
  surfaceRaised: '#1c2431',
  surfaceFocused: '#26324a',
  text: '#f3f6fb',
  textMuted: '#93a0b4',
  textFaint: '#5d6a7e',
  accent: '#5b9dff',
  accentStrong: '#2f7cf6',
  focusRing: '#ffffff',
  success: '#4cc38a',
  warning: '#f2b84b',
  danger: '#ff6b6b',
  overlay: 'rgba(5, 8, 13, 0.82)',
};

export const space = {
  xs: 6,
  s: 12,
  m: 20,
  l: 32,
  xl: 48,
  screenX: 72,
  screenY: 48,
};

export const radius = {
  s: 8,
  m: 14,
  l: 20,
};

export const type = {
  title: {fontSize: 44, fontWeight: '700' as const, color: colors.text},
  heading: {fontSize: 30, fontWeight: '700' as const, color: colors.text},
  body: {fontSize: 24, fontWeight: '500' as const, color: colors.text},
  label: {fontSize: 22, fontWeight: '600' as const, color: colors.text},
  caption: {fontSize: 19, fontWeight: '500' as const, color: colors.textMuted},
};

// The focus outline is part of every focusable element at all times
// (transparent when not focused), so gaining or losing focus never changes
// size or position: nothing shifts when the selector moves.
export const FOCUS_RING_WIDTH = 4;
