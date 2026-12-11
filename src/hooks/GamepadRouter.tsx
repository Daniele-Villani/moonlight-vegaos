import React, {
  createContext,
  useCallback,
  useContext,
  useEffect,
  useRef,
  useState,
} from 'react';
import {
  type GamepadEvent,
  useGamepadEventHandler,
} from '@amazon-devices/react-native-kepler';

type Handler = (event: GamepadEvent) => void;

const GamepadContext = createContext<(handler: Handler | null) => void>(
  () => {},
);

/**
 * Owns the app's one controller listener, at the root where it is never
 * unmounted. While a listener is registered Vega stops turning the
 * controller into remote presses, so it is switched on only while a screen
 * takes the controller (the stream) and off as soon as it lets go.
 *
 * (Vega's hook never removes its listener when the component using it
 * unmounts, and switching it off just before a screen closes can lose the
 * race with the close: either way the controller stays captured and can't
 * move around the app any more.)
 */
export const GamepadRouter = ({children}: {children: React.ReactNode}) => {
  const handler = useRef<Handler | null>(null);
  const [taken, setTaken] = useState(false);

  const dispatch = useCallback(
    (event: GamepadEvent) => handler.current?.(event),
    [],
  );
  const {setEnabled} = useGamepadEventHandler(dispatch);
  // The hook subscribes as soon as it mounts; keep it off until taken.
  useEffect(() => setEnabled(taken), [taken, setEnabled]);

  const take = useCallback((next: Handler | null) => {
    handler.current = next;
    setTaken(next !== null);
  }, []);

  return (
    <GamepadContext.Provider value={take}>{children}</GamepadContext.Provider>
  );
};

/**
 * Sends every controller event to `handler` while the calling screen is
 * mounted, and gives the controller back to the app when it unmounts.
 * `handler` must be stable.
 */
export const useTakeGamepad = (handler: Handler) => {
  const take = useContext(GamepadContext);
  useEffect(() => {
    take(handler);
    return () => take(null);
  }, [take, handler]);
};
