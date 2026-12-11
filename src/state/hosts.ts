/** A PC remembered on this device. */
export interface SavedHost {
  address: string;
  port: number;
  name: string;
  uuid: string;
}

export const DEFAULT_PORT = 47989;

export const parseHosts = (json: string | null): SavedHost[] => {
  if (!json) return [];
  try {
    const raw = JSON.parse(json);
    if (!Array.isArray(raw)) return [];
    return raw.filter(
      (h): h is SavedHost =>
        h &&
        typeof h.address === 'string' &&
        typeof h.port === 'number' &&
        typeof h.name === 'string' &&
        typeof h.uuid === 'string',
    );
  } catch {
    return [];
  }
};

/**
 * Adds or updates a host. The same PC (same uuid) found at a new address
 * replaces the old entry, so a PC whose IP changed isn't listed twice.
 */
export const upsertHost = (
  hosts: SavedHost[],
  host: SavedHost,
): SavedHost[] => {
  const index = hosts.findIndex(
    (h) =>
      (host.uuid && h.uuid === host.uuid) ||
      (h.address === host.address && h.port === host.port),
  );
  if (index < 0) return [...hosts, host];
  const next = hosts.slice();
  next[index] = host;
  return next;
};

export const removeHost = (hosts: SavedHost[], uuid: string): SavedHost[] =>
  hosts.filter((h) => h.uuid !== uuid);

/** "192.168.1.20" or "192.168.1.20:47989" or "pc.local" -> address and port. */
export const parseAddress = (
  text: string,
): {address: string; port: number} | null => {
  const trimmed = text.trim();
  if (!trimmed || /\s/.test(trimmed)) return null;
  const match = /^(\[[^\]]+\]|[^:]+)(?::(\d{1,5}))?$/.exec(trimmed);
  if (!match) return null;
  const port = match[2] ? Number(match[2]) : DEFAULT_PORT;
  if (port < 1 || port > 65535) return null;
  return {address: match[1].replace(/^\[|\]$/g, ''), port};
};
