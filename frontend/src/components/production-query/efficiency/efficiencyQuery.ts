import type { FC } from "react";
import type { ColumnsType } from "antd/es/table";
import { message } from "antd";
import { queryProductionEfficiency } from "../../../api/MonitorAPI";
import type {
  BatchFetchContext,
  EfficiencyRow,
  EfficiencySummaryData,
  ProductionQueryDefinition,
} from "../types";
import { EfficiencySummary } from "./EfficiencySummary";
import { getEfficiencyColumns } from "./efficiencyColumns";

async function fetchEfficiencyData(ctx: BatchFetchContext): Promise<{
  rows: EfficiencyRow[];
  summary: EfficiencySummaryData | null;
}> {
  const rows: EfficiencyRow[] = [];
  const split = ctx.efficiencySplit ?? 5;

  const results = await Promise.allSettled(
    ctx.workstationIds.map(async (wsId) => {
      const wsName = ctx.workstationMap.get(wsId) ?? wsId;
      const data = await queryProductionEfficiency(
        wsId,
        ctx.startTimeMs,
        ctx.endTimeMs,
        split,
      );
      return { wsId, wsName, data };
    }),
  );

  results.forEach((result, index) => {
    const wsId = ctx.workstationIds[index];
    const wsName = ctx.workstationMap.get(wsId) ?? wsId;

    if (result.status === "fulfilled") {
      const { data } = result.value;
      data?.items?.forEach((item) => {
        rows.push({
          ...item,
          workstation_id: wsId,
          workstation_name: wsName,
        });
      });
    } else {
      console.error(`查询工位 ${wsName} 数据失败：`, result.reason);
      message.warning(`工位 ${wsName} 查询失败`);
    }
  });

  rows.sort((a, b) => b.efficiency - a.efficiency);

  const peak = rows[0] ?? null;
  return {
    rows,
    summary: peak ? { peak } : null,
  };
}

export const efficiencyQueryDefinition: ProductionQueryDefinition = {
  mode: "efficiency",
  modalTitle: (n) => `效率查询结果 (${n} 个工位)`,
  fetch: fetchEfficiencyData,
  getColumns: (rows) =>
    getEfficiencyColumns(rows as EfficiencyRow[]) as ColumnsType<unknown>,
  Summary: EfficiencySummary as FC<{ summary: unknown }>,
  exportConfig: {
    filePrefix: "效率",
    headers: [
      "工位名称",
      "起始时间",
      "截止时间",
      "供件量",
      "折算效率(件/小时)",
    ],
    toRows: (rows) =>
      (rows as EfficiencyRow[]).map((item) => [
        item.workstation_name,
        item.start_time,
        item.end_time,
        item.release_count,
        item.efficiency.toFixed(1),
      ]),
  },
  rowKey: (row, index) => `${(row as EfficiencyRow).workstation_id}_${index}`,
};
