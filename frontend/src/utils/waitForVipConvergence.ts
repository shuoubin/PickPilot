import type { QueryClient } from "@tanstack/react-query";
import type { GetServerResponse } from "../types/server";
import { SERVER_DATA_QUERY_KEY } from "../queries/serverDataQuery";
import { isVipApplyConverged } from "./serverVip";

function sleep(ms: number): Promise<void> {
  return new Promise((resolve) => {
    setTimeout(resolve, ms);
  });
}

export async function waitForVipConvergence(
  queryClient: QueryClient,
  serverId: string,
  { timeoutMs = 30_000, intervalMs = 1_000 } = {},
): Promise<void> {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    await queryClient.refetchQueries({ queryKey: [...SERVER_DATA_QUERY_KEY] });
    const data = queryClient.getQueryData<GetServerResponse>([
      ...SERVER_DATA_QUERY_KEY,
    ]);
    const server = data?.servers?.find((item) => item.id === serverId);
    if (server && isVipApplyConverged(server)) {
      return;
    }
    await sleep(intervalMs);
  }
}
