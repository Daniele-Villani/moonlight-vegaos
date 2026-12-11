/* eslint-disable no-bitwise -- controller buttons are bit flags */
import {useCallback, useRef} from 'react';
import type {GamepadEvent} from '@amazon-devices/react-native-kepler';

import {
  applyGamepadEvent,
  BUTTON,
  EMPTY_PAD,
  isPlayStation,
  type PadState,
} from '../input/gamepad';
import {core} from '../state/core';
import {useTakeGamepad} from './GamepadRouter';

interface Options {
  /**
   * Called when LB + RB + Menu (L1 + R1 + Options) are held together. View
   * and Share aren't used: on Fire TV, Share opens Alexa.
   */
  onExitCombo: () => void;
}

/**
 * Sends the controller to the PC while streaming. Returns when a B press
 * last happened, so the screen can ignore a Back event that the system
 * derived from that same press.
 */
export const useGamepadForwarding = ({onExitCombo}: Options) => {
  const pad = useRef<PadState>(EMPTY_PAD);
  const announced = useRef(false);
  const lastBPress = useRef(0);

  const onExitComboRef = useRef(onExitCombo);
  onExitComboRef.current = onExitCombo;
  // Subscribed once, so it must not change: everything it reads is in refs.
  const handle = useCallback((event: GamepadEvent) => {
    if (!announced.current) {
      announced.current = true;
      core.gamepadArrived(isPlayStation(event));
    }
    const next = applyGamepadEvent(pad.current, event);
    if (!next) return;
    if (next.buttons & BUTTON.B && !(pad.current.buttons & BUTTON.B)) {
      lastBPress.current = Date.now();
    }
    pad.current = next;
    core.sendGamepad(
      next.buttons,
      next.leftTrigger,
      next.rightTrigger,
      next.leftX,
      next.leftY,
      next.rightX,
      next.rightY,
    );
    const combo = BUTTON.LB | BUTTON.RB | BUTTON.START;
    if ((next.buttons & combo) === combo) onExitComboRef.current();
  }, []);

  useTakeGamepad(handle);

  return lastBPress;
};
