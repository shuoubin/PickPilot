export function getEnvValue(
  envs: string[] | undefined,
  key: string,
): string | undefined {
  if (!envs) {
    return undefined;
  }
  const prefix = `${key}=`;
  const match = envs.find((entry) => entry.startsWith(prefix));
  return match?.slice(prefix.length);
}
