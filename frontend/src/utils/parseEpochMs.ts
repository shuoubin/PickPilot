/** protobuf JSON 中 int64 常为字符串；dayjs 对数字字符串会误解析为日期 */
export function parseEpochMs(value: unknown): number {
  if (value == null || value === "") {
    return 0;
  }
  const n = typeof value === "number" ? value : Number(value);
  return Number.isFinite(n) ? n : 0;
}
