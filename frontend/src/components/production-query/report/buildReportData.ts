import type {
  BottomScanPos,
  ProductionPeak,
  ProductionReportMetric,
} from "../../../types/productionReport";
import type { WorkstationRef } from "../types";
import {
  addMetricToCounts,
  deriveMetrics,
  emptyResultCounts,
  turnoverNumerator,
  type ResultCounts,
} from "./reportMetrics";

type HourKey = string;
type DayKey = string;
type WorkstationKey = string;

export interface WorkstationDayReport {
  workstationId: string;
  workstationName: string;
  day: string;
  hourly: Map<HourKey, ResultCounts>;
  daily: ResultCounts;
  maxHourlyRelease: number;
}

export interface DayAggregateReport {
  day: string;
  hourly: Map<HourKey, ResultCounts>;
  byWorkstation: WorkstationDayReport[];
}

export interface WorkstationPeakReport {
  workstationId: string;
  workstationName: string;
  peaks: ProductionPeak[];
}

export interface ProductionReportBundle {
  workstations: WorkstationRef[];
  days: DayAggregateReport[];
  /** day -> workstationId -> daily metrics */
  summaryByDay: Map<DayKey, Map<WorkstationKey, WorkstationDayReport>>;
  bottomScanPosByWorkstation: Map<WorkstationKey, BottomScanPos>;
  peakIntervalMinutes?: number;
  peakByWorkstation?: WorkstationPeakReport[];
}

function ingestMetrics(
  store: Map<WorkstationKey, Map<DayKey, Map<HourKey, ResultCounts>>>,
  workstationId: string,
  metrics: ProductionReportMetric[],
): void {
  if (!store.has(workstationId)) {
    store.set(workstationId, new Map());
  }
  const byDay = store.get(workstationId)!;

  for (const item of metrics) {
    const day = item.day;
    const hour = item.hour?.padStart(2, "0") ?? "00";
    if (!byDay.has(day)) {
      byDay.set(day, new Map());
    }
    const byHour = byDay.get(day)!;
    if (!byHour.has(hour)) {
      byHour.set(hour, emptyResultCounts());
    }
    addMetricToCounts(byHour.get(hour)!, item.result, item.count);
  }
}

function mergeCounts(target: ResultCounts, source: ResultCounts): void {
  (Object.keys(target) as (keyof ResultCounts)[]).forEach((key) => {
    target[key] += source[key];
  });
}

function buildDayReport(
  day: string,
  workstation: WorkstationRef,
  hourlyMap: Map<HourKey, ResultCounts>,
): WorkstationDayReport {
  const daily = emptyResultCounts();
  let maxHourlyRelease = 0;

  for (const counts of hourlyMap.values()) {
    mergeCounts(daily, counts);
    if (counts.release > maxHourlyRelease) {
      maxHourlyRelease = counts.release;
    }
  }

  return {
    workstationId: workstation.id,
    workstationName: workstation.name,
    day,
    hourly: hourlyMap,
    daily,
    maxHourlyRelease,
  };
}

export function buildProductionReportBundle(
  workstations: WorkstationRef[],
  metricsByWorkstation: Map<string, ProductionReportMetric[]>,
  bottomScanPosByWorkstation: Map<string, BottomScanPos> = new Map(),
): ProductionReportBundle {
  const store = new Map<string, Map<DayKey, Map<HourKey, ResultCounts>>>();

  for (const ws of workstations) {
    ingestMetrics(store, ws.id, metricsByWorkstation.get(ws.id) ?? []);
  }

  const allDays = new Set<DayKey>();
  for (const byDay of store.values()) {
    for (const day of byDay.keys()) {
      allDays.add(day);
    }
  }

  const sortedDays = [...allDays].sort();
  const summaryByDay = new Map<
    DayKey,
    Map<WorkstationKey, WorkstationDayReport>
  >();
  const days: DayAggregateReport[] = [];

  for (const day of sortedDays) {
    const aggregateHourly = new Map<HourKey, ResultCounts>();
    const byWorkstation: WorkstationDayReport[] = [];
    const daySummary = new Map<WorkstationKey, WorkstationDayReport>();

    for (const ws of workstations) {
      const hourlyMap = store.get(ws.id)?.get(day) ?? new Map();
      const report = buildDayReport(day, ws, hourlyMap);
      byWorkstation.push(report);
      daySummary.set(ws.id, report);

      for (const [hour, counts] of hourlyMap) {
        const h = hour.padStart(2, "0");
        if (!aggregateHourly.has(h)) {
          aggregateHourly.set(h, emptyResultCounts());
        }
        mergeCounts(aggregateHourly.get(h)!, counts);
      }
    }

    summaryByDay.set(day, daySummary);
    days.push({ day, hourly: aggregateHourly, byWorkstation });
  }

  return { workstations, days, summaryByDay, bottomScanPosByWorkstation };
}

export function getHourCounts(
  hourly: Map<HourKey, ResultCounts>,
  hour: string,
): ResultCounts {
  return hourly.get(hour.padStart(2, "0")) ?? emptyResultCounts();
}

export function isCountsEmpty(counts: ResultCounts): boolean {
  return (
    counts.grab_done === 0 &&
    counts.grab_failed === 0 &&
    counts.release === 0 &&
    counts.ng_back === 0 &&
    counts.over_size_back === 0 &&
    counts.rolling_back === 0
  );
}

/** 工位当日有非零数据的小时（升序） */
export function getWorkstationActiveHours(
  hourly: Map<HourKey, ResultCounts>,
): string[] {
  return [...hourly.entries()]
    .filter(([, counts]) => !isCountsEmpty(counts))
    .map(([hour]) => hour.padStart(2, "0"))
    .sort();
}

function aggregateTurnoverRate(
  byWorkstation: WorkstationDayReport[],
  bottomScanPosByWorkstation: Map<WorkstationKey, BottomScanPos>,
): string {
  let numerator = 0;
  let grabTotal = 0;

  for (const wsReport of byWorkstation) {
    const wsGrabTotal = wsReport.daily.grab_done + wsReport.daily.grab_failed;
    if (wsGrabTotal === 0) {
      continue;
    }
    const bottomScanPos =
      bottomScanPosByWorkstation.get(wsReport.workstationId) ?? "TAIL";
    numerator += turnoverNumerator(wsReport.daily, bottomScanPos);
    grabTotal += wsGrabTotal;
  }

  return grabTotal > 0 ? `${((numerator / grabTotal) * 100).toFixed(2)}%` : "-";
}

// 小时数据累加，返回某天汇总指标；单小时单台最大产能取各工位单小时最大值中的最大值
export function getAggregatedDailyDerived(
  dayReport: DayAggregateReport,
  bottomScanPosByWorkstation: Map<WorkstationKey, BottomScanPos>,
) {
  const daily = emptyResultCounts();

  for (const counts of dayReport.hourly.values()) {
    mergeCounts(daily, counts);
  }

  let maxHourlyRelease = 0;
  for (const wsReport of dayReport.byWorkstation) {
    if (wsReport.maxHourlyRelease > maxHourlyRelease) {
      maxHourlyRelease = wsReport.maxHourlyRelease;
    }
  }

  const metrics = deriveMetrics(daily, maxHourlyRelease);
  metrics.turnoverRate = aggregateTurnoverRate(
    dayReport.byWorkstation,
    bottomScanPosByWorkstation,
  );
  return metrics;
}

/** 每小时行：该小时供件量即单小时产能 */
export function getHourlyDerived(
  counts: ResultCounts,
  bottomScanPos: BottomScanPos = "TAIL",
) {
  return deriveMetrics(counts, counts.release, bottomScanPos);
}
