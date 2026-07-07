import type { Document } from "mongodb";

const COLLECTION_TIMESTAMP_FIELDS: Record<string, string> = {
  grab_data_detail: "current_stamp_str",
  packages_info_items: "timestamp",
  picture_summary: "timestamp",
};

const TIMESTAMP_FORMAT = /^\d{4}-\d{2}-\d{2}_\d{2}:\d{2}:\d{2}\.\d{3}$/;

export function isValidTimestampFormat(value: string): boolean {
  return TIMESTAMP_FORMAT.test(value);
}

export function getTimestampField(collectionName: string): string | undefined {
  return COLLECTION_TIMESTAMP_FIELDS[collectionName];
}

export function getBackfillFilter(
  collectionName: string,
  minTimestamp?: string,
): Document {
  if (!minTimestamp) {
    return {};
  }

  const field = getTimestampField(collectionName);
  if (!field) {
    return {};
  }

  return { [field]: { $gte: minTimestamp } };
}

export function shouldSyncDocument(
  document: Document,
  collectionName: string,
  minTimestamp?: string,
): boolean {
  if (!minTimestamp) {
    return true;
  }

  const field = getTimestampField(collectionName);
  if (!field) {
    return true;
  }

  const value = document[field];
  if (typeof value !== "string") {
    return false;
  }

  return value >= minTimestamp;
}
