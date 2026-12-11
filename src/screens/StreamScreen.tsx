import React, {useCallback, useEffect, useMemo, useRef, useState} from 'react';
import {
  ActivityIndicator,
  BackHandler,
  StyleSheet,
  Text,
  View,
} from 'react-native';
import {KeplerVideoSurfaceView} from '@amazon-devices/react-native-w3cmedia';

import {useGamepadForwarding} from '../hooks/useGamepadForwarding';
import {core, errorText, type HostApp} from '../state/core';
import {useAppState} from '../state/AppState';
import type {SavedHost} from '../state/hosts';
import {streamMode} from '../state/settings';
import {colors, radius, space, type, s} from '../theme';

interface Props {
  host: SavedHost;
  app: HostApp;
  /** Leaves the stream; message explains why if it wasn't the user. */
  onExit: (message?: string) => void;
}

type Stats = Record<string, number>;

// A Back event this soon after a gamepad B press came from that press.
const B_BACK_WINDOW_MS = 250;

export const StreamScreen = ({host, app, onExit}: Props) => {
  const {settings} = useAppState();
  const [stage, setStage] = useState('Connecting…');
  const [started, setStarted] = useState(false);
  const [stats, setStats] = useState<Stats | null>(null);
  const [poorConnection, setPoorConnection] = useState(false);
  const [showExitTip, setShowExitTip] = useState(false);
  const hideExitTip = useCallback(() => setShowExitTip(false), []);
  const leaving = useRef(false);
  const showStats = useRef(settings.showStats);
  const startedStream = useRef(false);

  const leave = useCallback(
    (message?: string, quitApp = settings.quitAppOnExit) => {
      if (leaving.current) return;
      leaving.current = true;
      core
        .stopStream(quitApp)
        .catch(() => {})
        .finally(() => onExit(message));
    },
    [onExit, settings.quitAppOnExit],
  );

  const lastBPress = useGamepadForwarding({onExitCombo: () => leave()});

  useEffect(() => {
    core.setStreamListener((eventType, message, values) => {
      switch (eventType) {
        case 'stage':
          setStage(message);
          break;
        case 'started':
          setStarted(true);
          setShowExitTip(true);
          break;
        case 'stats':
          if (showStats.current) setStats(values);
          break;
        case 'status':
          setPoorConnection(message === 'poor');
          break;
        case 'ended':
          // The connection is gone; the app stays open on the PC unless the
          // user chose to quit it.
          leave(message || undefined, false);
          break;
      }
    });
    return () => core.setStreamListener(() => {});
  }, [leave]);

  useEffect(() => {
    const subscription = BackHandler.addEventListener(
      'hardwareBackPress',
      () => {
        if (Date.now() - lastBPress.current < B_BACK_WINDOW_MS) return true;
        leave();
        return true;
      },
    );
    return () => subscription.remove();
  }, [leave, lastBPress]);

  const begin = useCallback(
    (handle: string) => {
      core.setVideoSurface(handle);
      if (startedStream.current) return;
      startedStream.current = true;
      const mode = streamMode(
        settings,
        (codec, w, h, fps) => core.canDecodeVideo(codec, w, h, fps),
        () => core.canPlaySurround(),
      );
      core
        .startStream(
          host.address,
          host.port,
          app.id,
          mode.width,
          mode.height,
          mode.fps,
          mode.bitrateKbps,
          settings.playAudioOnPc,
          mode.allowHevc,
          mode.requireHevc,
          mode.surround,
        )
        .catch((e) => leave(errorText(e), false));
    },
    [app.id, host.address, host.port, leave, settings],
  );

  // Created once: re-rendering the surface view on every stats update is
  // wasted work during a stream.
  const surface = useMemo(
    () => (
      <KeplerVideoSurfaceView
        style={StyleSheet.absoluteFill}
        onSurfaceViewCreated={begin}
        onSurfaceViewDestroyed={() => core.setVideoSurface('')}
      />
    ),
    // eslint-disable-next-line react-hooks/exhaustive-deps
    [],
  );

  return (
    <View style={styles.root}>
      {surface}
      {!started ? (
        <View style={styles.connecting}>
          <ActivityIndicator size="large" color={colors.accent} />
          <Text style={styles.connectingTitle}>{app.title}</Text>
          <Text style={styles.connectingStage}>{stage}</Text>
          <Text style={styles.hint}>Press Back to cancel</Text>
        </View>
      ) : null}
      {started && settings.showStats && stats ? (
        <StatsOverlay stats={stats} />
      ) : null}
      {started && showExitTip ? <ExitTip onDone={hideExitTip} /> : null}
      {started && poorConnection ? (
        <View style={styles.poor}>
          <Text style={styles.poorText}>Poor connection</Text>
        </View>
      ) : null}
    </View>
  );
};

// How long the tip on ending a stream stays up after the picture appears.
const EXIT_TIP_MS = 6000;

const ExitTip = ({onDone}: {onDone: () => void}) => {
  useEffect(() => {
    const timer = setTimeout(onDone, EXIT_TIP_MS);
    return () => clearTimeout(timer);
  }, [onDone]);
  return (
    <View style={styles.exitTip} pointerEvents="none">
      <Text style={styles.exitTipText}>
        To end the stream, press Back on the remote or hold LB + RB + Menu on
        the controller
      </Text>
    </View>
  );
};

const StatsOverlay = ({stats}: {stats: Stats}) => {
  const line = (label: string, value: string) => (
    <View style={styles.statRow} key={label}>
      <Text style={styles.statLabel}>{label}</Text>
      <Text style={styles.statValue}>{value}</Text>
    </View>
  );
  const ms = (value: number | undefined) =>
    value === undefined || value < 0 ? '–' : `${Math.round(value)} ms`;
  return (
    <View style={styles.stats}>
      {line(
        'Video',
        `${stats.width}×${stats.height} · ${(stats.bitrateKbps / 1000).toFixed(
          0,
        )} Mbps · ${stats.hevc ? 'HEVC' : 'H.264'}`,
      )}
      {line('Frame rate', `${(stats.receivedFps ?? 0).toFixed(0)} fps`)}
      {line('Network', ms(stats.networkMs))}
      {line('Decoding', ms(stats.decodeMs))}
      {line(
        'Sound',
        `${stats.audioChannels === 6 ? '5.1' : 'Stereo'} · ${ms(
          stats.audioDelayMs,
        )} delay`,
      )}
      {line('Dropped frames', `${stats.framesDropped ?? 0}`)}
    </View>
  );
};

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: '#000'},
  connecting: {
    ...StyleSheet.absoluteFillObject,
    backgroundColor: colors.background,
    alignItems: 'center',
    justifyContent: 'center',
  },
  connectingTitle: {...type.title, marginTop: space.l},
  connectingStage: {...type.body, color: colors.textMuted, marginTop: space.s},
  hint: {...type.caption, color: colors.textFaint, marginTop: space.xl},
  stats: {
    position: 'absolute',
    top: space.l,
    left: space.l,
    padding: space.m,
    borderRadius: radius.m,
    backgroundColor: colors.overlay,
    minWidth: s(420),
  },
  statRow: {
    flexDirection: 'row',
    justifyContent: 'space-between',
    paddingVertical: s(3),
  },
  statLabel: {fontSize: s(20), color: colors.textMuted, fontWeight: '600'},
  statValue: {
    fontSize: s(20),
    color: colors.text,
    fontWeight: '700',
    marginLeft: space.l,
  },
  poor: {
    position: 'absolute',
    top: space.l,
    right: space.l,
    paddingHorizontal: space.m,
    paddingVertical: space.s,
    borderRadius: radius.s,
    backgroundColor: 'rgba(120, 40, 20, 0.85)',
  },
  exitTip: {
    position: 'absolute',
    bottom: space.xl,
    alignSelf: 'center',
    maxWidth: '80%',
    paddingHorizontal: space.l,
    paddingVertical: space.m,
    borderRadius: radius.m,
    backgroundColor: colors.overlay,
  },
  exitTipText: {...type.body, textAlign: 'center'},
  poorText: {fontSize: s(20), fontWeight: '700', color: colors.warning},
});
