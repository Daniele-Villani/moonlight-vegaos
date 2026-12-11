import React from 'react';
import {ActivityIndicator, StyleSheet, Text, View} from 'react-native';

import {colors, radius, space, type, s} from '../theme';

interface Props {
  title: string;
  detail?: string;
  tone?: 'info' | 'error';
  busy?: boolean;
  children?: React.ReactNode;
}

/** An empty-state, loading or error panel. */
export const Notice = ({
  title,
  detail,
  tone = 'info',
  busy = false,
  children,
}: Props) => (
  <View style={[styles.notice, tone === 'error' && styles.error]}>
    {busy ? (
      <ActivityIndicator
        size="large"
        color={colors.accent}
        style={styles.spinner}
      />
    ) : null}
    <Text style={styles.title}>{title}</Text>
    {detail ? <Text style={styles.detail}>{detail}</Text> : null}
    {children ? <View style={styles.actions}>{children}</View> : null}
  </View>
);

const styles = StyleSheet.create({
  notice: {
    alignSelf: 'center',
    alignItems: 'center',
    maxWidth: s(1100),
    padding: space.xl,
    borderRadius: radius.l,
    backgroundColor: colors.surface,
  },
  error: {borderWidth: s(2), borderColor: colors.danger},
  spinner: {marginBottom: space.m},
  title: {...type.heading, textAlign: 'center'},
  detail: {
    ...type.body,
    color: colors.textMuted,
    textAlign: 'center',
    marginTop: space.s,
  },
  actions: {flexDirection: 'row', gap: space.m, marginTop: space.l},
});
