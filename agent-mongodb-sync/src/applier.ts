import type { AnyBulkWriteOperation, Collection, Document } from "mongodb";

import type { AppConfig } from "./config.js";
import type { Logger } from "./logger.js";

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

export class TargetApplier {
  constructor(
    private readonly targetCollection: (name: string) => Collection<Document>,
    private readonly config: AppConfig,
    private readonly logger: Logger,
  ) {}

  async apply(
    collectionName: string,
    operations: AnyBulkWriteOperation<Document>[],
  ): Promise<void> {
    if (operations.length === 0) {
      return;
    }

    const collection = this.targetCollection(collectionName);
    let attempt = 0;

    while (attempt < this.config.applyMaxRetries) {
      try {
        await collection.bulkWrite(operations, { ordered: false });
        return;
      } catch (error) {
        attempt += 1;
        if (attempt >= this.config.applyMaxRetries) {
          this.logger.error(
            { err: error, collection: collectionName, attempt },
            "Failed to apply sync operations",
          );
          throw error;
        }
        const delayMs = Math.min(
          this.config.reconnectBaseDelayMs * 2 ** (attempt - 1),
          this.config.reconnectMaxDelayMs,
        );
        this.logger.warn(
          { err: error, collection: collectionName, attempt, delayMs },
          "Retrying apply after failure",
        );
        await sleep(delayMs);
      }
    }
  }
}
