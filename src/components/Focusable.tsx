import React, {useCallback, useEffect, useRef, useState} from 'react';
import {
  findNodeHandle,
  Pressable,
  type StyleProp,
  StyleSheet,
  type View,
  type ViewStyle,
} from 'react-native';

import {colors, FOCUS_RING_WIDTH} from '../theme';
import {
  clearFocusedLinks,
  type Direction,
  type FocusLinks,
  setFocusedLinks,
} from './focusLinks';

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
  /** Overrides where the arrows go from here. */
  links?: FocusLinks;
  /** Receives the element, e.g. from useFocusTarget. */
  targetRef?: (node: View | null) => void;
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
  links,
  targetRef,
  children,
}: Props) => {
  const [focused, setFocused] = useState(false);
  const ref = useRef<FocusableView | null>(null);
  // Its own id, for links that stop focus here.
  const [self, setSelf] = useState<number | undefined>();
  // Stable, so re-renders don't detach and re-attach the element (which
  // briefly clears the links pointing at it).
  const targetRefLatest = useRef(targetRef);
  targetRefLatest.current = targetRef;
  const attach = useCallback((node: FocusableView | null) => {
    ref.current = node;
    targetRefLatest.current?.(node);
    setSelf(node ? findNodeHandle(node) ?? undefined : undefined);
  }, []);
  const linksLatest = useRef(links);
  linksLatest.current = links;
  const readLinks = useCallback(() => linksLatest.current, []);
  // A scripted move also stops the TV's own move in that direction.
  const next = (direction: Direction) => {
    const link = links?.[direction];
    return links?.stop?.includes(direction) || typeof link === 'function'
      ? self
      : link;
  };

  useEffect(() => {
    if (!preferredFocus) return;
    const frame = requestAnimationFrame(() => ref.current?.requestTVFocus?.());
    return () => cancelAnimationFrame(frame);
  }, [preferredFocus]);

  return (
    <Pressable
      ref={attach}
      // Pressable hands these on to its view, which Vega's focus engine reads.
      {...({
        nextFocusUp: next('up'),
        nextFocusDown: next('down'),
        nextFocusLeft: next('left'),
        nextFocusRight: next('right'),
      } as object)}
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
        setFocusedLinks(readLinks);
        onFocus?.();
      }}
      onBlur={() => {
        setFocused(false);
        clearFocusedLinks(readLinks);
      }}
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
