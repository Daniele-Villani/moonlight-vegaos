import {
  automaticBitrateMbps,
  DEFAULT_SETTINGS,
  parseSettings,
  streamMode,
} from '../src/state/settings';

describe('settings', () => {
  it('uses defaults for missing or broken storage', () => {
    expect(parseSettings(null)).toEqual(DEFAULT_SETTINGS);
    expect(parseSettings('not json')).toEqual(DEFAULT_SETTINGS);
  });

  it('keeps valid stored values and drops invalid ones', () => {
    const parsed = parseSettings(
      JSON.stringify({resolution: '4k', fps: 45, bitrateMbps: 30, showStats: true, quitAppOnExit: 'yes'}),
    );
    expect(parsed.resolution).toBe('4k');
    expect(parsed.fps).toBe(DEFAULT_SETTINGS.fps);
    expect(parsed.bitrateMbps).toBe(30);
    expect(parsed.showStats).toBe(true);
    expect(parsed.quitAppOnExit).toBe(DEFAULT_SETTINGS.quitAppOnExit);
  });

  it('rejects bitrates that are not offered', () => {
    expect(parseSettings(JSON.stringify({bitrateMbps: 7})).bitrateMbps).toBeNull();
  });

  it('picks automatic bitrates by resolution and frame rate', () => {
    expect(automaticBitrateMbps('720p', 30)).toBe(5);
    expect(automaticBitrateMbps('1080p', 60)).toBe(20);
    expect(automaticBitrateMbps('4k', 60)).toBe(80);
  });

  it('requests 4K only when the decoder supports it', () => {
    const settings = {...DEFAULT_SETTINGS, resolution: '4k' as const, fps: 60 as const};
    expect(streamMode(settings, () => true)).toEqual({
      width: 3840,
      height: 2160,
      fps: 60,
      bitrateKbps: 80000,
    });
    expect(streamMode(settings, () => false)).toEqual({
      width: 1920,
      height: 1080,
      fps: 60,
      bitrateKbps: 20000,
    });
  });

  it('uses a chosen bitrate over the automatic one', () => {
    expect(streamMode({...DEFAULT_SETTINGS, bitrateMbps: 15}, () => true).bitrateKbps).toBe(15000);
  });
});
