export type Resolution = '720p' | '1080p' | '4k';
export type FrameRate = 30 | 60;

export interface Settings {
  resolution: Resolution;
  fps: FrameRate;
  /** null = automatic for the resolution and frame rate. */
  bitrateMbps: number | null;
  showStats: boolean;
  quitAppOnExit: boolean;
  playAudioOnPc: boolean;
}

export const DEFAULT_SETTINGS: Settings = {
  resolution: '1080p',
  fps: 60,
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

/**
 * The stream to request: falls back from 4K when this device can't decode
 * it (settings may come from before a change of device).
 */
export const streamMode = (
  settings: Settings,
  canDecode: (width: number, height: number, fps: number) => boolean,
) => {
  let resolution = settings.resolution;
  if (resolution === '4k' && !canDecode(3840, 2160, settings.fps))
    resolution = '1080p';
  const {width, height} = RESOLUTIONS[resolution];
  return {
    width,
    height,
    fps: settings.fps,
    bitrateKbps:
      (settings.bitrateMbps ?? automaticBitrateMbps(resolution, settings.fps)) *
      1000,
  };
};
