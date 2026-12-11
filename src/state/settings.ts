export type Resolution = '720p' | '1080p' | '4k';
export type FrameRate = 30 | 60;
/** 'auto': HEVC when the PC and this device both support it, else H.264. */
export type VideoFormat = 'auto' | 'h264';
export type Codec = 'h264' | 'hevc';
export type Sound = 'stereo' | '5.1';

export interface Settings {
  resolution: Resolution;
  fps: FrameRate;
  videoFormat: VideoFormat;
  sound: Sound;
  /** null = automatic for the resolution and frame rate. */
  bitrateMbps: number | null;
  showStats: boolean;
  quitAppOnExit: boolean;
  playAudioOnPc: boolean;
}

export const DEFAULT_SETTINGS: Settings = {
  resolution: '1080p',
  fps: 60,
  videoFormat: 'auto',
  sound: 'stereo',
  bitrateMbps: null,
  showStats: false,
  quitAppOnExit: true,
  playAudioOnPc: false,
};

export const RESOLUTIONS: Record<
  Resolution,
  {width: number; height: number; label: string}
> = {
  '720p': {width: 1280, height: 720, label: '720p'},
  '1080p': {width: 1920, height: 1080, label: '1080p'},
  '4k': {width: 3840, height: 2160, label: '4K'},
};

export const BITRATE_CHOICES_MBPS = [5, 10, 15, 20, 30, 40, 60, 80];

/** Moonlight's usual automatic bitrate for a resolution and frame rate. */
export const automaticBitrateMbps = (
  resolution: Resolution,
  fps: FrameRate,
): number => {
  const base = resolution === '720p' ? 5 : resolution === '1080p' ? 10 : 40;
  return fps === 60 ? base * 2 : base;
};

export const effectiveBitrateMbps = (settings: Settings): number =>
  settings.bitrateMbps ??
  automaticBitrateMbps(settings.resolution, settings.fps);

/** Reads stored settings, keeping only values that are still valid. */
export const parseSettings = (json: string | null): Settings => {
  if (!json) return {...DEFAULT_SETTINGS};
  let raw: Partial<Record<keyof Settings, unknown>>;
  try {
    raw = JSON.parse(json);
  } catch {
    return {...DEFAULT_SETTINGS};
  }
  const settings = {...DEFAULT_SETTINGS};
  if (
    raw.resolution === '720p' ||
    raw.resolution === '1080p' ||
    raw.resolution === '4k'
  ) {
    settings.resolution = raw.resolution;
  }
  if (raw.fps === 30 || raw.fps === 60) settings.fps = raw.fps;
  if (raw.videoFormat === 'auto' || raw.videoFormat === 'h264') {
    settings.videoFormat = raw.videoFormat;
  }
  if (raw.sound === 'stereo' || raw.sound === '5.1') settings.sound = raw.sound;
  if (
    raw.bitrateMbps === null ||
    (typeof raw.bitrateMbps === 'number' &&
      BITRATE_CHOICES_MBPS.includes(raw.bitrateMbps))
  ) {
    settings.bitrateMbps = raw.bitrateMbps;
  }
  for (const key of ['showStats', 'quitAppOnExit', 'playAudioOnPc'] as const) {
    if (typeof raw[key] === 'boolean') settings[key] = raw[key] as boolean;
  }
  return settings;
};

type CanDecode = (
  codec: Codec,
  width: number,
  height: number,
  fps: number,
) => boolean;

/** Whether this device can play a resolution in a format the settings allow. */
export const canPlay = (
  settings: Pick<Settings, 'videoFormat'>,
  canDecode: CanDecode,
  resolution: Resolution,
  fps: number,
) => {
  const {width, height} = RESOLUTIONS[resolution];
  return (
    canDecode('h264', width, height, fps) ||
    (settings.videoFormat === 'auto' && canDecode('hevc', width, height, fps))
  );
};

/**
 * The stream to request: falls back from 4K when this device can't decode
 * it (settings may come from before a change of device). HEVC is offered
 * when allowed and decodable, and required when H.264 can't be played at
 * that size: the PC then has to provide HEVC. 5.1 sound falls back to stereo
 * when the audio output can't take it.
 */
export const streamMode = (
  settings: Settings,
  canDecode: CanDecode,
  canPlaySurround: () => boolean = () => false,
) => {
  let resolution = settings.resolution;
  if (
    resolution === '4k' &&
    !canPlay(settings, canDecode, resolution, settings.fps)
  )
    resolution = '1080p';
  const {width, height} = RESOLUTIONS[resolution];
  const allowHevc =
    settings.videoFormat === 'auto' &&
    canDecode('hevc', width, height, settings.fps);
  return {
    width,
    height,
    fps: settings.fps,
    allowHevc,
    requireHevc: allowHevc && !canDecode('h264', width, height, settings.fps),
    surround: settings.sound === '5.1' && canPlaySurround(),
    bitrateKbps:
      (settings.bitrateMbps ?? automaticBitrateMbps(resolution, settings.fps)) *
      1000,
  };
};
