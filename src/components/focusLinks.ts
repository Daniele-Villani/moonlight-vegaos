import {useCallback, useRef, useState} from 'react';
import {findNodeHandle, type View} from 'react-native';
import {
  type HWEvent,
  useTVEventHandler,
} from '@amazon-devices/react-native-kepler';

export type Direction = 'up' | 'down' | 'left' | 'right';

/**
 * Where the arrows go from an element, overriding the TV's own choice:
 * an element id (from useFocusTarget), or a function that moves focus by
 * script, for targets the TV's focus engine fails to reach on its own
 * (Down from the header into a scrolling list on Vega).
 */
export interface FocusLinks {
  up?: number | (() => void);
  down?: number | (() => void);
  left?: number | (() => void);
  right?: number | (() => void);
  /** Directions in which focus stays put (the edge of a row or list). */
  stop?: Direction[];
}

// Reads the focused element's current links, for the script moves.
type LinksSource = () => FocusLinks | undefined;
let focusedLinks: LinksSource | undefined;
export const setFocusedLinks = (source: LinksSource) => {
  focusedLinks = source;
};
export const clearFocusedLinks = (source: LinksSource) => {
  if (focusedLinks === source) focusedLinks = undefined;
};

const onRemoteKey = (event: HWEvent) => {
  if (event.eventKeyAction !== 0) return;
  const link = focusedLinks?.()?.[event.eventType as Direction];
  if (typeof link === 'function') link();
};

/** Performs the script moves; used once, at the app's root. */
export const useScriptedFocusMoves = () => useTVEventHandler(onRemoteKey);

/**
 * Gives an element an id the remote's arrows can be pointed at: pass the
 * ref to the element, and the id in another element's links. The TV only
 * moves focus to what sits directly in the pressed direction, so for
 * example Up from the content never reaches header buttons placed off to
 * the side without such a link.
 */
export const useFocusTarget = (): [
  (node: View | null) => void,
  number | undefined,
  () => void,
] => {
  const [handle, setHandle] = useState<number | undefined>();
  const node = useRef<(View & {requestTVFocus?: () => void}) | null>(null);
  const ref = useCallback((element: View | null) => {
    node.current = element;
    setHandle(element ? findNodeHandle(element) ?? undefined : undefined);
  }, []);
  const focus = useCallback(() => node.current?.requestTVFocus?.(), []);
  return [ref, handle, focus];
};

/**
 * How many items of this width fit on one row of a screen's content, to
 * know which items are on the first row (their Up goes to the header).
 */
export const itemsPerRow = (
  itemWidth: number,
  gap: number,
  contentWidth: number,
): number => Math.max(1, Math.floor((contentWidth + gap) / (itemWidth + gap)));

/**
 * Links for item `index` of a grid of `count` items, `perRow` to a row:
 * Up from the first row goes to `header`, and Left/Right stop at the ends
 * of each row instead of jumping out to the header buttons.
 */
export const gridLinks = (
  index: number,
  count: number,
  perRow: number,
  header: FocusLinks['up'],
): FocusLinks => {
  const stop: FocusLinks['stop'] = [];
  if (index % perRow === 0) stop.push('left');
  if (index % perRow === perRow - 1 || index === count - 1) stop.push('right');
  return {up: index < perRow ? header : undefined, stop};
};
