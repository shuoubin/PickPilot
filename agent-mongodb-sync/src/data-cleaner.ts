import type { Collection, Document, MongoClient } from "mongodb";

import type { Logger } from "./logger.js";
import { toSyncClusterTimeUtcPlus8 } from "./handlers/types.js";

/**
 * Timestamp-field mapping for collections that support time-based cleanup.
 * The timestamp values use the format YYYY-MM-DD_HH:MM:SS.mmm, which
 * supports natural lexicographic ordering for $lt comparisons.
 */
const CLEAN_COLLECTION_TIMESTAMP_FIELDS: Record<string, string> = {
  grab_data_detail: "current_stamp_str",
  picture_summary: "timestamp",
  packages_info_items: "timestamp",
  failed_daily_stats: "timestamp",
};

export interface DataCleanerConfig {
  /** Whether periodic data cleaning is enabled. */
  enabled: boolean;
  /** Source database name. */
  sourceDbName: string;
  /** Collections to clean (must have a corresponding timestamp field). */
  collections: string[];
  /** Delete documents older than this many days. */
  retentionDays: number;
  /** Number of documents to delete per batch. */
  batchSize: number;
  /** Hour of day to run (0–23). */
  scheduleHour: number;
  /** Minute of hour to run (0–59). */
  scheduleMinute: number;
}

/**
 * Format a Date as YYYY-MM-DD_HH:MM:SS.mmm (the project-wide timestamp
 * format).  String comparison on this format is chronological.
 */
function formatTimestamp(date: Date): string {
  const yyyy = date.getFullYear();
  const mm = String(date.getMonth() + 1).padStart(2, "0");
  const dd = String(date.getDate()).padStart(2, "0");
  const hh = String(date.getHours()).padStart(2, "0");
  const min = String(date.getMinutes()).padStart(2, "0");
  const ss = String(date.getSeconds()).padStart(2, "0");
  const mmm = String(date.getMilliseconds()).padStart(3, "0");
  return `${yyyy}-${mm}-${dd}_${hh}:${min}:${ss}.${mmm}`;
}

/**
 * Compute the cutoff timestamp: now minus retentionDays.
 */
function computeCutoff(retentionDays: number): string {
  const cutoff = toSyncClusterTimeUtcPlus8(new Date());
  cutoff.setDate(cutoff.getDate() - retentionDays);
  return formatTimestamp(cutoff);
}

export class DataCleaner {
  private timer: ReturnType<typeof setTimeout> | undefined;
  private running = false;

  constructor(
    private readonly sourceClient: MongoClient,
    private readonly config: DataCleanerConfig,
    private readonly logger: Logger,
  ) {}

  /**
   * Schedule the first clean run at the configured hour/minute, then
   * repeat every 24 hours.
   */
  start(): void {
    if (!this.config.enabled) {
      this.logger.info("Data cleaner is disabled, skipping");
      return;
    }

    const validCollections = this.config.collections.filter((name) =>
      Object.hasOwn(CLEAN_COLLECTION_TIMESTAMP_FIELDS, name),
    );

    if (validCollections.length === 0) {
      this.logger.warn(
        { configured: this.config.collections },
        "No collections have a known timestamp field, cleaner will not run",
      );
      return;
    }

    // Use only collections that we know how to clean.
    this.config.collections = validCollections;

    const delayMs = this.computeInitialDelay();
    this.logger.info(
      {
        collections: this.config.collections,
        retentionDays: this.config.retentionDays,
        scheduleHour: this.config.scheduleHour,
        scheduleMinute: this.config.scheduleMinute,
        firstRunInMs: delayMs,
      },
      "Data cleaner scheduled",
    );

    this.running = true;

    this.timer = setTimeout(() => {
      void this.runClean();
      // After the first run, switch to a fixed 24 h interval.
      this.timer = setInterval(
        () => {
          void this.runClean();
        },
        24 * 60 * 60 * 1000,
      );
    }, delayMs);
  }

  /** Cancel the scheduled timer. */
  stop(): void {
    this.running = false;
    if (this.timer !== undefined) {
      clearTimeout(this.timer);
      clearInterval(this.timer);
      this.timer = undefined;
    }
  }

  // ── internal helpers ────────────────────────────────────────────────

  /**
   * Calculate milliseconds until the next occurrence of scheduleHour:scheduleMinute.
   */
  private computeInitialDelay(): number {
    const now = toSyncClusterTimeUtcPlus8(new Date());
    const next = new Date(now);
    next.setHours(this.config.scheduleHour, this.config.scheduleMinute, 0, 0);
    if (next <= now) {
      next.setDate(next.getDate() + 1);
    }
    return next.getTime() - now.getTime();
  }

  /**
   * Main clean routine — iterate configured collections.
   */
  private async runClean(): Promise<void> {
    if (!this.running) {
      return;
    }

    const cutoff = computeCutoff(this.config.retentionDays);
    this.logger.info(
      { cutoff, collections: this.config.collections },
      "Starting data clean cycle",
    );

    const db = this.sourceClient.db(this.config.sourceDbName);

    for (const collectionName of this.config.collections) {
      const timestampField = CLEAN_COLLECTION_TIMESTAMP_FIELDS[collectionName];
      if (!timestampField) {
        continue;
      }

      try {
        const collection = db.collection<Document>(collectionName);
        const deleted = await this.cleanCollection(
          collection,
          timestampField,
          cutoff,
        );
        this.logger.info(
          { collection: collectionName, deleted, cutoff },
          "Collection clean finished",
        );
      } catch (error) {
        this.logger.error(
          { err: error, collection: collectionName },
          "Failed to clean collection",
        );
        // Continue with the next collection on error.
      }
    }

    this.logger.info("Data clean cycle completed");
  }

  /**
   * Delete documents from a single collection in batches.
   *
   * Uses find-IDs-then-deleteMany to keep each batch small and avoid
   * long-running delete operations on large collections.
   */
  private async cleanCollection(
    collection: Collection<Document>,
    timestampField: string,
    cutoff: string,
  ): Promise<number> {
    let totalDeleted = 0;

    while (true) {
      // 1. Find a batch of candidate document IDs.
      const docs = await collection
        .find({ [timestampField]: { $lt: cutoff } }, { projection: { _id: 1 } })
        .limit(this.config.batchSize)
        .toArray();

      if (docs.length === 0) {
        break;
      }

      // 2. Delete by _id.
      const result = await collection.deleteMany({
        _id: { $in: docs.map((doc) => doc._id) },
      });

      totalDeleted += result.deletedCount;

      this.logger.info(
        {
          collection: collection.collectionName,
          batchDeleted: result.deletedCount,
          totalDeleted,
          cutoff,
        },
        "Clean batch completed",
      );

      // If fewer than batchSize documents were returned, we are done.
      if (docs.length < this.config.batchSize) {
        break;
      }
    }

    return totalDeleted;
  }
}
