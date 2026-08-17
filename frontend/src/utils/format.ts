/** 表格单元格统一兜底：空值显示 "-" */
export function orDash(value?: string): string {
  return value || "-";
}

export function formatBytes(bytes?: number): string {
  const value = Number(bytes ?? 0);
  if (!Number.isFinite(value) || value <= 0) {
    return "0 B";
  }

  const k = 1024;
  const sizes = ["B", "KB", "MB", "GB", "TB"];
  const i = Math.min(
    Math.floor(Math.log(value) / Math.log(k)),
    sizes.length - 1,
  );
  return `${parseFloat((value / Math.pow(k, i)).toFixed(2))} ${sizes[i]}`;
}

export function formatProgressPercent(usageRatio?: number): number {
  const percent = Number(usageRatio ?? 0) * 100;
  if (!Number.isFinite(percent)) {
    return 0;
  }
  return parseFloat(Math.min(Math.max(percent, 0), 100).toFixed(1));
}
