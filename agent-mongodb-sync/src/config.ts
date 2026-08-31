import { isValidTimestampFormat } from "./timestamp-filter.js";

export interface AppConfig {
  siteId: string;
  sourceMongoUri: string;
  sourceDbName: string;
  targetMongoUri: string;
  targetDbName: string;
  syncCollections: string[];
  backfillOnStart: boolean;
  backfillBatchSize: number;
  syncDeletes: boolean;
  syncMinTimestamp?: string;
  resumeTokenPath: string;
  healthPort: number;
  logLevel: string;
  reconnectBaseDelayMs: number;
  reconnectMaxDelayMs: number;
  applyMaxRetries: number;
  dataCleanEnabled: boolean;
  dataCleanCollections: string[];
  dataCleanRetentionDays: number;
  dataCleanBatchSize: number;
  dataCleanScheduleHour: number;
  dataCleanScheduleMinute: number;
}

function parseBool(value: string | undefined, defaultValue: boolean): boolean {
  if (value === undefined || value === "") {
    return defaultValue;
  }
  return value.toLowerCase() === "true" || value === "1";
}

function parseIntOrDefault(
  value: string | undefined,
  defaultValue: number,
): number {
  if (value === undefined || value === "") {
    return defaultValue;
  }
  const parsed = Number.parseInt(value, 10);
  return Number.isNaN(parsed) ? defaultValue : parsed;
}

function requireEnv(name: string): string {
  const value = process.env[name];
  if (!value) {
    throw new Error(`Missing required environment variable: ${name}`);
  }
  return value;
}

function parseSyncMinTimestamp(value: string | undefined): string | undefined {
  if (value === undefined || value === "") {
    return undefined;
  }
  if (!isValidTimestampFormat(value)) {
    throw new Error(
      `Invalid SYNC_MIN_TIMESTAMP: expected YYYY-MM-DD_HH:MM:SS.mmm, got "${value}"`,
    );
  }
  return value;
}

export function loadConfig(): AppConfig {
  const defaultCollections =
    "calibration_data,grab_data_detail,params_manager,picture_summary,workstation_info,failed_daily_stats";

  return {
    siteId: requireEnv("SITE_ID"),
    sourceMongoUri: requireEnv("SOURCE_MONGO_URI"),
    sourceDbName: process.env.SOURCE_DB_NAME ?? "necessi",
    targetMongoUri: requireEnv("TARGET_MONGO_URI"),
    targetDbName: process.env.TARGET_DB_NAME ?? "necessi",
    syncCollections: (process.env.SYNC_COLLECTIONS ?? defaultCollections)
      .split(",")
      .map((item) => item.trim())
      .filter(Boolean),
    backfillOnStart: parseBool(process.env.BACKFILL_ON_START, true),
    backfillBatchSize: parseIntOrDefault(process.env.BACKFILL_BATCH_SIZE, 1000),
    syncDeletes: false, // Hardcoded — local deletes (including DataCleaner) must never propagate to cloud.
    syncMinTimestamp: parseSyncMinTimestamp(process.env.SYNC_MIN_TIMESTAMP),
    resumeTokenPath:
      process.env.RESUME_TOKEN_PATH ??
      "/var/lib/agent-mongodb-sync/resume-tokens.json",
    healthPort: parseIntOrDefault(process.env.HEALTH_PORT, 8082),
    logLevel: process.env.LOG_LEVEL ?? "info",
    reconnectBaseDelayMs: parseIntOrDefault(
      process.env.RECONNECT_BASE_DELAY_MS,
      1000,
    ),
    reconnectMaxDelayMs: parseIntOrDefault(
      process.env.RECONNECT_MAX_DELAY_MS,
      60000,
    ),
    applyMaxRetries: parseIntOrDefault(process.env.APPLY_MAX_RETRIES, 5),
    dataCleanEnabled: parseBool(process.env.DATA_CLEAN_ENABLED, true),
    dataCleanCollections: (
      process.env.DATA_CLEAN_COLLECTIONS ??
      "grab_data_detail,picture_summary,packages_info_items ,failed_daily_stats"
    )
      .split(",")
      .map((item) => item.trim())
      .filter(Boolean),
    dataCleanRetentionDays: parseIntOrDefault(
      process.env.DATA_CLEAN_RETENTION_DAYS,
      30,
    ),
    dataCleanBatchSize: parseIntOrDefault(
      process.env.DATA_CLEAN_BATCH_SIZE,
      1000,
    ),
    dataCleanScheduleHour: parseIntOrDefault(
      process.env.DATA_CLEAN_SCHEDULE_HOUR,
      3,
    ),
    dataCleanScheduleMinute: parseIntOrDefault(
      process.env.DATA_CLEAN_SCHEDULE_MINUTE,
      0,
    ),
  };
}
