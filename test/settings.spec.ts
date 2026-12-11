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
      JSON.stringify({
        resolution: '4k',
        fps: 45,
        bitrateMbps: 30,
        showStats: true,
        quitAppOnExit: 'yes',
      }),
    );
    expect(parsed.resolution).toBe('4k');
    expect(parsed.fps).toBe(DEFAULT_SETTINGS.fps);
    expect(parsed.bitrateMbps).toBe(30);
    expect(parsed.showStats).toBe(true);
    expect(parsed.quitAppOnExit).toBe(DEFAULT_SETTINGS.quitAppOnExit);
  });

  it('rejects bitrates that are not offered', () => {
    expect(
      parseSettings(JSON.stringify({bitrateMbps: 7})).bitrateMbps,
    ).toBeNull();
  });

  it('picks automatic bitrates by resolution and frame rate', () => {
    expect(automaticBitrateMbps('720p', 30)).toBe(5);
    expect(automaticBitrateMbps('1080p', 60)).toBe(20);
    expect(automaticBitrateMbps('4k', 60)).toBe(80);
  });

  it('requests 4K only when the decoder supports it', () => {
    const settings = {
      ...DEFAULT_SETTINGS,
      resolution: '4k' as const,
      fps: 60 as const,
    };
    expect(streamMode(settings, () => true)).toEqual({
      width: 3840,
      height: 2160,
      fps: 60,
      allowHevc: true,
      requireHevc: false,
      surround: false,
      bitrateKbps: 80000,
    });
    expect(streamMode(settings, () => false)).toEqual({
      width: 1920,
      height: 1080,
      fps: 60,
      allowHevc: false,
      requireHevc: false,
      surround: false,
      bitrateKbps: 20000,
    });
  });

  it('offers HEVC only when allowed and decodable', () => {
    const hevcEverywhere = () => true;
    const h264Only = (codec: string) => codec === 'h264';
    expect(streamMode(DEFAULT_SETTINGS, hevcEverywhere).allowHevc).toBe(true);
    expect(streamMode(DEFAULT_SETTINGS, h264Only).allowHevc).toBe(false);
    expect(
      streamMode({...DEFAULT_SETTINGS, videoFormat: 'h264'}, hevcEverywhere)
        .allowHevc,
    ).toBe(false);
  });

  it('plays 4K in HEVC when H.264 cannot', () => {
    // A decoder that does HEVC at any size but H.264 only up to 1080p.
    const decoder = (codec: string, width: number) =>
      codec === 'hevc' || width <= 1920;
    const fourK = {...DEFAULT_SETTINGS, resolution: '4k' as const};
    expect(streamMode(fourK, decoder)).toMatchObject({
      width: 3840,
      allowHevc: true,
      requireHevc: true,
    });
    // With H.264 only, 4K falls back to 1080p.
    expect(streamMode({...fourK, videoFormat: 'h264'}, decoder)).toMatchObject({
      width: 1920,
      allowHevc: false,
      requireHevc: false,
    });
  });

  it('asks for 5.1 only when chosen and the output takes it', () => {
    const surround = {...DEFAULT_SETTINGS, sound: '5.1' as const};
    expect(
      streamMode(
        surround,
        () => true,
        () => true,
      ).surround,
    ).toBe(true);
    expect(
      streamMode(
        surround,
        () => true,
        () => false,
      ).surround,
    ).toBe(false);
    expect(
      streamMode(
        DEFAULT_SETTINGS,
        () => true,
        () => true,
      ).surround,
    ).toBe(false);
  });

  it('reads the stored sound setting', () => {
    expect(parseSettings(JSON.stringify({sound: '5.1'})).sound).toBe('5.1');
    expect(parseSettings(JSON.stringify({sound: '7.1'})).sound).toBe('stereo');
  });

  it('reads the stored video format', () => {
    expect(
      parseSettings(JSON.stringify({videoFormat: 'h264'})).videoFormat,
    ).toBe('h264');
    expect(
      parseSettings(JSON.stringify({videoFormat: 'av1'})).videoFormat,
    ).toBe('auto');
  });

  it('uses a chosen bitrate over the automatic one', () => {
    expect(
      streamMode({...DEFAULT_SETTINGS, bitrateMbps: 15}, () => true)
        .bitrateKbps,
    ).toBe(15000);
  });
});
