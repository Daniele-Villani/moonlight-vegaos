import React, {
  createContext,
  useCallback,
  useContext,
  useEffect,
  useMemo,
  useState,
} from 'react';
import {AsyncStorage} from '@amazon-devices/react-native-kepler';

import {parseHosts, removeHost, upsertHost, type SavedHost} from './hosts';
import {parseSettings, DEFAULT_SETTINGS, type Settings} from './settings';

const HOSTS_KEY = 'hosts.v1';
const SETTINGS_KEY = 'settings.v1';

interface AppStateValue {
  loaded: boolean;
  hosts: SavedHost[];
  saveHost: (host: SavedHost) => void;
  forgetHost: (uuid: string) => void;
  settings: Settings;
  updateSettings: (change: Partial<Settings>) => void;
}

const Context = createContext<AppStateValue | null>(null);

const store = (key: string, value: unknown) => {
  AsyncStorage.setItem(key, JSON.stringify(value)).catch(() => {});
};

export const AppStateProvider = ({children}: {children: React.ReactNode}) => {
  const [loaded, setLoaded] = useState(false);
  const [hosts, setHosts] = useState<SavedHost[]>([]);
  const [settings, setSettings] = useState<Settings>(DEFAULT_SETTINGS);

  useEffect(() => {
    Promise.all([
      AsyncStorage.getItem(HOSTS_KEY),
      AsyncStorage.getItem(SETTINGS_KEY),
    ])
      .then(([storedHosts, storedSettings]) => {
        setHosts(parseHosts(storedHosts));
        setSettings(parseSettings(storedSettings));
      })
      .catch(() => {})
      .finally(() => setLoaded(true));
  }, []);

  const saveHost = useCallback((host: SavedHost) => {
    setHosts((current) => {
      const next = upsertHost(current, host);
      store(HOSTS_KEY, next);
      return next;
    });
  }, []);

  const forgetHost = useCallback((uuid: string) => {
    setHosts((current) => {
      const next = removeHost(current, uuid);
      store(HOSTS_KEY, next);
      return next;
    });
  }, []);

  const updateSettings = useCallback((change: Partial<Settings>) => {
    setSettings((current) => {
      const next = {...current, ...change};
      store(SETTINGS_KEY, next);
      return next;
    });
  }, []);

  const value = useMemo(
    () => ({loaded, hosts, saveHost, forgetHost, settings, updateSettings}),
    [loaded, hosts, saveHost, forgetHost, settings, updateSettings],
  );
  return <Context.Provider value={value}>{children}</Context.Provider>;
};

export const useAppState = (): AppStateValue => {
  const value = useContext(Context);
  if (!value) throw new Error('useAppState outside AppStateProvider');
  return value;
};
