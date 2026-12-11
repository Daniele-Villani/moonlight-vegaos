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
import {controllerKey, Players} from '../input/players';
import {core} from '../state/core';
import {useTakeGamepad} from './GamepadRouter';

interface Options {
  /**
   * Called when LB + RB + Menu (L1 + R1 + Options) are held together on any
   * controller. View and Share aren't used: on Fire TV, Share opens Alexa.
   */
  onExitCombo: () => void;
}

/**
 * Sends the controllers to the PC while streaming, each as its own player.
 * Returns when a B press last happened, so the screen can ignore a Back
 * event that the system derived from that same press.
 */
export const useGamepadForwarding = ({onExitCombo}: Options) => {
  const players = useRef(new Players());
  const pads = useRef<PadState[]>([]);
  const lastBPress = useRef(0);

  const onExitComboRef = useRef(onExitCombo);
  onExitComboRef.current = onExitCombo;
  // Subscribed once, so it must not change: everything it reads is in refs.
  const handle = useCallback((event: GamepadEvent) => {
    const slot = players.current.slotFor(controllerKey(event));
    if (slot === null) return;
    const mask = players.current.mask;
    const previous = pads.current[slot];
    if (!previous) {
      pads.current[slot] = EMPTY_PAD;
      core.gamepadArrived(slot, mask, isPlayStation(event));
    }
    const current = pads.current[slot] ?? EMPTY_PAD;
    const next = applyGamepadEvent(current, event);
    if (!next) return;
    if (next.buttons & BUTTON.B && !(current.buttons & BUTTON.B)) {
      lastBPress.current = Date.now();
    }
    pads.current[slot] = next;
    core.sendGamepad(
      slot,
      mask,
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
