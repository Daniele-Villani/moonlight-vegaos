import {Dimensions} from 'react-native';

// One visual language for every screen: dark, high-contrast, and sized to be
// read from a sofa.
//
// Sizes are written for a 1920-wide screen and scaled to the layout width
// the TV actually uses (Fire TV lays apps out at 960x540), rounded to half
// units so edges land on whole physical pixels.
export const SCALE = Dimensions.get('window').width / 1920;
export const s = (size: number): number => Math.round(size * SCALE * 2) / 2;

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
  xs: s(6),
  s: s(12),
  m: s(20),
  l: s(32),
  xl: s(48),
  screenX: s(72),
  screenY: s(48),
};

export const radius = {
  s: s(8),
  m: s(14),
  l: s(20),
};

export const type = {
  title: {fontSize: s(44), fontWeight: '700' as const, color: colors.text},
  heading: {fontSize: s(30), fontWeight: '700' as const, color: colors.text},
  body: {fontSize: s(24), fontWeight: '500' as const, color: colors.text},
  label: {fontSize: s(22), fontWeight: '600' as const, color: colors.text},
  caption: {
    fontSize: s(19),
    fontWeight: '500' as const,
    color: colors.textMuted,
  },
};

// The focus outline is part of every focusable element at all times
// (transparent when not focused), so gaining or losing focus never changes
// size or position: nothing shifts when the selector moves.
export const FOCUS_RING_WIDTH = s(4);
