export interface CellRange {
  s: { r: number; c: number };
  e: { r: number; c: number };
}

export type SheetLayoutKind = "summary" | "hourly";

export interface SheetWithMerges {
  name: string;
  data: (string | number)[][];
  merges: CellRange[];
  layout: SheetLayoutKind;
}

/** 总指标表：日期列 */
export const SUMMARY_DATE_COL_WIDTH = 14;
/** 总指标表：各指标列（含「单小时最大产能」） */
export const SUMMARY_METRIC_COL_WIDTH = 12;

/** 每日明细：工位列 */
export const HOURLY_WORKSTATION_COL_WIDTH = 18;
/** 每日明细：时间列 */
export const HOURLY_TIME_COL_WIDTH = 18;
/** 每日明细：各指标列 */
export const HOURLY_METRIC_COL_WIDTH = 12;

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
