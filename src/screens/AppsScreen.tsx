import React, {useCallback, useEffect, useRef, useState} from 'react';
import {Image, ScrollView, StyleSheet, Text, View} from 'react-native';

import {Button} from '../components/Button';
import {Focusable} from '../components/Focusable';
import {Header} from '../components/Header';
import {Notice} from '../components/Notice';
import {Screen} from '../components/Screen';
import {core, errorText, type HostApp} from '../state/core';
import {useAppState} from '../state/AppState';
import type {SavedHost} from '../state/hosts';
import {colors, radius, space, type} from '../theme';

interface Props {
  host: SavedHost;
  onLaunch: (app: HostApp) => void;
  onBack: () => void;
}

type Load =
  | {state: 'loading'}
  | {state: 'ready'; apps: HostApp[]}
  | {state: 'error'; message: string; notPaired: boolean};

export const AppsScreen = ({host, onLaunch, onBack}: Props) => {
  const {forgetHost} = useAppState();
  const [load, setLoad] = useState<Load>({state: 'loading'});
  const [art, setArt] = useState<Record<number, string>>({});
  const [quitting, setQuitting] = useState(false);
  const [confirmUnpair, setConfirmUnpair] = useState(false);
  const mounted = useRef(true);
  useEffect(() => () => {
    mounted.current = false;
  }, []);

  const fetchApps = useCallback(async () => {
    setLoad({state: 'loading'});
    try {
      const apps = await core.getApps(host.address, host.port);
      if (!mounted.current) return;
      setLoad({state: 'ready', apps});
      // Cover images one at a time, so the list appears straight away.
      for (const app of apps) {
        const image = await core.getBoxArt(host.address, host.port, app.id).catch(() => '');
        if (!mounted.current) return;
        if (image) setArt(current => ({...current, [app.id]: image}));
      }
    } catch (e) {
      if (!mounted.current) return;
      const message = errorText(e);
      setLoad({state: 'error', message, notPaired: /not paired|pair with it again/i.test(message)});
    }
  }, [host.address, host.port]);

  useEffect(() => {
    fetchApps();
  }, [fetchApps]);

  const quitRunning = async () => {
    setQuitting(true);
    try {
      await core.quitApp(host.address, host.port);
      // Re-reading the list also refreshes which app is running.
      await fetchApps();
    } catch (e) {
      if (mounted.current) setLoad({state: 'error', message: errorText(e), notPaired: false});
    } finally {
      if (mounted.current) setQuitting(false);
    }
  };

  const unpair = async () => {
    await core.unpair(host.address, host.port).catch(() => {});
    forgetHost(host.uuid);
    onBack();
  };

  const running = load.state === 'ready' ? load.apps.find(app => app.running) : undefined;

  return (
    <Screen>
      <Header
        title={host.name}
        subtitle={running ? `${running.title} is running` : host.address}
        actions={
          <>
            {running ? (
              <Button label="Quit game" variant="danger" onPress={quitRunning} busy={quitting} />
            ) : null}
            <Button label="Unpair" onPress={() => setConfirmUnpair(true)} />
            <Button label="Back" onPress={onBack} />
          </>
        }
      />

      {confirmUnpair ? (
        <Notice
          title={`Unpair from ${host.name}?`}
          detail="This TV will need a new PIN to stream from this PC again. To also remove the TV from the PC, delete it in Sunshine's PIN page.">
          <Button label="Unpair" variant="danger" onPress={unpair} />
          <Button label="Cancel" onPress={() => setConfirmUnpair(false)} preferredFocus />
        </Notice>
      ) : load.state === 'loading' ? (
        <Notice title="Loading games…" busy />
      ) : load.state === 'error' ? (
        <Notice title="Couldn't load the game list" detail={load.message} tone="error">
          <Button label="Try again" variant="primary" onPress={fetchApps} preferredFocus />
          {load.notPaired ? (
            <Button label="Pair again" onPress={unpair} />
          ) : null}
        </Notice>
      ) : load.apps.length === 0 ? (
        <Notice
          title="No games on this PC"
          detail="Add applications in Sunshine's web page on the PC, then come back.">
          <Button label="Refresh" onPress={fetchApps} preferredFocus />
        </Notice>
      ) : (
        <ScrollView contentContainerStyle={styles.grid}>
          {load.apps.map((app, index) => (
            <AppTile
              key={app.id}
              app={app}
              image={art[app.id]}
              preferredFocus={running ? app.running : index === 0}
              onPress={() => onLaunch(app)}
            />
          ))}
        </ScrollView>
      )}
    </Screen>
  );
};

const AppTile = ({
  app,
  image,
  preferredFocus,
  onPress,
}: {
  app: HostApp;
  image?: string;
  preferredFocus: boolean;
  onPress: () => void;
}) => (
  <View style={styles.tileColumn}>
    <Focusable
      onPress={onPress}
      preferredFocus={preferredFocus}
      accessibilityLabel={app.running ? `${app.title}, running` : app.title}
      style={styles.tile}>
      {image ? (
        <Image source={{uri: image}} style={styles.art} resizeMode="cover" />
      ) : (
        <View style={[styles.art, styles.artPlaceholder]}>
          <Text style={styles.placeholderText} numberOfLines={3}>
            {app.title}
          </Text>
        </View>
      )}
      {app.running ? (
        <View style={styles.badge}>
          <Text style={styles.badgeText}>Running</Text>
        </View>
      ) : null}
    </Focusable>
    <Text style={styles.title} numberOfLines={1}>
      {app.title}
    </Text>
  </View>
);

const TILE_WIDTH = 270;
const ART_HEIGHT = 360; // Sunshine's cover images are 3:4.

const styles = StyleSheet.create({
  grid: {
    flexDirection: 'row',
    flexWrap: 'wrap',
    gap: space.l,
    paddingBottom: space.xl,
  },
  tileColumn: {width: TILE_WIDTH + 8},
  tile: {
    borderRadius: radius.m + 4,
    overflow: 'hidden',
  },
  art: {
    width: TILE_WIDTH,
    height: ART_HEIGHT,
    borderRadius: radius.m,
    backgroundColor: colors.surfaceRaised,
  },
  artPlaceholder: {alignItems: 'center', justifyContent: 'center', padding: space.m},
  placeholderText: {...type.heading, textAlign: 'center'},
  badge: {
    position: 'absolute',
    top: space.s,
    left: space.s,
    paddingHorizontal: space.s,
    paddingVertical: 4,
    borderRadius: radius.s,
    backgroundColor: colors.accentStrong,
  },
  badgeText: {fontSize: 18, fontWeight: '800', color: colors.text},
  title: {...type.label, marginTop: space.s, paddingHorizontal: 4},
});
