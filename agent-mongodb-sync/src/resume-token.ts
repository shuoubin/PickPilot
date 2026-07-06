import { mkdir, readFile, writeFile } from "node:fs/promises";
import path from "node:path";

import type { ResumeToken } from "mongodb";

import type { Logger } from "./logger.js";

interface TokenStoreData {
  collections: Record<string, ResumeToken>;
  backfillCompleted: Record<string, boolean>;
}

export class ResumeTokenStore {
  private data: TokenStoreData = {
    collections: {},
    backfillCompleted: {},
  };

  constructor(
    private readonly filePath: string,
    private readonly logger: Logger,
  ) {}

  async load(): Promise<void> {
    try {
      const raw = await readFile(this.filePath, "utf8");
      this.data = JSON.parse(raw) as TokenStoreData;
    } catch (error) {
      if ((error as NodeJS.ErrnoException).code === "ENOENT") {
        this.logger.info(
          { filePath: this.filePath },
          "Resume token file not found, starting fresh",
        );
        return;
      }
      throw error;
    }
  }

  getToken(collection: string): ResumeToken | undefined {
    return this.data.collections[collection];
  }

  isBackfillCompleted(collection: string): boolean {
    return this.data.backfillCompleted[collection] === true;
  }

  async setToken(collection: string, token: ResumeToken): Promise<void> {
    this.data.collections[collection] = token;
    await this.persist();
  }

  async markBackfillCompleted(collection: string): Promise<void> {
    this.data.backfillCompleted[collection] = true;
    await this.persist();
  }

  async clearToken(collection: string): Promise<void> {
    delete this.data.collections[collection];
    await this.persist();
  }

  private async persist(): Promise<void> {
    await mkdir(path.dirname(this.filePath), { recursive: true });
    await writeFile(this.filePath, JSON.stringify(this.data, null, 2), "utf8");
  }
}
