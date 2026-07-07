import type {
  AnyBulkWriteOperation,
  ChangeStreamDocument,
  Document,
} from "mongodb";

import type { AppConfig } from "../config.js";
import { shouldSyncDocument } from "../timestamp-filter.js";
import {
  buildOidFilter,
  type CollectionHandler,
  type SyncMetadata,
  pickFields,
  withSyncMetadata,
} from "./types.js";

export class DefaultCollectionHandler implements CollectionHandler {
  constructor(
    readonly collectionName: string,
    private readonly syncDeletes: boolean,
    private readonly syncMinTimestamp?: string,
    private readonly includeFields?: string[],
  ) {}

  toWriteOperations(
    change: ChangeStreamDocument<Document>,
    metadata: SyncMetadata,
  ): AnyBulkWriteOperation<Document>[] | null {
    switch (change.operationType) {
      case "insert":
      case "replace":
      case "update": {
        const fullDocument = change.fullDocument;
        if (!fullDocument) {
          return null;
        }
        if (
          !shouldSyncDocument(
            fullDocument,
            this.collectionName,
            this.syncMinTimestamp,
          )
        ) {
          return null;
        }
        return [this.buildReplace(fullDocument, metadata)];
      }
      case "delete": {
        if (!this.syncDeletes) {
          return null;
        }
        const documentKey = change.documentKey;
        if (!documentKey?._id) {
          return null;
        }
        return [
          {
            deleteOne: {
              filter: buildOidFilter(documentKey._id),
            },
          },
        ];
      }
      default:
        return null;
    }
  }

  toBackfillOperation(
    document: Document,
    metadata: SyncMetadata,
  ): AnyBulkWriteOperation<Document> | null {
    if (
      !shouldSyncDocument(document, this.collectionName, this.syncMinTimestamp)
    ) {
      return null;
    }
    return this.buildReplace(document, metadata);
  }

  private buildReplace(
    document: Document,
    metadata: SyncMetadata,
  ): AnyBulkWriteOperation<Document> {
    const body = this.includeFields
      ? { ...pickFields(document, this.includeFields), _id: document._id }
      : document;
    const payload = withSyncMetadata(body, metadata);
    return {
      replaceOne: {
        filter: buildOidFilter(document._id),
        replacement: payload,
        upsert: true,
      },
    };
  }
}

export function createDefaultHandler(
  collectionName: string,
  config: AppConfig,
  includeFields?: string[],
): DefaultCollectionHandler {
  return new DefaultCollectionHandler(
    collectionName,
    config.syncDeletes,
    config.syncMinTimestamp,
    includeFields,
  );
}
