import pino from "pino";

import type { AppConfig } from "./config.js";

const UTC_PLUS_8_MS = 8 * 60 * 60 * 1000;

function formatLogTimeUtcPlus8(date = new Date()): string {
  const utcPlus8 = new Date(date.getTime() + UTC_PLUS_8_MS);
  return utcPlus8.toISOString().replace("Z", "+08:00");
}

export function createLogger(config: AppConfig) {
  return pino({
    level: config.logLevel,
    base: { siteId: config.siteId },
    timestamp: () => `,"time":"${formatLogTimeUtcPlus8()}"`,
  });
}

export type Logger = ReturnType<typeof createLogger>;
