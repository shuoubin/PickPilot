import type { AppConfig } from "../config.js";
import { createDefaultHandler } from "./default.js";
import type { CollectionHandler } from "./types.js";

const COLLECTION_FIELD_PROJECTIONS: Record<string, string[]> = {
  packages_info_items: ["workstation_id", "timestamp", "id", "label"],
};

export function createCollectionHandler(
  collectionName: string,
  config: AppConfig,
): CollectionHandler {
  return createDefaultHandler(
    collectionName,
    config,
    COLLECTION_FIELD_PROJECTIONS[collectionName],
  );
}

export * from "./types.js";
