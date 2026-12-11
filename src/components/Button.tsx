import React from 'react';
import {ActivityIndicator, StyleSheet, Text, View} from 'react-native';

import {colors, radius, space, s} from '../theme';
import {Focusable} from './Focusable';
import type {FocusLinks} from './focusLinks';

interface Props {
  label: string;
  onPress: () => void;
  variant?: 'primary' | 'secondary' | 'danger';
  disabled?: boolean;
  busy?: boolean;
  preferredFocus?: boolean;
  testID?: string;
  links?: FocusLinks;
  targetRef?: (node: View | null) => void;
}

export const Button = ({
  label,
  onPress,
  variant = 'secondary',
  disabled = false,
  busy = false,
  preferredFocus,
  testID,
  links,
  targetRef,
}: Props) => (
  <Focusable
    onPress={onPress}
    disabled={disabled || busy}
    preferredFocus={preferredFocus}
    accessibilityLabel={label}
    testID={testID}
    links={links}
    targetRef={targetRef}
    style={[styles.button, styles[variant]]}
    focusedStyle={focusedStyles[variant]}>
    {(focused) => (
      <View style={styles.content}>
        {/* Always laid out, so the label never moves when busy toggles. */}
        <ActivityIndicator
          size="small"
          color={colors.text}
          style={[styles.spinner, !busy && styles.hidden]}
        />
        <Text
          style={[
            styles.label,
            focused && variant === 'secondary' && styles.labelFocused,
          ]}>
          {label}
        </Text>
        <View style={styles.spinner} />
      </View>
    )}
  </Focusable>
);

const styles = StyleSheet.create({
  button: {
    height: s(68),
    minWidth: s(220),
    paddingHorizontal: space.m,
    borderRadius: radius.m,
    justifyContent: 'center',
  },
  primary: {backgroundColor: colors.accentStrong},
  secondary: {backgroundColor: colors.surfaceRaised},
  danger: {backgroundColor: '#4a1f26'},
  content: {
    flexDirection: 'row',
    alignItems: 'center',
    justifyContent: 'center',
  },
  spinner: {width: s(28), marginHorizontal: space.xs},
  hidden: {opacity: 0},
  label: {fontSize: s(23), fontWeight: '700', color: colors.text},
  labelFocused: {color: colors.text},
});

const focusedStyles = StyleSheet.create({
  primary: {backgroundColor: colors.accent},
  secondary: {backgroundColor: colors.surfaceFocused},
  danger: {backgroundColor: '#7a2a35'},
});
