import {
  parseAddress,
  parseHosts,
  removeHost,
  upsertHost,
  usableMac,
} from '../src/state/hosts';

const pc = {address: '192.168.1.50', port: 47989, name: 'PC', uuid: 'abc'};

describe('saved hosts', () => {
  it('ignores malformed storage', () => {
    expect(parseHosts(null)).toEqual([]);
    expect(parseHosts('{')).toEqual([]);
    expect(parseHosts(JSON.stringify([{address: 1}, pc]))).toEqual([pc]);
  });

  it('updates a PC that moved to a new address instead of duplicating it', () => {
    const moved = {...pc, address: '192.168.1.80'};
    expect(upsertHost([pc], moved)).toEqual([moved]);
  });

  it('adds new PCs and removes by id', () => {
    const other = {...pc, uuid: 'def', address: '192.168.1.9'};
    const both = upsertHost([pc], other);
    expect(both).toHaveLength(2);
    expect(removeHost(both, 'abc')).toEqual([other]);
  });

  it('parses addresses typed by the user', () => {
    expect(parseAddress(' 192.168.1.20 ')).toEqual({address: '192.168.1.20', port: 47989});
    expect(parseAddress('pc.local:48000')).toEqual({address: 'pc.local', port: 48000});
    expect(parseAddress('[fe80::1]:47989')).toEqual({address: 'fe80::1', port: 47989});
    expect(parseAddress('')).toBeNull();
    expect(parseAddress('192.168.1.20:99999')).toBeNull();
    expect(parseAddress('two words')).toBeNull();
  });

  it('keeps a saved MAC address and drops a malformed one', () => {
    const withMac = {...pc, mac: 'AA:BB:CC:DD:EE:FF'};
    expect(parseHosts(JSON.stringify([withMac]))).toEqual([withMac]);
    expect(parseHosts(JSON.stringify([{...pc, mac: 5}]))).toEqual([]);
  });

  it('only wakes PCs with a real MAC address', () => {
    expect(usableMac('aa:bb:cc:dd:ee:ff')).toBe('aa:bb:cc:dd:ee:ff');
    expect(usableMac('AA-BB-CC-DD-EE-FF')).toBe('AA-BB-CC-DD-EE-FF');
    expect(usableMac('00:00:00:00:00:00')).toBeUndefined();
    expect(usableMac('aa:bb:cc')).toBeUndefined();
    expect(usableMac('')).toBeUndefined();
    expect(usableMac(undefined)).toBeUndefined();
  });
});
