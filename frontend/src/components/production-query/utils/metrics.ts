import dayjs from "dayjs";
import type { ProductionMetrics } from "../../../types/production";
import { formatHourLabel } from "./formatHourLabel";
import { parseEpochMs } from "../../../utils/parseEpochMs";

export const emptyMetrics = (): ProductionMetrics => ({
  release_count: 0,
  failed_count: 0,
  ng_back_count: 0,
  oversize_back_count: 0,
  rolling_back: 0,
});

export const aggregateMetrics = (
  target: ProductionMetrics,
  source: ProductionMetrics,
): void => {
  target.release_count += source.release_count;
  target.failed_count += source.failed_count;
  target.ng_back_count += source.ng_back_count;
  target.oversize_back_count += source.oversize_back_count;
  target.rolling_back += source.rolling_back;
};

export const formatCountHour = (
  hourLabel?: string,
  timeMs?: unknown,
): string => {
  if (hourLabel) {
    return formatHourLabel(hourLabel);
  }
  const ms = parseEpochMs(timeMs);
  if (ms > 0) {
    return dayjs(ms).format("YYYY-MM-DD HH") + "点";
  }
  return "-";
};
