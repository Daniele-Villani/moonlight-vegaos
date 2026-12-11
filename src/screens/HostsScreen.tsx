import React, {useCallback, useEffect, useRef, useState} from 'react';
import {
  Dimensions,
  ScrollView,
  StyleSheet,
  Text,
  TextInput,
  View,
} from 'react-native';

import {Button} from '../components/Button';
import {Focusable} from '../components/Focusable';
import {
  gridLinks,
  itemsPerRow,
  type FocusLinks,
  useFocusTarget,
} from '../components/focusLinks';
import {Header} from '../components/Header';
import {Notice} from '../components/Notice';
import {Screen} from '../components/Screen';
import {PairDialog} from './PairDialog';
import {core, errorText, type HostInfo} from '../state/core';
import {useAppState} from '../state/AppState';
import {parseAddress, type SavedHost} from '../state/hosts';
import {colors, radius, space, type, s} from '../theme';

type Status = 'checking' | 'online' | 'offline';

interface Entry {
  host: SavedHost;
  status: Status;
  info?: HostInfo;
}

const toSaved = (info: HostInfo): SavedHost => ({
  address: info.address,
  port: info.port,
  name: info.name,
  uuid: info.uuid,
});

interface Props {
  onOpenHost: (host: SavedHost) => void;
  onOpenSettings: () => void;
}

export const HostsScreen = ({onOpenHost, onOpenSettings}: Props) => {
  const {hosts, saveHost} = useAppState();
  const [entries, setEntries] = useState<Record<string, Entry>>({});
  const [searching, setSearching] = useState(false);
  const [adding, setAdding] = useState(false);
  const [pairing, setPairing] = useState<HostInfo | null>(null);
  const [message, setMessage] = useState<string | null>(null);
  const [headerRef, headerTarget] = useFocusTarget();
  const [firstCardRef, , focusFirstCard] = useFocusTarget();
  const toContent: FocusLinks = {down: focusFirstCard};
  const mounted = useRef(true);
  useEffect(
    () => () => {
      mounted.current = false;
    },
    [],
  );

  // Stores a card; replaces the one under `previousKey` (a PC first known
  // by address, then by its id once it answered).
  const record = useCallback(
    (key: string, entry: Entry, previousKey?: string) => {
      if (!mounted.current) return;
      setEntries((current) => {
        const next = {...current};
        if (previousKey && previousKey !== key) delete next[previousKey];
        next[key] = entry;
        return next;
      });
    },
    [],
  );

  // Looks up one PC and updates its card; returns what it found.
  const check = useCallback(
    async (host: SavedHost): Promise<HostInfo | null> => {
      const key = host.uuid || `${host.address}:${host.port}`;
      record(key, {host, status: 'checking'});
      try {
        const info = await core.getServerInfo(host.address, host.port);
        record(
          info.uuid || key,
          {host: toSaved(info), status: 'online', info},
          key,
        );
        return info;
      } catch {
        record(key, {host, status: 'offline'});
        return null;
      }
    },
    [record],
  );

  const refresh = useCallback(async () => {
    setSearching(true);
    setMessage(null);
    await Promise.all(hosts.map(check));
    try {
      const addresses = await core.discoverHosts(2500);
      const known = new Set(hosts.map((h) => h.address));
      await Promise.all(
        addresses
          .filter((address) => !known.has(address))
          .map((address) =>
            check({address, port: 47989, name: address, uuid: ''}),
          ),
      );
    } catch {
      // Discovery is a convenience; the user can add a PC by address.
    }
    if (mounted.current) setSearching(false);
  }, [check, hosts]);

  // Runs once the saved PCs are known, and again if the list changes.
  const hostKey = hosts.map((h) => h.uuid).join(',');
  useEffect(() => {
    refresh();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [hostKey]);

  const select = (entry: Entry) => {
    if (entry.status === 'checking') return;
    if (entry.status === 'offline' || !entry.info) {
      setMessage(
        `${entry.host.name} isn't answering. Check that the PC is on and Sunshine is running.`,
      );
      return;
    }
    if (!entry.info.paired) {
      setPairing(entry.info);
      return;
    }
    saveHost(toSaved(entry.info));
    onOpenHost(toSaved(entry.info));
  };

  const list = Object.values(entries).sort((a, b) =>
    a.host.name.localeCompare(b.host.name),
  );

  return (
    <Screen>
      <Header
        title="Moonlight VegaOS"
        subtitle={
          searching
            ? 'Looking for PCs on your network…'
            : 'Choose a PC to stream from'
        }
        actions={
          <>
            <Button
              label="Refresh"
              onPress={refresh}
              busy={searching}
              targetRef={headerRef}
              links={toContent}
            />
            <Button
              label="Add PC"
              onPress={() => setAdding(true)}
              links={toContent}
            />
            <Button
              label="Settings"
              onPress={onOpenSettings}
              links={toContent}
            />
          </>
        }
      />

      {message ? <Text style={styles.message}>{message}</Text> : null}

      {adding ? (
        <AddHostPanel
          onCancel={() => setAdding(false)}
          onFound={(info) => {
            setAdding(false);
            record(info.uuid, {host: toSaved(info), status: 'online', info});
            if (info.paired) {
              saveHost(toSaved(info));
            } else {
              setPairing(info);
            }
          }}
        />
      ) : null}

      {list.length === 0 && !searching && !adding ? (
        <Notice
          title="No PCs found yet"
          detail="Make sure Sunshine is running on your PC and that both are on the same network. You can also add a PC by its IP address.">
          <Button
            label="Add PC"
            variant="primary"
            onPress={() => setAdding(true)}
            preferredFocus
          />
        </Notice>
      ) : null}

      <ScrollView>
        <View style={styles.grid}>
          {list.map((entry, index) => (
            <HostCard
              key={entry.host.uuid || entry.host.address}
              entry={entry}
              preferredFocus={index === 0 && !adding}
              targetRef={index === 0 ? firstCardRef : undefined}
              links={gridLinks(index, list.length, CARDS_PER_ROW, headerTarget)}
              onPress={() => select(entry)}
            />
          ))}
        </View>
      </ScrollView>

      {pairing ? (
        <PairDialog
          host={pairing}
          onCancel={() => setPairing(null)}
          onPaired={() => {
            const saved = toSaved(pairing);
            setPairing(null);
            saveHost(saved);
            onOpenHost(saved);
          }}
        />
      ) : null}
    </Screen>
  );
};

const CARD_WIDTH = s(420);
const CARDS_PER_ROW = itemsPerRow(
  CARD_WIDTH,
  space.l,
  Dimensions.get('window').width - 2 * space.screenX,
);

const statusText = (entry: Entry): {label: string; color: string} => {
  if (entry.status === 'checking')
    return {label: 'Checking…', color: colors.textMuted};
  if (entry.status === 'offline')
    return {label: 'Offline', color: colors.danger};
  if (!entry.info?.paired) return {label: 'Not paired', color: colors.warning};
  if (entry.info.currentAppId)
    return {label: 'Game running', color: colors.accent};
  return {label: 'Ready', color: colors.success};
};

const HostCard = ({
  entry,
  onPress,
  preferredFocus,
  targetRef,
  links,
}: {
  entry: Entry;
  onPress: () => void;
  preferredFocus: boolean;
  targetRef?: (node: View | null) => void;
  links?: FocusLinks;
}) => {
  const status = statusText(entry);
  return (
    <Focusable
      onPress={onPress}
      preferredFocus={preferredFocus}
      targetRef={targetRef}
      links={links}
      accessibilityLabel={`${entry.host.name}, ${status.label}`}
      style={styles.card}
      focusedStyle={styles.cardFocused}>
      <Text style={styles.cardIcon}>🖥</Text>
      <Text style={type.heading} numberOfLines={1}>
        {entry.host.name}
      </Text>
      <Text style={styles.cardAddress} numberOfLines={1}>
        {entry.host.address}
      </Text>
      <View style={styles.status}>
        <View style={[styles.dot, {backgroundColor: status.color}]} />
        <Text style={[styles.statusText, {color: status.color}]}>
          {status.label}
        </Text>
      </View>
    </Focusable>
  );
};

const AddHostPanel = ({
  onCancel,
  onFound,
}: {
  onCancel: () => void;
  onFound: (info: HostInfo) => void;
}) => {
  const [text, setText] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const add = async () => {
    const parsed = parseAddress(text);
    if (!parsed) {
      setError('Enter an IP address like 192.168.1.20, or a PC name.');
      return;
    }
    setBusy(true);
    setError(null);
    try {
      onFound(await core.getServerInfo(parsed.address, parsed.port));
    } catch (e) {
      setError(`Couldn't reach ${parsed.address}: ${errorText(e)}`);
      setBusy(false);
    }
  };

  return (
    <View style={styles.addPanel}>
      <Text style={type.heading}>Add a PC</Text>
      <Text style={styles.addHint}>
        Type the PC's IP address. You can find it in Sunshine's web page or in
        Windows network settings.
      </Text>
      <View style={styles.addRow}>
        <TextInput
          style={styles.input}
          value={text}
          onChangeText={setText}
          onSubmitEditing={add}
          placeholder="192.168.1.20"
          aria-label="PC address"
          accessibilityHint="Type the IP address of the PC running Sunshine"
          placeholderTextColor={colors.textFaint}
          autoCapitalize="none"
          autoCorrect={false}
          hasTVPreferredFocus
        />
        <Button label="Add" variant="primary" onPress={add} busy={busy} />
        <Button label="Cancel" onPress={onCancel} />
      </View>
      {error ? <Text style={styles.error}>{error}</Text> : null}
    </View>
  );
};

const styles = StyleSheet.create({
  grid: {
    flexDirection: 'row',
    flexWrap: 'wrap',
    gap: space.l,
    paddingBottom: space.xl,
  },
  card: {
    width: CARD_WIDTH,
    height: s(250),
    padding: space.l,
    borderRadius: radius.l,
    backgroundColor: colors.surface,
    justifyContent: 'flex-end',
  },
  cardFocused: {backgroundColor: colors.surfaceFocused},
  cardIcon: {fontSize: s(44), marginBottom: 'auto'},
  cardAddress: {...type.caption, marginTop: space.xs},
  status: {flexDirection: 'row', alignItems: 'center', marginTop: space.s},
  dot: {width: s(14), height: s(14), borderRadius: s(7), marginRight: space.s},
  statusText: {fontSize: s(21), fontWeight: '700'},
  message: {...type.body, color: colors.warning, marginBottom: space.m},
  addPanel: {
    padding: space.l,
    borderRadius: radius.l,
    backgroundColor: colors.surface,
    marginBottom: space.l,
  },
  addHint: {...type.caption, marginTop: space.xs, marginBottom: space.m},
  addRow: {flexDirection: 'row', alignItems: 'center', gap: space.m},
  input: {
    flex: 1,
    height: s(68),
    paddingHorizontal: space.m,
    borderRadius: radius.m,
    borderWidth: s(4),
    borderColor: colors.surfaceFocused,
    backgroundColor: colors.background,
    color: colors.text,
    fontSize: s(26),
  },
  error: {...type.body, color: colors.danger, marginTop: space.m},
});
