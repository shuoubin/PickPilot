import type { Document, MongoClient, Timestamp } from "mongodb";

import type { AppConfig } from "./config.js";
import type { TargetApplier } from "./applier.js";
import type { CollectionHandler, SyncMetadata } from "./handlers/types.js";
import type { Logger } from "./logger.js";
import type { ResumeTokenStore } from "./resume-token.js";
import { getBackfillFilter } from "./timestamp-filter.js";

export interface BackfillResult {
  documentsSynced: number;
  operationTime?: Timestamp;
}

export async function captureClusterTime(
  sourceClient: MongoClient,
): Promise<Timestamp | undefined> {
  try {
    const hello = await sourceClient.db().admin().command({ hello: 1 });
    return hello.operationTime as Timestamp | undefined;
  } catch {
    return undefined;
  }
}

export async function runBackfill(options: {
  sourceClient: MongoClient;
  config: AppConfig;
  collectionName: string;
  handler: CollectionHandler;
  applier: TargetApplier;
  tokenStore: ResumeTokenStore;
  logger: Logger;
}): Promise<BackfillResult> {
  const {
    sourceClient,
    config,
    collectionName,
    handler,
    applier,
    tokenStore,
    logger,
  } = options;

  const collection = sourceClient
    .db(config.sourceDbName)
    .collection<Document>(collectionName);

  let lastId: Document["_id"] | undefined;
  let documentsSynced = 0;
  const metadata: SyncMetadata = { siteId: config.siteId };

  logger.info({ collection: collectionName }, "Starting backfill");

  while (true) {
    const filter = {
      ...(lastId ? { _id: { $gt: lastId } } : {}),
      ...getBackfillFilter(collectionName, config.syncMinTimestamp),
    };
    const batch = await collection
      .find(filter)
      .sort({ _id: 1 })
      .limit(config.backfillBatchSize)
      .toArray();

    if (batch.length === 0) {
      break;
    }

    const operations = batch
      .map((document) => handler.toBackfillOperation(document, metadata))
      .filter((operation) => operation !== null);
    if (operations.length > 0) {
      await applier.apply(collectionName, operations);
    }

    lastId = batch[batch.length - 1]._id;
    documentsSynced += batch.length;

    logger.info(
      { collection: collectionName, documentsSynced, lastId },
      "Backfill batch completed",
    );
  }

  const operationTime = await captureClusterTime(sourceClient);
  await tokenStore.markBackfillCompleted(collectionName);

  logger.info(
    { collection: collectionName, documentsSynced, operationTime },
    "Backfill completed",
  );

  return { documentsSynced, operationTime };
}

export async function verifyReplicaSet(
  sourceClient: MongoClient,
  logger: Logger,
): Promise<void> {
  try {
    const status = await sourceClient.db().admin().command({
      replSetGetStatus: 1,
    });
    logger.info(
      { set: status.set, members: status.members?.length },
      "Source MongoDB replica set verified",
    );
  } catch (error) {
    throw new Error(
      `Source MongoDB must be a replica set for change streams: ${error instanceof Error ? error.message : String(error)}`,
    );
  }
}
