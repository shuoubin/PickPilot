import type { FC } from "react";
import type { ColumnsType } from "antd/es/table";
import type { Dayjs } from "dayjs";
import type { ProductionMetrics } from "../../types/production";

export type ProductionQueryMode = "count" | "efficiency";

export interface WorkstationRef {
  id: string;
  name: string;
}

export interface BatchFetchContext {
  workstationIds: string[];
  workstationMap: Map<string, string>;
  startTimeMs: number;
  endTimeMs: number;
  efficiencySplit?: number;
}

export interface ProductionQueryDefinition {
  mode: ProductionQueryMode;
  modalTitle: (workstationCount: number) => string;
  fetch: (
    ctx: BatchFetchContext,
  ) => Promise<{ rows: unknown[]; summary: unknown }>;
  getColumns: (rows: unknown[]) => ColumnsType<unknown>;
  Summary: FC<{ summary: unknown }>;
  exportConfig: {
    filePrefix: string;
    headers: string[];
    toRows: (rows: unknown[]) => (string | number)[][];
  };
  rowKey: (row: unknown, index: number) => string;
}

export interface CountRow {
  workstation_id: string;
  workstation_name: string;
  time_ms: number;
  hour: string;
  release_count: number;
  failed_count: number;
  ng_back_count: number;
  oversize_back_count: number;
  rolling_back: number;
}

export interface CountSummaryData {
  total_metrics: ProductionMetrics;
}

export interface EfficiencyRow {
  workstation_id: string;
  workstation_name: string;
  start_time: string;
  end_time: string;
  release_count: number;
  efficiency: number;
}

export interface EfficiencySummaryData {
  peak: EfficiencyRow;
}

export interface ProductionQueryParams {
  workstationIds: string[];
  timeRange: [Dayjs, Dayjs];
  queryMode: ProductionQueryMode;
  efficiencySplit: number;
}

/** 点击查询时快照的参数，避免弹窗打开期间外部状态变化触发重复请求 */
export interface ActiveProductionQuery extends ProductionQueryParams {
  key: string;
}

export interface WorkstationNamedRow {
  workstation_id: string;
  workstation_name: string;
}
