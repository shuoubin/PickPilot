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

export function buildWorkstationAppLink(
  vip: string | undefined,
  envs: string[] | undefined,
): string | undefined {
  if (!vip) {
    return undefined;
  }
  const appPort = getEnvValue(envs, "APP_PORT");
  if (!appPort) {
    return undefined;
  }
  return `http://${vip}:${appPort}`;
}
