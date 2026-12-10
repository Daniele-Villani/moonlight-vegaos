import React, {useEffect, useRef, useState} from 'react';
import {Pressable, type StyleProp, StyleSheet, type View, type ViewStyle} from 'react-native';

import {colors, FOCUS_RING_WIDTH} from '../theme';

interface Props {
  onPress?: () => void;
  onFocus?: () => void;
  disabled?: boolean;
  /** Takes focus when it appears. */
  preferredFocus?: boolean;
  style?: StyleProp<ViewStyle>;
  /** Only colours may differ here: never sizes, borders widths or transforms. */
  focusedStyle?: StyleProp<ViewStyle>;
  accessibilityLabel?: string;
  testID?: string;
  children: React.ReactNode | ((focused: boolean) => React.ReactNode);
}

type FocusableView = View & {requestTVFocus?: () => void};

/**
 * Base of every selectable element. The focus ring is always drawn (in a
 * transparent colour when unfocused) and nothing is scaled, so moving the
 * selector never moves anything on screen.
 */
export const Focusable = ({
  onPress,
  onFocus,
  disabled = false,
  preferredFocus = false,
  style,
  focusedStyle,
  accessibilityLabel,
  testID,
  children,
}: Props) => {
  const [focused, setFocused] = useState(false);
  const ref = useRef<FocusableView>(null);

  useEffect(() => {
    if (!preferredFocus) return;
    const frame = requestAnimationFrame(() => ref.current?.requestTVFocus?.());
    return () => cancelAnimationFrame(frame);
  }, [preferredFocus]);

  return (
    <Pressable
      ref={ref}
      focusable={!disabled}
      disabled={disabled}
      hasTVPreferredFocus={preferredFocus}
      role="button"
      aria-label={accessibilityLabel}
      aria-disabled={disabled}
      accessibilityHint="Press select to open"
      testID={testID}
      onPress={onPress}
      onFocus={() => {
        setFocused(true);
        onFocus?.();
      }}
      onBlur={() => setFocused(false)}
      style={[
        styles.base,
        style,
        focused && styles.focused,
        focused && focusedStyle,
        disabled && styles.disabled,
      ]}>
      {typeof children === 'function' ? children(focused) : children}
    </Pressable>
  );
};

const styles = StyleSheet.create({
  base: {
    borderWidth: FOCUS_RING_WIDTH,
    borderColor: 'transparent',
  },
  focused: {
    borderColor: colors.focusRing,
  },
  disabled: {
    opacity: 0.4,
  },
});
