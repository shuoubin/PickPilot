import type { FC } from "react";
import { Space, Typography } from "antd";
import type { EfficiencySummaryData } from "../types";

const { Text } = Typography;

export const EfficiencySummary: FC<{ summary: EfficiencySummaryData }> = ({
  summary,
}) => {
  const peak = summary.peak;
  return (
    <Space size={30} wrap>
      <Text strong>峰值时间段: {peak.start_time}</Text>
      <Text strong>{peak.end_time}</Text>
      <Text strong>供件量: {peak.release_count}</Text>
      <Text strong>峰值效率: {peak.efficiency.toFixed(1)}</Text>
    </Space>
  );
};
