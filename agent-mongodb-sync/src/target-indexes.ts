import type { MongoClient } from "mongodb";

import type { AppConfig } from "./config.js";
import type { Logger } from "./logger.js";

export async function ensureTargetIndexes(
  targetClient: MongoClient,
  config: AppConfig,
  logger: Logger,
): Promise<void> {
  const db = targetClient.db(config.targetDbName);

  for (const collectionName of config.syncCollections) {
    const exists = await db
      .listCollections({ name: collectionName }, { nameOnly: true })
      .hasNext();

    if (!exists) {
      // createCollection also creates the default unique _id index.
      await db.createCollection(collectionName);
    }

    logger.info(
      { collection: collectionName, db: config.targetDbName, created: !exists },
      "Target collection _id index ready",
    );
  }
}
