import { Progress } from "antd";
import { formatBytes, formatProgressPercent } from "../utils/format";

// 小号进度条，≥90% 标红；CPU 列单独使用
export function PercentBar({ percent }: { percent: number }) {
  return (
    <div style={{ width: 120 }}>
      <Progress
        percent={percent}
        status={percent >= 90 ? "exception" : "normal"}
        size="small"
      />
    </div>
  );
}

// 进度条 + 字节数一行（字节数另起一行，避免文字挤占进度条宽度）
const UsageProgress: React.FC<{ used?: number; total?: number }> = ({
  used,
  total,
}) => {
  if (total == null) {
    return "-";
  }
  return (
    <>
      <PercentBar percent={formatProgressPercent((used ?? 0) / total)} />
      <div style={{ fontSize: 12, color: "rgba(0, 0, 0, 0.45)" }}>
        {formatBytes(used)} / {formatBytes(total)}
      </div>
    </>
  );
};

export default UsageProgress;
