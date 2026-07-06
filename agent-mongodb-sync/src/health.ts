import http from "node:http";

import type { ChangeStreamWatcher } from "./watcher.js";
import type { AppConfig } from "./config.js";
import type { Logger } from "./logger.js";

function computeLagSeconds(lastEventAt?: string): number | null {
  if (!lastEventAt) {
    return null;
  }
  const deltaMs = Date.now() - new Date(lastEventAt).getTime();
  return Math.max(0, Math.round(deltaMs / 1000));
}

export function startHealthServer(options: {
  config: AppConfig;
  watcher: ChangeStreamWatcher;
  logger: Logger;
}): http.Server {
  const { config, watcher, logger } = options;

  const server = http.createServer((req, res) => {
    const url = req.url?.split("?")[0] ?? "/";
    const states = watcher.getStates();
    const payload = {
      siteId: config.siteId,
      collections: states.map((state) => ({
        ...state,
        lagSeconds: computeLagSeconds(state.lastEventAt),
      })),
    };

    if (url === "/metrics") {
      const lines = [
        "# HELP sync_events_total Total synced change stream events",
        "# TYPE sync_events_total counter",
        ...states.map(
          (state) =>
            `sync_events_total{collection="${state.collection}",site="${config.siteId}"} ${state.eventsSynced}`,
        ),
        "# HELP sync_errors_total Total sync errors",
        "# TYPE sync_errors_total counter",
        ...states.map(
          (state) =>
            `sync_errors_total{collection="${state.collection}",site="${config.siteId}"} ${state.errorsTotal}`,
        ),
        "# HELP sync_lag_seconds Seconds since last synced event",
        "# TYPE sync_lag_seconds gauge",
        ...states.map((state) => {
          const lag = computeLagSeconds(state.lastEventAt);
          const value = lag === null ? 0 : lag;
          return `sync_lag_seconds{collection="${state.collection}",site="${config.siteId}"} ${value}`;
        }),
      ];
      res.writeHead(200, { "Content-Type": "text/plain; version=0.0.4" });
      res.end(`${lines.join("\n")}\n`);
      return;
    }

    if (url === "/health" || url === "/") {
      const unhealthy = states.some(
        (state) => state.status === "error" && state.errorsTotal > 0,
      );
      res.writeHead(unhealthy ? 503 : 200, {
        "Content-Type": "application/json",
      });
      res.end(JSON.stringify(payload));
      return;
    }

    res.writeHead(404, { "Content-Type": "application/json" });
    res.end(JSON.stringify({ error: "not found" }));
  });

  server.listen(config.healthPort, () => {
    logger.info({ port: config.healthPort }, "Health server listening");
  });

  return server;
}
