import type {
  ProductionReportBundle,
  WorkstationPeakReport,
} from "./buildReportData";
import {
  getAggregatedDailyDerived,
  getHourCounts,
  getHourlyDerived,
  getWorkstationActiveHours,
} from "./buildReportData";
import {
  derivedToHourlyRowValues,
  derivedToRowValues,
  formatHourTimeLabel,
  HOURLY_HEADERS,
  METRIC_COLUMN_COUNT,
  SUMMARY_METRIC_HEADERS,
} from "./reportMetrics";
import {
  mergeHorizontal,
  mergeVertical,
  type CellRange,
  type SheetWithMerges,
} from "./sheetLayout";

export type SheetMatrix = (string | number)[][];

function formatPeakTimeLabel(time: string): string {
  return time.replace("_", " ");
}

function formatPeakEfficiency(efficiency: number): number {
  return Math.round(efficiency * 100) / 100;
}

export function buildPeakSheet(
  intervalMinutes: number,
  peakByWorkstation: WorkstationPeakReport[],
): SheetWithMerges {
  const rows: SheetMatrix = [
    [
      "工位名称",
      "开始时间段",
      "结束时间段",
      `${intervalMinutes}分钟上件量`,
      "折算效率",
    ],
  ];
  const merges: CellRange[] = [];
  const headerRowCount = 1;
  let nextRow = headerRowCount;

  for (const wsReport of peakByWorkstation) {
    const { peaks } = wsReport;
    if (peaks.length === 0) {
      continue;
    }

    const blockStartRow = nextRow;
    peaks.forEach((peak, index) => {
      rows.push([
        index === 0 ? wsReport.workstationName : "",
        formatPeakTimeLabel(peak.start_time),
        formatPeakTimeLabel(peak.end_time),
        peak.release_count,
        formatPeakEfficiency(peak.efficiency),
      ]);
      nextRow += 1;
    });

    if (peaks.length > 1) {
      merges.push(
        mergeVertical(0, blockStartRow, blockStartRow + peaks.length - 1),
      );
    }
  }

  return {
    name: `${intervalMinutes}分钟峰值效率`,
    data: rows,
    merges,
    layout: "peak",
  };
}

export function buildSummarySheet(
  bundle: ProductionReportBundle,
): SheetWithMerges {
  const workstationNames = bundle.workstations.map((w) => w.name).join(", ");
  const row0: (string | number)[] = [
    "统计工位",
    workstationNames,
    ...Array(METRIC_COLUMN_COUNT - 1).fill(""),
  ];
  const merges: CellRange[] = [mergeHorizontal(0, 1, METRIC_COLUMN_COUNT)];

  const row1: (string | number)[] = ["日期", ...SUMMARY_METRIC_HEADERS];

  const rows: SheetMatrix = [row0, row1];

  // 制每天总指标
  for (const dayReport of bundle.days) {
    rows.push([
      dayReport.day,
      ...derivedToRowValues(
        getAggregatedDailyDerived(dayReport, bundle.bottomScanPosByWorkstation),
      ),
    ]);
  }

  return { name: "总指标", data: rows, merges, layout: "summary" };
}

const HOURLY_METRIC_EMPTY_CELLS = HOURLY_HEADERS.length - 2;

export function buildDayHourlySheet(
  dayReport: ProductionReportBundle["days"][number],
  bottomScanPosByWorkstation: ProductionReportBundle["bottomScanPosByWorkstation"],
): SheetWithMerges {
  const rows: SheetMatrix = [[...HOURLY_HEADERS]];
  const merges: CellRange[] = [];
  const headerRowCount = 1;
  let nextRow = headerRowCount;

  for (const wsReport of dayReport.byWorkstation) {
    const activeHours = getWorkstationActiveHours(wsReport.hourly);
    const blockStartRow = nextRow;

    if (activeHours.length === 0) {
      const lastCol = HOURLY_HEADERS.length - 1;
      rows.push([
        wsReport.workstationName,
        "无数据",
        ...Array(HOURLY_METRIC_EMPTY_CELLS).fill(""),
      ]);
      merges.push(mergeHorizontal(blockStartRow, 1, lastCol));
      nextRow += 1;
      continue;
    }

    activeHours.forEach((hour, hourIndex) => {
      const counts = getHourCounts(wsReport.hourly, hour);
      const bottomScanPos =
        bottomScanPosByWorkstation.get(wsReport.workstationId) ?? "TAIL";
      const derived = getHourlyDerived(counts, bottomScanPos);
      rows.push([
        hourIndex === 0 ? wsReport.workstationName : "",
        formatHourTimeLabel(dayReport.day, hour),
        ...derivedToHourlyRowValues(derived),
      ]);
      nextRow += 1;
    });

    if (activeHours.length > 1) {
      merges.push(
        mergeVertical(0, blockStartRow, blockStartRow + activeHours.length - 1),
      );
    }
  }

  return {
    name: dayReport.day.slice(0, 31),
    data: rows,
    merges,
    layout: "hourly",
  };
}

export function buildAllSheets(
  bundle: ProductionReportBundle,
): SheetWithMerges[] {
  const sheets: SheetWithMerges[] = [buildSummarySheet(bundle)];

  if (bundle.peakIntervalMinutes != null && bundle.peakByWorkstation != null) {
    sheets.push(
      buildPeakSheet(bundle.peakIntervalMinutes, bundle.peakByWorkstation),
    );
  }

  for (const day of bundle.days) {
    sheets.push(buildDayHourlySheet(day, bundle.bottomScanPosByWorkstation));
  }

  return sheets;
}
