/* eslint-disable no-bitwise -- controller buttons are bit flags */
// Turns Vega gamepad events into the Xbox-style state Moonlight sends to the
// PC.
//
// Vega reports controllers it recognises with semantic names
// ("action_btn_a", "left_stick_x"); others (the PS5 DualSense among them)
// arrive with raw Linux input names ("btn_a", "ABS_X", the D-pad as a hat
// axis, L2/R2 on ABS_HAT2Y/ABS_HAT2X). Both are handled.

import type {GamepadEvent} from '@amazon-devices/react-native-kepler';

// moonlight-common-c button flags (Limelight.h).
export const BUTTON = {
  A: 0x1000,
  B: 0x2000,
  X: 0x4000,
  Y: 0x8000,
  UP: 0x0001,
  DOWN: 0x0002,
  LEFT: 0x0004,
  RIGHT: 0x0008,
  LB: 0x0100,
  RB: 0x0200,
  START: 0x0010,
  BACK: 0x0020,
  LS: 0x0040,
  RS: 0x0080,
  GUIDE: 0x0400,
} as const;

const DPAD = BUTTON.UP | BUTTON.DOWN | BUTTON.LEFT | BUTTON.RIGHT;

const SONY_VENDOR_ID = 0x054c;

export interface PadState {
  buttons: number;
  leftTrigger: number; // 0..255
  rightTrigger: number;
  leftX: number; // -32768..32767, up is positive Y
  leftY: number;
  rightX: number;
  rightY: number;
}

export const EMPTY_PAD: PadState = {
  buttons: 0,
  leftTrigger: 0,
  rightTrigger: 0,
  leftX: 0,
  leftY: 0,
  rightX: 0,
  rightY: 0,
};

const SEMANTIC_BUTTONS: Record<string, number> = {
  action_btn_a: BUTTON.A,
  action_btn_b: BUTTON.B,
  action_btn_x: BUTTON.X,
  action_btn_y: BUTTON.Y,
  dpad_btn_up: BUTTON.UP,
  dpad_btn_down: BUTTON.DOWN,
  dpad_btn_left: BUTTON.LEFT,
  dpad_btn_right: BUTTON.RIGHT,
  left_upper_trigger_btn_tl: BUTTON.LB,
  right_upper_trigger_btn_tr: BUTTON.RB,
  right_menu_btn_start: BUTTON.START,
  left_menu_btn_select: BUTTON.BACK,
  left_stick_btn_thumbl: BUTTON.LS,
  right_stick_btn_thumbr: BUTTON.RS,
};

const RAW_BUTTONS: Record<string, number> = {
  btn_a: BUTTON.A,
  btn_south: BUTTON.A,
  btn_b: BUTTON.B,
  btn_east: BUTTON.B,
  btn_x: BUTTON.X,
  btn_y: BUTTON.Y,
  btn_tl: BUTTON.LB,
  btn_tr: BUTTON.RB,
  btn_start: BUTTON.START,
  btn_select: BUTTON.BACK,
  btn_thumbl: BUTTON.LS,
  btn_thumbr: BUTTON.RS,
  btn_mode: BUTTON.GUIDE,
  btn_dpad_up: BUTTON.UP,
  btn_dpad_down: BUTTON.DOWN,
  btn_dpad_left: BUTTON.LEFT,
  btn_dpad_right: BUTTON.RIGHT,
};

export const isPlayStation = (event: GamepadEvent): boolean =>
  event.deviceIdentifier?.vendorId === SONY_VENDOR_ID;

const buttonFor = (event: GamepadEvent): number | undefined => {
  const name = event.eventType.toLowerCase();
  const semantic = SEMANTIC_BUTTONS[name];
  if (semantic !== undefined) return semantic;
  // Linux names buttons by position: on PlayStation pads BTN_X is the top
  // button (triangle) and BTN_Y the left one (square), the reverse of the
  // Xbox layout Moonlight uses.
  if (isPlayStation(event)) {
    if (name === 'btn_x' || name === 'btn_north') return BUTTON.Y;
    if (name === 'btn_y' || name === 'btn_west') return BUTTON.X;
  } else {
    if (name === 'btn_north') return BUTTON.Y;
    if (name === 'btn_west') return BUTTON.X;
  }
  return RAW_BUTTONS[name];
};

const stick = (value: number | undefined, invert = false): number => {
  const clamped = Math.max(-1, Math.min(1, value ?? 0));
  return Math.round(clamped * (invert ? -32767 : 32767));
};

const trigger = (value: number | undefined): number =>
  Math.round(Math.max(0, Math.min(1, value ?? 0)) * 255);

/**
 * The pad state after an event, or null if the event changes nothing
 * Moonlight cares about.
 */
export const applyGamepadEvent = (
  state: PadState,
  event: GamepadEvent,
): PadState | null => {
  const name = event.eventType.toLowerCase();

  if (name === 'axis' && event.axis) {
    const axes = event.axis as Record<string, number | undefined>;
    const next = {...state};
    const pick = (...keys: string[]) => {
      for (const key of keys) if (axes[key] !== undefined) return axes[key];
      return undefined;
    };
    const lx = pick('left_stick_x', 'ABS_X');
    const ly = pick('left_stick_y', 'ABS_Y');
    const rx = pick('right_stick_x', 'ABS_RX');
    const ry = pick('right_stick_y', 'ABS_RY');
    const lt = pick('left_lower_trigger', 'ABS_HAT2Y', 'ABS_Z');
    const rt = pick('right_lower_trigger', 'ABS_HAT2X', 'ABS_RZ');
    // Screen-style axes (down is positive); Moonlight wants up positive.
    if (lx !== undefined) next.leftX = stick(lx);
    if (ly !== undefined) next.leftY = stick(ly, true);
    if (rx !== undefined) next.rightX = stick(rx);
    if (ry !== undefined) next.rightY = stick(ry, true);
    if (lt !== undefined) next.leftTrigger = trigger(lt);
    if (rt !== undefined) next.rightTrigger = trigger(rt);
    const hatX = pick('dpad_x', 'ABS_HAT0X');
    const hatY = pick('dpad_y', 'ABS_HAT0Y');
    if (hatX !== undefined || hatY !== undefined) {
      let dpad = 0;
      if ((hatY ?? 0) < -0.5) dpad |= BUTTON.UP;
      if ((hatY ?? 0) > 0.5) dpad |= BUTTON.DOWN;
      if ((hatX ?? 0) < -0.5) dpad |= BUTTON.LEFT;
      if ((hatX ?? 0) > 0.5) dpad |= BUTTON.RIGHT;
      next.buttons = (next.buttons & ~DPAD) | dpad;
    }
    return next;
  }

  const pressed = event.eventKeyAction === 0;
  const released = event.eventKeyAction === 1;
  if (!pressed && !released) return null;

  // Digital-only triggers: full pull while held.
  if (name === 'left_lower_trigger_btn_tl2' || name === 'btn_tl2') {
    return {...state, leftTrigger: pressed ? 255 : 0};
  }
  if (name === 'right_lower_trigger_btn_tr2' || name === 'btn_tr2') {
    return {...state, rightTrigger: pressed ? 255 : 0};
  }

  const flag = buttonFor(event);
  if (flag === undefined) return null;
  return {
    ...state,
    buttons: pressed ? state.buttons | flag : state.buttons & ~flag,
  };
};
