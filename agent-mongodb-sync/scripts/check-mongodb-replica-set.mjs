#!/usr/bin/env node

/**
 * Verify that a MongoDB deployment supports change streams (replica set).
 *
 * Usage:
 *   SOURCE_MONGO_URI='mongodb://host:27017/?replicaSet=rs0' node scripts/check-mongodb-replica-set.mjs
 *   npm run check-rs
 */

import { MongoClient } from "mongodb";

const uri = process.env.SOURCE_MONGO_URI ?? process.argv[2];

if (!uri) {
  console.error(
    "Usage: SOURCE_MONGO_URI=<uri> node scripts/check-mongodb-replica-set.mjs",
  );
  process.exit(1);
}

const client = new MongoClient(uri);

try {
  await client.connect();
  const status = await client.db().admin().command({ replSetGetStatus: 1 });
  const primary = status.members?.find(
    (member) => member.stateStr === "PRIMARY",
  );

  console.log("Replica set check passed");
  console.log(`  set: ${status.set}`);
  console.log(`  members: ${status.members?.length ?? 0}`);
  console.log(`  primary: ${primary?.name ?? "unknown"}`);

  const hello = await client.db().admin().command({ hello: 1 });
  if (!hello.setName) {
    throw new Error("MongoDB is not running as a replica set member");
  }
} catch (error) {
  console.error("Replica set check failed");
  console.error(error instanceof Error ? error.message : String(error));
  console.error(
    "Change streams require a replica set. For a single node, run rs.initiate().",
  );
  process.exit(1);
} finally {
  await client.close();
}
