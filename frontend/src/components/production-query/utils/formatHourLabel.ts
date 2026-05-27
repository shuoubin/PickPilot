/** 将 necessi hour 墙钟字符串格式化为可读时段 */
export function formatHourLabel(raw: string): string {
  if (!raw) return "";

  const minuteMatch = /^(\d{4}-\d{2}-\d{2})_(\d{2}):(\d{2})$/.exec(raw);
  if (minuteMatch) {
    return `${minuteMatch[1]} ${minuteMatch[2]}:${minuteMatch[3]}`;
  }

  const hourMatch = /^(\d{4}-\d{2}-\d{2})_(\d{2})$/.exec(raw);
  if (hourMatch) {
    return `${hourMatch[1]} ${hourMatch[2]}点`;
  }

  return raw.replace("_", " ");
}
