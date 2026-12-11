import React, {useEffect, useRef, useState} from 'react';
import {
  ActivityIndicator,
  BackHandler,
  StyleSheet,
  Text,
  View,
} from 'react-native';

import {Button} from '../components/Button';
import {core, errorText, type HostInfo} from '../state/core';
import {colors, radius, space, type, s} from '../theme';

interface Props {
  host: HostInfo;
  onPaired: () => void;
  onCancel: () => void;
}

export const PairDialog = ({host, onPaired, onCancel}: Props) => {
  const [pin, setPin] = useState(() => core.makePin());
  const [error, setError] = useState<string | null>(null);
  const [attempt, setAttempt] = useState(0);
  const active = useRef(true);

  useEffect(() => {
    active.current = true;
    setError(null);
    core
      .pair(host.address, host.port, pin)
      .then(() => {
        if (active.current) onPaired();
      })
      .catch((e) => {
        if (active.current) setError(errorText(e));
      });
    // The host keeps waiting for the PIN for a few minutes; if the dialog
    // closes first its answer is simply ignored.
    return () => {
      active.current = false;
    };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [attempt]);

  useEffect(() => {
    const subscription = BackHandler.addEventListener(
      'hardwareBackPress',
      () => {
        onCancel();
        return true;
      },
    );
    return () => subscription.remove();
  }, [onCancel]);

  const retry = () => {
    setPin(core.makePin());
    setAttempt((n) => n + 1);
  };

  return (
    <View style={styles.backdrop}>
      <View style={styles.dialog}>
        <Text style={type.heading}>Pair with {host.name}</Text>
        {error ? (
          <>
            <Text style={styles.error}>{error}</Text>
            <View style={styles.actions}>
              <Button
                label="Try again"
                variant="primary"
                onPress={retry}
                preferredFocus
              />
              <Button label="Cancel" onPress={onCancel} />
            </View>
          </>
        ) : (
          <>
            <Text style={styles.step}>
              On your PC, open Sunshine's web page
            </Text>
            <Text style={styles.url}>https://localhost:47990</Text>
            <Text style={styles.step}>go to the PIN page, and enter:</Text>
            <View style={styles.pinBox}>
              <Text style={styles.pin}>{pin.split('').join(' ')}</Text>
            </View>
            <View style={styles.waiting}>
              <ActivityIndicator color={colors.accent} />
              <Text style={styles.waitingText}>
                Waiting for the PIN to be entered…
              </Text>
            </View>
            <View style={styles.actions}>
              <Button label="Cancel" onPress={onCancel} preferredFocus />
            </View>
          </>
        )}
      </View>
    </View>
  );
};

const styles = StyleSheet.create({
  backdrop: {
    ...StyleSheet.absoluteFillObject,
    backgroundColor: colors.overlay,
    alignItems: 'center',
    justifyContent: 'center',
  },
  dialog: {
    width: s(900),
    padding: space.xl,
    borderRadius: radius.l,
    backgroundColor: colors.surface,
    alignItems: 'center',
  },
  step: {
    ...type.body,
    color: colors.textMuted,
    marginTop: space.m,
    textAlign: 'center',
  },
  url: {...type.body, color: colors.accent, marginTop: space.xs},
  pinBox: {
    marginTop: space.l,
    paddingHorizontal: space.xl,
    paddingVertical: space.m,
    borderRadius: radius.m,
    backgroundColor: colors.background,
  },
  pin: {
    fontSize: s(96),
    fontWeight: '800',
    color: colors.text,
    letterSpacing: s(8),
  },
  waiting: {
    flexDirection: 'row',
    alignItems: 'center',
    gap: space.s,
    marginTop: space.l,
  },
  waitingText: {...type.caption},
  error: {
    ...type.body,
    color: colors.danger,
    marginTop: space.l,
    textAlign: 'center',
  },
  actions: {flexDirection: 'row', gap: space.m, marginTop: space.l},
});
