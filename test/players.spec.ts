import type {GamepadEvent} from '@amazon-devices/react-native-kepler';

import {controllerKey, MAX_CONTROLLERS, Players} from '../src/input/players';

const event = (
  deviceIdentifier?: GamepadEvent['deviceIdentifier'],
): GamepadEvent => ({
  eventType: 'action_btn_a',
  eventKeyAction: 0,
  deviceIdentifier,
});

describe('players', () => {
  it('numbers controllers in the order they are first used', () => {
    const players = new Players();
    expect(players.slotFor('pad-a')).toBe(0);
    expect(players.slotFor('pad-b')).toBe(1);
    expect(players.slotFor('pad-a')).toBe(0);
    expect(players.slotFor('pad-b')).toBe(1);
  });

  it('reports one bit per player in use', () => {
    const players = new Players();
    expect(players.mask).toBe(0);
    players.slotFor('pad-a');
    expect(players.mask).toBe(0b1);
    players.slotFor('pad-b');
    players.slotFor('pad-c');
    expect(players.mask).toBe(0b111);
  });

  it('ignores controllers beyond the last player', () => {
    const players = new Players();
    for (let i = 0; i < MAX_CONTROLLERS; i++) {
      expect(players.slotFor(`pad-${i}`)).toBe(i);
    }
    expect(players.slotFor('one-too-many')).toBeNull();
    expect(players.mask).toBe(0b1111);
  });

  it('tells controllers apart by their unique id', () => {
    expect(controllerKey(event({uniqueId: 'abc', vendorId: 1}))).toBe('abc');
    expect(controllerKey(event({uniqueId: 'def', vendorId: 1}))).toBe('def');
  });

  it('falls back to the device ids, or one shared player', () => {
    expect(
      controllerKey(event({busId: 5, vendorId: 0x054c, productId: 0x0ce6})),
    ).toBe(`5:${0x054c}:${0x0ce6}`);
    expect(controllerKey(event())).toBe('unknown');
  });
});
