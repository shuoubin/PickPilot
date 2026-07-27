import { MongoClient } from "mongodb";

import { TargetApplier } from "./applier.js";
import { verifyReplicaSet } from "./backfill.js";
import { loadConfig } from "./config.js";
import { DataCleaner } from "./data-cleaner.js";
import { startHealthServer } from "./health.js";
import { createLogger } from "./logger.js";
import { ResumeTokenStore } from "./resume-token.js";
import { ensureTargetIndexes } from "./target-indexes.js";
import { ChangeStreamWatcher } from "./watcher.js";

async function main(): Promise<void> {
  const config = loadConfig();
  const logger = createLogger(config);

  const sourceClient = new MongoClient(config.sourceMongoUri);
  const targetClient = new MongoClient(config.targetMongoUri);

  await sourceClient.connect();
  await targetClient.connect();
  await verifyReplicaSet(sourceClient, logger);
  await ensureTargetIndexes(targetClient, config, logger);

  logger.info(
    {
      sourceDb: config.sourceDbName,
      targetDb: config.targetDbName,
      collections: config.syncCollections,
    },
    "MongoDB sync agent starting",
  );

  const tokenStore = new ResumeTokenStore(config.resumeTokenPath, logger);
  await tokenStore.load();

  const applier = new TargetApplier(
    (collectionName) =>
      targetClient.db(config.targetDbName).collection(collectionName),
    config,
    logger,
  );

  const watcher = new ChangeStreamWatcher(
    sourceClient,
    config,
    applier,
    tokenStore,
    logger,
  );

  const healthServer = startHealthServer({ config, watcher, logger });

  const dataCleaner = new DataCleaner(
    sourceClient,
    {
      enabled: config.dataCleanEnabled,
      sourceDbName: config.sourceDbName,
      collections: config.dataCleanCollections,
      retentionDays: config.dataCleanRetentionDays,
      batchSize: config.dataCleanBatchSize,
      scheduleHour: config.dataCleanScheduleHour,
      scheduleMinute: config.dataCleanScheduleMinute,
    },
    logger,
  );
  dataCleaner.start();

  const shutdown = async (signal: string) => {
    logger.info({ signal }, "Shutting down");
    dataCleaner.stop();
    await watcher.stop();
    healthServer.close();
    await sourceClient.close();
    await targetClient.close();
    process.exit(0);
  };

  process.on("SIGINT", () => {
    void shutdown("SIGINT");
  });
  process.on("SIGTERM", () => {
    void shutdown("SIGTERM");
  });

  await watcher.start();
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
