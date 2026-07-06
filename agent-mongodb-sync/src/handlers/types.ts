import type {
  AnyBulkWriteOperation,
  ChangeStreamDocument,
  Document,
} from "mongodb";

export interface SyncMetadata {
  siteId: string;
  clusterTime?: Date;
}

export interface CollectionHandler {
  readonly collectionName: string;
  toWriteOperations(
    change: ChangeStreamDocument<Document>,
    metadata: SyncMetadata,
  ): AnyBulkWriteOperation<Document>[] | null;
  toBackfillOperation(
    document: Document,
    metadata: SyncMetadata,
  ): AnyBulkWriteOperation<Document>;
}

/** Target-side key: source document `_id` from the site MongoDB. */
export const SYNC_OID_FIELD = "_oid";

export function buildOidFilter(sourceId: Document["_id"]): Document {
  return { [SYNC_OID_FIELD]: sourceId };
}

export function pickFields(document: Document, fields: string[]): Document {
  const result: Document = {};
  for (const field of fields) {
    if (field in document) {
      result[field] = document[field];
    }
  }
  return result;
}

export function withSyncMetadata(
  document: Document,
  metadata: SyncMetadata,
): Document {
  const result: Document = {
    ...document,
    [SYNC_OID_FIELD]: document._id,
    _sync_source_site: metadata.siteId,
    ...(metadata.clusterTime
      ? { _sync_cluster_time: metadata.clusterTime }
      : {}),
  };
  delete result._id;
  return result;
}
