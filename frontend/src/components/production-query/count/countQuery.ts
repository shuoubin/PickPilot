import type { FC } from "react";
import type { ColumnsType } from "antd/es/table";
import { message } from "antd";
import { queryProductionCount } from "../../../api/MonitorAPI";
import type {
  BatchFetchContext,
  CountRow,
  CountSummaryData,
  ProductionQueryDefinition,
} from "../types";
import {
  aggregateMetrics,
  emptyMetrics,
  formatCountHour,
} from "../utils/metrics";
import { parseEpochMs } from "../../../utils/parseEpochMs";
import { CountSummary } from "./CountSummary";
import { getCountColumns } from "./countColumns";

async function fetchCountData(ctx: BatchFetchContext): Promise<{
  rows: CountRow[];
  summary: CountSummaryData | null;
}> {
  const rows: CountRow[] = [];
  const totalMetrics = emptyMetrics();

  const results = await Promise.allSettled(
    ctx.workstationIds.map(async (wsId) => {
      const wsName = ctx.workstationMap.get(wsId) ?? wsId;
      const data = await queryProductionCount(
        wsId,
        ctx.startTimeMs,
        ctx.endTimeMs,
      );
      return { wsId, wsName, data };
    }),
  );

  results.forEach((result, index) => {
    const wsId = ctx.workstationIds[index];
    const wsName = ctx.workstationMap.get(wsId) ?? wsId;

    if (result.status === "fulfilled") {
      const { data } = result.value;
      if (!data?.total_metrics) return;

      aggregateMetrics(totalMetrics, data.total_metrics);

      data.hourly_counts?.forEach((item) => {
        const m = item.metrics ?? emptyMetrics();
        const timeMs = parseEpochMs(item.time_ms);
        rows.push({
          time_ms: timeMs,
          hour: formatCountHour(item.hour_label, timeMs),
          release_count: m.release_count,
          failed_count: m.failed_count,
          ng_back_count: m.ng_back_count,
          oversize_back_count: m.oversize_back_count,
          rolling_back: m.rolling_back,
          workstation_id: wsId,
          workstation_name: wsName,
        });
      });
    } else {
      console.error(`查询工位 ${wsName} 数据失败：`, result.reason);
      message.warning(`工位 ${wsName} 查询失败`);
    }
  });

  rows.sort((a, b) => b.time_ms - a.time_ms);

  return {
    rows,
    summary: { total_metrics: totalMetrics },
  };
}

export const countQueryDefinition: ProductionQueryDefinition = {
  mode: "count",
  modalTitle: (n) => `产量查询结果 (${n} 个工位)`,
  fetch: fetchCountData,
  getColumns: (rows) =>
    getCountColumns(rows as CountRow[]) as ColumnsType<unknown>,
  Summary: CountSummary as FC<{ summary: unknown }>,
  exportConfig: {
    filePrefix: "生产",
    headers: [
      "工位名称",
      "供件时段",
      "供件量",
      "多件回退数",
      "超边回退数",
      "滚动回退数",
      "失败数",
    ],
    toRows: (rows) =>
      (rows as CountRow[]).map((item) => [
        item.workstation_name,
        item.hour,
        item.release_count,
        item.ng_back_count,
        item.oversize_back_count,
        item.rolling_back,
        item.failed_count,
      ]),
  },
  rowKey: (row, index) => `${(row as CountRow).workstation_id}_${index}`,
};
