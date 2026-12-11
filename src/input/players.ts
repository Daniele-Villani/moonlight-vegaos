/* eslint-disable no-bitwise -- the active controllers are a bit mask */
// Gives each controller its own player number on the PC, in the order they
// are first used during a stream.

import type {GamepadEvent} from '@amazon-devices/react-native-kepler';

/** Sunshine and Moonlight's PC clients handle up to 4 players this way. */
export const MAX_CONTROLLERS = 4;

/** What tells one controller from another. */
export const controllerKey = (event: GamepadEvent): string => {
  const id = event.deviceIdentifier;
  if (!id) return 'unknown';
  if (id.uniqueId) return id.uniqueId;
  return `${id.busId ?? ''}:${id.vendorId ?? ''}:${id.productId ?? ''}`;
};

export class Players {
  private readonly keys: string[] = [];

  /**
   * The player number (0 for the first) for a controller, given one the
   * first time it is seen. Null once all players are taken.
   */
  slotFor(key: string): number | null {
    const known = this.keys.indexOf(key);
    if (known >= 0) return known;
    if (this.keys.length >= MAX_CONTROLLERS) return null;
    this.keys.push(key);
    return this.keys.length - 1;
  }

  /** One bit per player in use, as Moonlight sends it to the PC. */
  get mask(): number {
    return (1 << this.keys.length) - 1;
  }
}
