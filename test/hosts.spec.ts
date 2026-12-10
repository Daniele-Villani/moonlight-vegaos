import {parseAddress, parseHosts, removeHost, upsertHost} from '../src/state/hosts';

const pc = {address: '192.168.1.75', port: 47989, name: 'PC', uuid: 'abc'};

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
});
