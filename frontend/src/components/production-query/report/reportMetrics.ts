import type { BottomScanPos } from "../../../types/productionReport";

export interface ResultCounts {
  grab_done: number;
  grab_failed: number;
  release: number;
  ng_back: number;
  over_size_back: number;
  rolling_back: number;
}

export interface DerivedMetrics {
  grabTotal: number;
  release: number;
  ngBack: number;
  overSizeBack: number;
  rollingBack: number;
  turnoverRate: string;
  backRate: string;
  maxHourlyCapacity: number;
}

export const SUMMARY_METRIC_HEADERS = [
  "抓取总数",
  "供件总量",
  "多件回退数",
  "超边回退数",
  "翻滚回退数",
  "周转率",
  "回退率",
  "单小时单台最大产能",
] as const;

/** @deprecated 使用 SUMMARY_METRIC_HEADERS */
export const METRIC_ROW_LABELS = SUMMARY_METRIC_HEADERS;

export const METRIC_COLUMN_COUNT = SUMMARY_METRIC_HEADERS.length;

/** 总指标表首列（日期）之后的指标列起始列号（1-based，与 Excel 一致） */
export const SUMMARY_METRIC_START_COL = 2;

const NUMERIC_METRIC_HEADERS = new Set<string>([
  "抓取总数",
  "供件总量",
  "多件回退数",
  "超边回退数",
  "翻滚回退数",
  "单小时单台最大产能",
]);

/** 总指标表中应右对齐的列号（1-based） */
export function summaryNumericCols(): number[] {
  return SUMMARY_METRIC_HEADERS.flatMap((header, index) =>
    NUMERIC_METRIC_HEADERS.has(header)
      ? [SUMMARY_METRIC_START_COL + index]
      : [],
  );
}

/** 每日明细表中应右对齐的列号（1-based） */
export function hourlyNumericCols(): number[] {
  return HOURLY_HEADERS.flatMap((header, index) =>
    NUMERIC_METRIC_HEADERS.has(header) ? [index + 1] : [],
  );
}

/** 总指标表“单小时单台最大产能“列号（1-based） */
export function summaryMaxHourlyCapacityCol(): number {
  const index = SUMMARY_METRIC_HEADERS.indexOf("单小时单台最大产能");
  return SUMMARY_METRIC_START_COL + index;
}

export const HOURLY_HEADERS = [
  "工位",
  "时间",
  "抓取总数",
  "供件总量",
  "多件回退数",
  "超边回退数",
  "翻滚回退数",
  "周转率",
  "回退率",
] as const;

export function emptyResultCounts(): ResultCounts {
  return {
    grab_done: 0,
    grab_failed: 0,
    release: 0,
    ng_back: 0,
    over_size_back: 0,
    rolling_back: 0,
  };
}

function normalizeResultKey(result: string): keyof ResultCounts | null {
  const key = result.trim().toLowerCase();
  switch (key) {
    case "grab_done":
    case "grab_failed":
    case "release":
    case "ng_back":
    case "over_size_back":
    case "rolling_back":
      return key;
    default:
      console.warn(`Unknown result key: ${result}`);
      return null;
  }
}

export function addMetricToCounts(
  counts: ResultCounts,
  result: string,
  value: number,
): void {
  const key = normalizeResultKey(result);
  if (key) {
    counts[key] += value;
  }
}

export function parseBottomScanPos(value?: string | null): BottomScanPos {
  return value?.toUpperCase() === "HEAD" ? "HEAD" : "TAIL";
}

/** 周转率分子：HEAD=release，TAIL=release+回退 */
export function turnoverNumerator(
  counts: ResultCounts,
  bottomScanPos: BottomScanPos,
): number {
  const allBack = counts.ng_back + counts.over_size_back + counts.rolling_back;
  return bottomScanPos === "HEAD" ? counts.release : counts.release + allBack;
}

// 由原始数据计算得出周转率、回退率等衍生指标
export function deriveMetrics(
  counts: ResultCounts,
  maxHourlyCapacity: number,
  bottomScanPos: BottomScanPos = "TAIL",
): DerivedMetrics {
  const grabTotal = counts.grab_done + counts.grab_failed;
  const allBack = counts.ng_back + counts.over_size_back + counts.rolling_back;
  const turnover =
    grabTotal > 0
      ? (turnoverNumerator(counts, bottomScanPos) / grabTotal) * 100
      : null;
  const back = grabTotal > 0 ? (allBack / grabTotal) * 100 : null;

  return {
    grabTotal,
    release: counts.release,
    ngBack: counts.ng_back,
    overSizeBack: counts.over_size_back,
    rollingBack: counts.rolling_back,
    turnoverRate: turnover == null ? "-" : `${turnover.toFixed(2)}%`,
    backRate: back == null ? "-" : `${back.toFixed(2)}%`,
    maxHourlyCapacity,
  };
}

export function derivedToRowValues(m: DerivedMetrics): (string | number)[] {
  return [
    m.grabTotal,
    m.release,
    m.ngBack,
    m.overSizeBack,
    m.rollingBack,
    m.turnoverRate,
    m.backRate,
    m.maxHourlyCapacity,
  ];
}

/** 每日指标表行数据 */
export function derivedToHourlyRowValues(
  m: DerivedMetrics,
): (string | number)[] {
  return derivedToRowValues(m).slice(0, -1);
}

export function formatHourTimeLabel(day: string, hour: string): string {
  return `${day} ${hour.padStart(2, "0")}点`;
}
