import { useState } from "react";
import { message } from "antd";
import type { Dayjs } from "dayjs";
import dayjs from "dayjs";
import {
  queryProductionPeak,
  queryProductionReports,
} from "../../../api/MonitorAPI";
import type {
  ProductionPeak,
  ProductionReportMetric,
} from "../../../types/productionReport";
import {
  buildProductionReportBundle,
  type WorkstationPeakReport,
} from "../report/buildReportData";
import { exportProductionReportExcel } from "../report/exportProductionReport";
import { formatReportTime } from "../utils/formatReportTime";
import type { WorkstationRef } from "../types";

const EXPORT_FILENAME_FORMAT = "YYYYMMDDHHmm";
const DEFAULT_PEAK_INTERVAL_MINUTES = 5;

function buildExportFilename(prefix: string, start: Dayjs, end: Dayjs): string {
  const startStr = start.format(EXPORT_FILENAME_FORMAT);
  const endStr = end.format(EXPORT_FILENAME_FORMAT);
  return `${prefix}_${startStr}_${endStr}.xlsx`;
}

export function useProductionExport() {
  const [timeRange, setTimeRange] = useState<[Dayjs, Dayjs] | null>([
    dayjs().startOf("day"),
    dayjs(),
  ]);
  const [exporting, setExporting] = useState(false);
  const [peakIntervalMinutes, setPeakIntervalMinutes] = useState(
    DEFAULT_PEAK_INTERVAL_MINUTES,
  );

  const validate = (selectedWorkstationIds: string[]): boolean => {
    if (selectedWorkstationIds.length === 0) {
      message.warning("请先在下方表格勾选至少一个工位！");
      return false;
    }
    if (!timeRange || !timeRange[0] || !timeRange[1]) {
      message.warning("请选择有效的开始和结束时间！");
      return false;
    }
    if (timeRange[0].isAfter(timeRange[1])) {
      message.warning("开始时间不能晚于结束时间！");
      return false;
    }
    if (!Number.isInteger(peakIntervalMinutes) || peakIntervalMinutes <= 0) {
      message.warning("峰值窗口须为正整数分钟数！");
      return false;
    }
    return true;
  };

  const fetchReports = async (
    workstations: WorkstationRef[],
    selectedIds: string[],
  ): Promise<Map<string, ProductionReportMetric[]>> => {
    const selected = workstations.filter((w) => selectedIds.includes(w.id));
    const startTime = formatReportTime(timeRange![0]);
    const endTime = formatReportTime(timeRange![1]);

    const results = await Promise.allSettled(
      selected.map(async (ws) => {
        const res = await queryProductionReports({
          workstation_id: ws.id,
          start_time: startTime,
          end_time: endTime,
        });
        return { id: ws.id, metrics: res.metrics ?? [] };
      }),
    );

    const map = new Map<string, ProductionReportMetric[]>();
    results.forEach((result, index) => {
      const ws = selected[index];
      if (result.status === "fulfilled") {
        map.set(ws.id, result.value.metrics);
      } else {
        console.error(`工位 ${ws.name} 报表查询失败:`, result.reason);
        message.warning(`工位 ${ws.name} 数据获取失败`);
        map.set(ws.id, []);
      }
    });

    return map;
  };

  const fetchPeaks = async (
    workstations: WorkstationRef[],
    selectedIds: string[],
  ): Promise<WorkstationPeakReport[]> => {
    const selected = workstations.filter((w) => selectedIds.includes(w.id));
    const startTime = formatReportTime(timeRange![0]);
    const endTime = formatReportTime(timeRange![1]);

    const results = await Promise.allSettled(
      selected.map(async (ws) => {
        const res = await queryProductionPeak({
          workstation_id: ws.id,
          start_time: startTime,
          end_time: endTime,
          peak_interval_minutes: peakIntervalMinutes,
        });
        return { id: ws.id, peaks: res.peak ?? [] };
      }),
    );

    return selected.map((ws, index) => {
      const result = results[index];
      let peaks: ProductionPeak[] = [];
      if (result.status === "fulfilled") {
        peaks = result.value.peaks;
      } else {
        console.error(`工位 ${ws.name} 峰值查询失败:`, result.reason);
        message.warning(`工位 ${ws.name} 峰值数据获取失败`);
      }
      return {
        workstationId: ws.id,
        workstationName: ws.name,
        peaks,
      };
    });
  };

  const exportExcel = async (
    workstations: WorkstationRef[],
    selectedIds: string[],
  ) => {
    if (!validate(selectedIds) || !timeRange) return;

    setExporting(true);
    try {
      const selected = workstations.filter((w) => selectedIds.includes(w.id));
      const [metricsByWorkstation, peakByWorkstation] = await Promise.all([
        fetchReports(workstations, selectedIds),
        fetchPeaks(workstations, selectedIds),
      ]);
      const bundle = buildProductionReportBundle(
        selected,
        metricsByWorkstation,
      );
      bundle.peakIntervalMinutes = peakIntervalMinutes;
      bundle.peakByWorkstation = peakByWorkstation;

      if (bundle.days.length === 0) {
        message.warning("所选时间范围内没有生产数据");
        return;
      }

      const filename = buildExportFilename(
        "生产报表",
        timeRange[0],
        timeRange[1],
      );

      await exportProductionReportExcel(bundle, filename);
      message.success("Excel 导出成功");
    } catch (error) {
      console.error("导出失败:", error);
      message.error(
        error instanceof Error ? error.message : "导出失败，请稍后重试",
      );
    } finally {
      setExporting(false);
    }
  };

  return {
    timeRange,
    setTimeRange,
    peakIntervalMinutes,
    setPeakIntervalMinutes,
    exporting,
    exportExcel,
  };
}
