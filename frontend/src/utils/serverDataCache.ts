import type { QueryClient } from "@tanstack/react-query";
import type { GetServerResponse, ServerInfo } from "../types/server";
import { SERVER_DATA_QUERY_KEY } from "../queries/serverDataQuery";

export function patchServerInCache(
  queryClient: QueryClient,
  serverId: string,
  patch: (server: ServerInfo) => ServerInfo,
): void {
  queryClient.setQueryData<GetServerResponse>(
    [...SERVER_DATA_QUERY_KEY],
    (current) => {
      if (!current?.servers) {
        return current;
      }
      return {
        ...current,
        servers: current.servers.map((server) =>
          server.id === serverId ? patch(server) : server,
        ),
      };
    },
  );
}
