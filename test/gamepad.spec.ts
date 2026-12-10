/* eslint-disable no-bitwise */
import type {GamepadEvent} from '@amazon-devices/react-native-kepler';

import {applyGamepadEvent, BUTTON, EMPTY_PAD} from '../src/input/gamepad';

const press = (eventType: string, extra: Partial<GamepadEvent> = {}): GamepadEvent => ({
  eventType,
  eventKeyAction: 0,
  ...extra,
});
const release = (eventType: string, extra: Partial<GamepadEvent> = {}): GamepadEvent => ({
  eventType,
  eventKeyAction: 1,
  ...extra,
});
const sony = {deviceIdentifier: {vendorId: 0x054c}};

describe('gamepad mapping', () => {
  it('presses and releases recognised buttons', () => {
    const pressed = applyGamepadEvent(EMPTY_PAD, press('action_btn_a'))!;
    expect(pressed.buttons & BUTTON.A).toBeTruthy();
    expect(applyGamepadEvent(pressed, release('action_btn_a'))!.buttons).toBe(0);
  });

  it('maps raw Linux names for unrecognised pads', () => {
    expect(applyGamepadEvent(EMPTY_PAD, press('btn_tl'))!.buttons).toBe(BUTTON.LB);
    expect(applyGamepadEvent(EMPTY_PAD, press('BTN_START'))!.buttons).toBe(BUTTON.START);
  });

  it('swaps the top and left face buttons on PlayStation pads', () => {
    expect(applyGamepadEvent(EMPTY_PAD, press('btn_x', sony))!.buttons).toBe(BUTTON.Y);
    expect(applyGamepadEvent(EMPTY_PAD, press('btn_y', sony))!.buttons).toBe(BUTTON.X);
    expect(applyGamepadEvent(EMPTY_PAD, press('btn_x'))!.buttons).toBe(BUTTON.X);
  });

  it('converts sticks with up as positive', () => {
    const state = applyGamepadEvent(EMPTY_PAD, {
      eventType: 'axis',
      axis: {left_stick_x: 1, left_stick_y: -1},
    })!;
    expect(state.leftX).toBe(32767);
    expect(state.leftY).toBe(32767);
  });

  it('reads raw triggers and the hat D-pad', () => {
    const state = applyGamepadEvent(EMPTY_PAD, {
      eventType: 'axis',
      axis: {ABS_HAT2Y: 1, ABS_HAT2X: 0.5, ABS_HAT0X: -1, ABS_HAT0Y: 0},
    } as GamepadEvent)!;
    expect(state.leftTrigger).toBe(255);
    expect(state.rightTrigger).toBe(128);
    expect(state.buttons).toBe(BUTTON.LEFT);
    const centred = applyGamepadEvent(state, {
      eventType: 'axis',
      axis: {ABS_HAT0X: 0, ABS_HAT0Y: 0},
    } as GamepadEvent)!;
    expect(centred.buttons).toBe(0);
  });

  it('treats digital triggers as full pulls', () => {
    expect(applyGamepadEvent(EMPTY_PAD, press('right_lower_trigger_btn_tr2'))!.rightTrigger).toBe(255);
  });

  it('ignores events it does not understand', () => {
    expect(applyGamepadEvent(EMPTY_PAD, press('btn_unknown'))).toBeNull();
  });
});
