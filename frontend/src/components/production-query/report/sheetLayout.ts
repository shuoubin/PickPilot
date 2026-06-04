export interface CellRange {
  s: { r: number; c: number };
  e: { r: number; c: number };
}

export type SheetLayoutKind = "summary" | "hourly" | "peak";

export interface SheetWithMerges {
  name: string;
  data: (string | number)[][];
  merges: CellRange[];
  layout: SheetLayoutKind;
}

/** 总指标表：日期列 */
export const SUMMARY_DATE_COL_WIDTH = 14;
/** 总指标表：各指标列 */
export const SUMMARY_METRIC_COL_WIDTH = 11;
/** 总指标表：「单小时最大产能」列（表头较长） */
export const SUMMARY_MAX_HOURLY_CAPACITY_COL_WIDTH = 16;

/** 每日明细：工位列 */
export const HOURLY_WORKSTATION_COL_WIDTH = 18;
/** 每日明细：时间列 */
export const HOURLY_TIME_COL_WIDTH = 18;
/** 每日明细：各指标列 */
export const HOURLY_METRIC_COL_WIDTH = 11;
/** 每日明细：「单小时最大产能」列（表头较长） */
export const HOURLY_MAX_HOURLY_CAPACITY_COL_WIDTH = 16;

/** 峰值效率表：工位列 */
export const PEAK_WORKSTATION_COL_WIDTH = 18;
/** 峰值效率表：时间段列 */
export const PEAK_TIME_COL_WIDTH = 20;
/** 峰值效率表：数值列 */
export const PEAK_METRIC_COL_WIDTH = 14;

export function mergeHorizontal(
  row: number,
  startCol: number,
  endCol: number,
): CellRange {
  return { s: { r: row, c: startCol }, e: { r: row, c: endCol } };
}

export function mergeVertical(
  col: number,
  startRow: number,
  endRow: number,
): CellRange {
  return { s: { r: startRow, c: col }, e: { r: endRow, c: col } };
}
