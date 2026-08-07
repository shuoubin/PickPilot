export const NECESSI_CONTAINER_PREFIX = "necessi_";

/**
 * Extract version from a necessi container name.
 * "necessi_ws1_1.0.0" -> "1.0.0"
 * Returns "" for names that don't match the expected pattern.
 */
export function extractVersionFromContainerName(name?: string | null): string {
  if (!name || !name.startsWith(NECESSI_CONTAINER_PREFIX)) return "";
  const rest = name.slice(NECESSI_CONTAINER_PREFIX.length);
  const idx = rest.lastIndexOf("_");
  return idx >= 0 ? rest.slice(idx + 1) : "";
}
