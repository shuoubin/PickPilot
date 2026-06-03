import type { ProductionReportBundle } from "./buildReportData";
import {
  getAggregatedDailyDerived,
  getHourCounts,
  getHourlyDerived,
  getSortedDayHours,
} from "./buildReportData";
import {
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
      ...derivedToRowValues(getAggregatedDailyDerived(dayReport)),
    ]);
  }

  return { name: "总指标", data: rows, merges, layout: "summary" };
}

export function buildDayHourlySheet(
  dayReport: ProductionReportBundle["days"][number],
): SheetWithMerges {
  const rows: SheetMatrix = [[...HOURLY_HEADERS]];
  const merges: CellRange[] = [];
  const hours = getSortedDayHours(dayReport);
  const headerRowCount = 1;

  dayReport.byWorkstation.forEach((wsReport, wsIndex) => {
    const blockStartRow = headerRowCount + wsIndex * hours.length;
    hours.forEach((hour, hourIndex) => {
      const counts = getHourCounts(wsReport.hourly, hour);
      const derived = getHourlyDerived(counts);
      rows.push([
        hourIndex === 0 ? wsReport.workstationName : "",
        formatHourTimeLabel(dayReport.day, hour),
        ...derivedToRowValues(derived),
      ]);
    });
    // 左侧工位名称合并
    if (hours.length > 1) {
      merges.push(
        mergeVertical(0, blockStartRow, blockStartRow + hours.length - 1),
      );
    }
  });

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

  for (const day of bundle.days) {
    sheets.push(buildDayHourlySheet(day));
  }

  return sheets;
}
