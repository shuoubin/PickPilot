import { useState } from "react";
import { message } from "antd";
import type { Dayjs } from "dayjs";
import dayjs from "dayjs";
import {
  queryProductionPeak,
  queryProductionReports,
} from "../../../api/MonitorAPI";
import type {
  BottomScanPos,
  ProductionPeak,
  ProductionReportMetric,
} from "../../../types/productionReport";
import {
  buildProductionReportBundle,
  type WorkstationPeakReport,
} from "../report/buildReportData";
import { parseBottomScanPos } from "../report/reportMetrics";
import { exportProductionReportExcel } from "../report/exportProductionReport";
import { formatReportTime } from "../utils/formatReportTime";
import type { WorkstationRef } from "../types";

const EXPORT_FILENAME_FORMAT = "YYYYMMDD";
const PEAK_INTERVAL_MINUTES = 5;

function buildExportFilename(prefix: string, start: Dayjs, end: Dayjs): string {
  const startStr = start.format(EXPORT_FILENAME_FORMAT);
  const endStr = end.format(EXPORT_FILENAME_FORMAT);
  return `${prefix}_${startStr}_${endStr}.xlsx`;
}

export function useProductionExport() {
  const [timeRange, setTimeRange] = useState<[Dayjs, Dayjs] | null>([
    dayjs().startOf("day"),
    dayjs().endOf("day"),
  ]);
  const [exporting, setExporting] = useState(false);

  const validate = (selectedWorkstationIds: string[]): boolean => {
    if (selectedWorkstationIds.length === 0) {
      message.warning("请先在下方表格勾选至少一个工位！");
      return false;
    }
    if (!timeRange || !timeRange[0] || !timeRange[1]) {
      message.warning("请选择有效的开始和结束日期！");
      return false;
    }
    if (timeRange[0].isAfter(timeRange[1])) {
      message.warning("开始日期不能晚于结束日期！");
      return false;
    }
    return true;
  };

  const fetchReports = async (
    workstations: WorkstationRef[],
    selectedIds: string[],
  ): Promise<{
    metricsByWorkstation: Map<string, ProductionReportMetric[]>;
    bottomScanPosByWorkstation: Map<string, BottomScanPos>;
  }> => {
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
        return {
          id: ws.id,
          metrics: res.metrics ?? [],
          bottomScanPos: parseBottomScanPos(res.bottom_scan_pos),
        };
      }),
    );

    const metricsByWorkstation = new Map<string, ProductionReportMetric[]>();
    const bottomScanPosByWorkstation = new Map<string, BottomScanPos>();
    results.forEach((result, index) => {
      const ws = selected[index];
      if (result.status === "fulfilled") {
        metricsByWorkstation.set(ws.id, result.value.metrics);
        bottomScanPosByWorkstation.set(ws.id, result.value.bottomScanPos);
      } else {
        console.error(`工位 ${ws.name} 报表查询失败:`, result.reason);
        message.warning(`工位 ${ws.name} 数据获取失败`);
        metricsByWorkstation.set(ws.id, []);
        bottomScanPosByWorkstation.set(ws.id, "TAIL");
      }
    });

    return { metricsByWorkstation, bottomScanPosByWorkstation };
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
          peak_interval_minutes: PEAK_INTERVAL_MINUTES,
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
      const [
        { metricsByWorkstation, bottomScanPosByWorkstation },
        peakByWorkstation,
      ] = await Promise.all([
        fetchReports(workstations, selectedIds),
        fetchPeaks(workstations, selectedIds),
      ]);
      const bundle = buildProductionReportBundle(
        selected,
        metricsByWorkstation,
        bottomScanPosByWorkstation,
      );
      bundle.peakIntervalMinutes = PEAK_INTERVAL_MINUTES;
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
    exporting,
    exportExcel,
  };
}
