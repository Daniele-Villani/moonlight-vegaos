import React, {useCallback, useEffect, useState} from 'react';
import {BackHandler, StatusBar, StyleSheet, Text, View} from 'react-native';

import {useScriptedFocusMoves} from './components/focusLinks';
import {GamepadRouter} from './hooks/GamepadRouter';
import {AppsScreen} from './screens/AppsScreen';
import {HostsScreen} from './screens/HostsScreen';
import {SettingsScreen} from './screens/SettingsScreen';
import {StreamScreen} from './screens/StreamScreen';
import {AppStateProvider, useAppState} from './state/AppState';
import type {HostApp} from './state/core';
import type {SavedHost} from './state/hosts';
import {colors, radius, space, type, s} from './theme';

type Route =
  | {name: 'hosts'}
  | {name: 'settings'}
  | {name: 'apps'; host: SavedHost}
  | {name: 'stream'; host: SavedHost; app: HostApp};

const Navigator = () => {
  useScriptedFocusMoves();
  const {loaded} = useAppState();
  const [route, setRoute] = useState<Route>({name: 'hosts'});
  const [banner, setBanner] = useState<string | null>(null);

  const goHome = useCallback(() => setRoute({name: 'hosts'}), []);

  // Back on list screens; the stream screen and dialogs handle their own.
  useEffect(() => {
    if (route.name === 'stream') return;
    const subscription = BackHandler.addEventListener(
      'hardwareBackPress',
      () => {
        if (route.name === 'hosts') return false; // Leave the app.
        goHome();
        return true;
      },
    );
    return () => subscription.remove();
  }, [route.name, goHome]);

  useEffect(() => {
    if (!banner) return;
    const timer = setTimeout(() => setBanner(null), 10000);
    return () => clearTimeout(timer);
  }, [banner]);

  if (!loaded) return <View style={styles.root} />;

  let screen: React.ReactNode;
  switch (route.name) {
    case 'hosts':
      screen = (
        <HostsScreen
          onOpenHost={(host) => setRoute({name: 'apps', host})}
          onOpenSettings={() => setRoute({name: 'settings'})}
        />
      );
      break;
    case 'settings':
      screen = <SettingsScreen onBack={goHome} />;
      break;
    case 'apps':
      screen = (
        <AppsScreen
          // Fresh screen each visit, so the running game is re-read.
          key={Date.now()}
          host={route.host}
          onBack={goHome}
          onLaunch={(app) => {
            setBanner(null);
            setRoute({name: 'stream', host: route.host, app});
          }}
        />
      );
      break;
    case 'stream':
      screen = (
        <StreamScreen
          host={route.host}
          app={route.app}
          onExit={(message) => {
            if (message) setBanner(message);
            setRoute({name: 'apps', host: route.host});
          }}
        />
      );
      break;
  }

  return (
    <View style={styles.root}>
      {screen}
      {banner && route.name !== 'stream' ? (
        <View style={styles.banner} pointerEvents="none">
          <Text style={styles.bannerTitle}>The stream ended</Text>
          <Text style={styles.bannerText}>{banner}</Text>
        </View>
      ) : null}
    </View>
  );
};

export const App = () => (
  <AppStateProvider>
    <GamepadRouter>
      <StatusBar hidden />
      <Navigator />
    </GamepadRouter>
  </AppStateProvider>
);

const styles = StyleSheet.create({
  root: {flex: 1, backgroundColor: colors.background},
  banner: {
    position: 'absolute',
    left: space.screenX,
    right: space.screenX,
    bottom: space.l,
    padding: space.m,
    borderRadius: radius.m,
    borderWidth: s(2),
    borderColor: colors.danger,
    backgroundColor: colors.surface,
  },
  bannerTitle: {...type.label},
  bannerText: {...type.caption, marginTop: space.xs},
});
