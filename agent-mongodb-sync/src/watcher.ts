import type {
  ChangeStreamDocument,
  Collection,
  Document,
  MongoClient,
  ResumeToken,
  Timestamp,
} from "mongodb";

import type { AppConfig } from "./config.js";
import type { TargetApplier } from "./applier.js";
import { captureClusterTime, runBackfill } from "./backfill.js";
import { type CollectionHandler, type SyncMetadata } from "./handlers/types.js";
import type { Logger } from "./logger.js";
import type { ResumeTokenStore } from "./resume-token.js";
import { createDefaultHandler } from "./handlers/default.js";

export type StreamStatus = "starting" | "connected" | "reconnecting" | "error";

export interface CollectionStreamState {
  collection: string;
  status: StreamStatus;
  lastEventAt?: string;
  lastError?: string;
  eventsSynced: number;
  errorsTotal: number;
  backfillCompleted: boolean;
}

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

function isResumeTokenInvalidError(error: unknown): boolean {
  if (!(error instanceof Error)) {
    return false;
  }
  const message = error.message.toLowerCase();
  return (
    message.includes("resume") ||
    message.includes("oplog") ||
    message.includes("history lost")
  );
}

export class ChangeStreamWatcher {
  private readonly states = new Map<string, CollectionStreamState>();
  private abortControllers = new Map<string, AbortController>();
  private running = false;

  constructor(
    private readonly sourceClient: MongoClient,
    private readonly config: AppConfig,
    private readonly applier: TargetApplier,
    private readonly tokenStore: ResumeTokenStore,
    private readonly logger: Logger,
  ) {
    for (const collection of config.syncCollections) {
      this.states.set(collection, {
        collection,
        status: "starting",
        eventsSynced: 0,
        errorsTotal: 0,
        backfillCompleted: false,
      });
    }
  }

  getStates(): CollectionStreamState[] {
    return [...this.states.values()];
  }

  async start(): Promise<void> {
    this.running = true;
    await Promise.all(
      this.config.syncCollections.map((collection) =>
        this.runCollectionLoop(collection),
      ),
    );
  }

  async stop(): Promise<void> {
    this.running = false;
    for (const controller of this.abortControllers.values()) {
      controller.abort();
    }
  }

  private updateState(
    collection: string,
    patch: Partial<CollectionStreamState>,
  ): void {
    const current = this.states.get(collection);
    if (!current) {
      return;
    }
    this.states.set(collection, { ...current, ...patch });
  }

  private async runCollectionLoop(collectionName: string): Promise<void> {
    let attempt = 0;

    while (this.running) {
      const controller = new AbortController();
      this.abortControllers.set(collectionName, controller);

      try {
        await this.watchCollection(collectionName, controller.signal);
        attempt = 0;
      } catch (error) {
        if (controller.signal.aborted && !this.running) {
          return;
        }

        attempt += 1;
        const delayMs = Math.min(
          this.config.reconnectBaseDelayMs * 2 ** (attempt - 1),
          this.config.reconnectMaxDelayMs,
        );

        this.updateState(collectionName, {
          status: "reconnecting",
          lastError: error instanceof Error ? error.message : String(error),
          errorsTotal: (this.states.get(collectionName)?.errorsTotal ?? 0) + 1,
        });

        this.logger.error(
          { err: error, collection: collectionName, attempt, delayMs },
          "Change stream loop failed, reconnecting",
        );

        await sleep(delayMs);
      }
    }
  }

  private async watchCollection(
    collectionName: string,
    signal: AbortSignal,
  ): Promise<void> {
    const handler = createDefaultHandler(collectionName, this.config);
    const collection = this.sourceClient
      .db(this.config.sourceDbName)
      .collection<Document>(collectionName);

    const needsBackfill =
      this.config.backfillOnStart &&
      !this.tokenStore.isBackfillCompleted(collectionName) &&
      !this.tokenStore.getToken(collectionName);

    if (needsBackfill) {
      const result = await runBackfill({
        sourceClient: this.sourceClient,
        config: this.config,
        collectionName,
        handler,
        applier: this.applier,
        tokenStore: this.tokenStore,
        logger: this.logger,
      });

      await this.consumeStream(
        collection,
        collectionName,
        handler,
        signal,
        result.operationTime
          ? { startAtOperationTime: result.operationTime }
          : {},
      );
      return;
    }

    const resumeToken = this.tokenStore.getToken(collectionName);
    if (resumeToken) {
      try {
        await this.consumeStream(collection, collectionName, handler, signal, {
          resumeAfter: resumeToken,
        });
        return;
      } catch (error) {
        if (!isResumeTokenInvalidError(error)) {
          throw error;
        }
        this.logger.warn(
          { collection: collectionName },
          "Resume token invalid, clearing and running backfill",
        );
        await this.tokenStore.clearToken(collectionName);
      }
    }

    if (this.config.backfillOnStart) {
      const result = await runBackfill({
        sourceClient: this.sourceClient,
        config: this.config,
        collectionName,
        handler,
        applier: this.applier,
        tokenStore: this.tokenStore,
        logger: this.logger,
      });

      await this.consumeStream(
        collection,
        collectionName,
        handler,
        signal,
        result.operationTime
          ? { startAtOperationTime: result.operationTime }
          : {},
      );
      return;
    }

    const operationTime = await captureClusterTime(this.sourceClient);
    await this.consumeStream(
      collection,
      collectionName,
      handler,
      signal,
      operationTime ? { startAtOperationTime: operationTime } : {},
    );
  }

  private async consumeStream(
    collection: Collection<Document>,
    collectionName: string,
    handler: CollectionHandler,
    signal: AbortSignal,
    watchOptions: {
      resumeAfter?: ResumeToken;
      startAtOperationTime?: Timestamp;
    },
  ): Promise<void> {
    this.updateState(collectionName, {
      status: "connected",
      backfillCompleted: this.tokenStore.isBackfillCompleted(collectionName),
    });

    const changeStream = collection.watch([], {
      fullDocument: "updateLookup",
      ...watchOptions,
    });

    try {
      for await (const change of changeStream) {
        if (signal.aborted) {
          break;
        }

        await this.handleChange(
          collectionName,
          handler,
          change as ChangeStreamDocument<Document>,
        );

        if (change._id) {
          await this.tokenStore.setToken(
            collectionName,
            change._id as ResumeToken,
          );
        }
      }
    } finally {
      await changeStream.close();
    }
  }

  private async handleChange(
    collectionName: string,
    handler: CollectionHandler,
    change: ChangeStreamDocument<Document>,
  ): Promise<void> {
    const metadata: SyncMetadata = {
      siteId: this.config.siteId,
      clusterTime:
        "wallTime" in change && change.wallTime instanceof Date
          ? change.wallTime
          : undefined,
    };

    const operations = handler.toWriteOperations(change, metadata);
    if (!operations || operations.length === 0) {
      return;
    }

    try {
      await this.applier.apply(collectionName, operations);
      const state = this.states.get(collectionName);
      this.updateState(collectionName, {
        status: "connected",
        lastEventAt: new Date().toISOString(),
        eventsSynced: (state?.eventsSynced ?? 0) + 1,
      });
    } catch (error) {
      const state = this.states.get(collectionName);
      this.updateState(collectionName, {
        status: "error",
        lastError: error instanceof Error ? error.message : String(error),
        errorsTotal: (state?.errorsTotal ?? 0) + 1,
      });
      throw error;
    }
  }
}
