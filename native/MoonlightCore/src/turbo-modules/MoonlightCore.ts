import type {KeplerTurboModule} from '@amazon-devices/keplerscript-turbomodule-api';
import {TurboModuleRegistry} from '@amazon-devices/keplerscript-turbomodule-api';

export interface NativeHostInfo {
  address: string;
  port: number;
  name: string;
  uuid: string;
  appVersion: string;
  mac: string;
  localAddress: string;
  paired: boolean;
  busy: boolean;
  currentAppId: number;
  codecModeSupport: number;
}

export interface NativeHostApp {
  id: number;
  title: string;
  hdrSupported: boolean;
  running: boolean;
}

/**
 * Stream events: "stage" (message = step), "started", "stats" (values),
 * "status" (message = "ok" | "poor"), "log", "ended" (message = reason,
 * empty for a normal end).
 */
export type StreamListener = (
  type: string,
  message: string,
  values: Record<string, number>,
) => void;

export interface MoonlightCore extends KeplerTurboModule {
  discoverHosts(timeoutMs: number): Promise<string[]>;
  getServerInfo(address: string, port: number): Promise<NativeHostInfo>;
  /**
   * Sends Wake-on-LAN packets for the PC with this MAC address, also to its
   * last known IPv4 addresses. False if the MAC address is unusable.
   */
  wakeHost(mac: string, addresses: string[]): boolean;
  makePin(): string;
  pair(address: string, port: number, pin: string): Promise<void>;
  unpair(address: string, port: number): Promise<void>;
  getApps(address: string, port: number): Promise<NativeHostApp[]>;
  /** A data: URI of the app's cover image, or '' if it has none. */
  getBoxArt(address: string, port: number, appId: number): Promise<string>;
  /** Quits whatever app is running on the PC. */
  quitApp(address: string, port: number): Promise<void>;
  /** Whether the audio output takes 5.1 sound. */
  canPlaySurround(): boolean;
  canDecodeVideo(
    codec: 'h264' | 'hevc',
    width: number,
    height: number,
    fps: number,
  ): boolean;

  setVideoSurface(handle: string): void;
  setStreamListener(listener: StreamListener): void;
  startStream(
    address: string,
    port: number,
    appId: number,
    width: number,
    height: number,
    fps: number,
    bitrateKbps: number,
    playAudioOnHost: boolean,
    /** Offer HEVC too: the PC uses it if it can. */
    allowHevc: boolean,
    /** This device can't play H.264 at this size: fail clearly if the PC has no HEVC. */
    requireHevc: boolean,
    /** Ask for 5.1 sound instead of stereo. */
    surround: boolean,
  ): Promise<void>;
  stopStream(quitApp: boolean): Promise<void>;
  /** controller: player number from 0; activeMask: one bit per player in use. */
  sendGamepad(
    controller: number,
    activeMask: number,
    buttons: number,
    leftTrigger: number,
    rightTrigger: number,
    leftX: number,
    leftY: number,
    rightX: number,
    rightY: number,
  ): void;
  gamepadArrived(controller: number, activeMask: number, playStation: boolean): void;
}

export default TurboModuleRegistry.getEnforcing<MoonlightCore>('MoonlightCore');
