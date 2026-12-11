import {MoonlightCore} from 'moonlight-core';

export type {
  NativeHostApp as HostApp,
  NativeHostInfo as HostInfo,
} from 'moonlight-core';

export const core = MoonlightCore;

/** Readable text for an error from the core. */
export const errorText = (error: unknown): string => {
  const message =
    error instanceof Error
      ? error.message
      : typeof error === 'object' && error && 'message' in error
      ? String((error as {message: unknown}).message)
      : String(error);
  return message.charAt(0).toUpperCase() + message.slice(1);
};
