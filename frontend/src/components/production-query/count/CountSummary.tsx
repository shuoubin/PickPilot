import type { FC } from "react";
import { Space, Typography } from "antd";
import type { CountSummaryData } from "../types";

const { Text } = Typography;

export const CountSummary: FC<{ summary: CountSummaryData }> = ({
  summary,
}) => {
  const t = summary.total_metrics;
  return (
    <Space size={30} wrap>
      <Text strong>供件总量：{t.release_count}</Text>
      <Text strong>失败总数：{t.failed_count}</Text>
      <Text strong>多件回退总数：{t.ng_back_count}</Text>
      <Text strong>超边回退总数：{t.oversize_back_count}</Text>
      <Text strong>滚动回退总数：{t.rolling_back}</Text>
    </Space>
  );
};
