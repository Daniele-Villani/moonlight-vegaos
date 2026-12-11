import React from 'react';
import {StyleSheet, Text, View} from 'react-native';

import {colors, space, type, s} from '../theme';

interface Props {
  title: string;
  subtitle?: string;
  actions?: React.ReactNode;
}

export const Header = ({title, subtitle, actions}: Props) => (
  <View style={styles.header}>
    <View style={styles.titles}>
      <Text style={type.title} numberOfLines={1}>
        {title}
      </Text>
      {subtitle ? (
        <Text style={styles.subtitle} numberOfLines={1}>
          {subtitle}
        </Text>
      ) : null}
    </View>
    {actions ? <View style={styles.actions}>{actions}</View> : null}
  </View>
);

const styles = StyleSheet.create({
  header: {
    flexDirection: 'row',
    alignItems: 'center',
    marginBottom: space.l,
    minHeight: s(96),
  },
  titles: {flex: 1},
  subtitle: {...type.caption, marginTop: space.xs, color: colors.textMuted},
  actions: {flexDirection: 'row', gap: space.m},
});
