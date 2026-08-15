import { Progress } from "antd";
import { formatBytes, formatProgressPercent } from "../utils/format";

// 进度条一行、字节数单独一行，避免文字挤占进度条宽度
const UsageProgress: React.FC<{ used?: number; total?: number }> = ({
  used,
  total,
}) => {
  if (total == null) {
    return "-";
  }
  const percent = formatProgressPercent((used ?? 0) / total);
  return (
    <div style={{ width: 120 }}>
      <Progress
        percent={percent}
        status={percent >= 90 ? "exception" : "normal"}
        size="small"
      />
      <div style={{ fontSize: 12, color: "rgba(0, 0, 0, 0.45)" }}>
        {formatBytes(used)} / {formatBytes(total)}
      </div>
    </div>
  );
};

export default UsageProgress;
