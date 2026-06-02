import type { Dayjs } from "dayjs";

export function formatReportTime(value: Dayjs): string {
  const ms = value.millisecond();
  return `${value.format("YYYY-MM-DD_HH:mm:ss")}.${String(ms).padStart(3, "0")}`;
}
