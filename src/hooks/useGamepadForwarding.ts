/* eslint-disable no-bitwise -- controller buttons are bit flags */
import {useRef} from 'react';
import {type GamepadEvent, useGamepadEventHandler} from '@amazon-devices/react-native-kepler';

import {applyGamepadEvent, BUTTON, EMPTY_PAD, isPlayStation, type PadState} from '../input/gamepad';
import {core} from '../state/core';

interface Options {
  /** Called when Back (View/Share) + Start are held together. */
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

  useGamepadEventHandler((event: GamepadEvent) => {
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
    const combo = BUTTON.BACK | BUTTON.START;
    if ((next.buttons & combo) === combo) onExitCombo();
  });

  return lastBPress;
};
