import { Button, DatePicker, Flex, Select, Space } from "antd";
import { SearchOutlined } from "@ant-design/icons";
import type { Dayjs } from "dayjs";
import { efficiencySplitOptions } from "./constants";

const { RangePicker } = DatePicker;

interface ProductionQueryToolbarProps {
  timeRange: [Dayjs, Dayjs] | null;
  onTimeRangeChange: (range: [Dayjs, Dayjs] | null) => void;
  efficiencySplit: number;
  onEfficiencySplitChange: (value: number) => void;
  onQueryCount: () => void;
  onQueryEfficiency: () => void;
  queryLoading: boolean;
}

function ProductionQueryToolbar({
  timeRange,
  onTimeRangeChange,
  efficiencySplit,
  onEfficiencySplitChange,
  onQueryCount,
  onQueryEfficiency,
  queryLoading,
}: ProductionQueryToolbarProps) {
  return (
    <Flex wrap="wrap" gap={12} align="center" style={{ marginBottom: 16 }}>
      <RangePicker
        showTime
        value={timeRange}
        onChange={(dates) => onTimeRangeChange(dates as [Dayjs, Dayjs] | null)}
        format="YYYY-MM-DD HH:mm"
        placeholder={["开始时间", "结束时间"]}
        style={{ width: 380, minWidth: 360, maxWidth: 400, flex: "none" }}
        allowClear
      />
      <Space size={4}>
        <span>按</span>
        <Select
          value={efficiencySplit}
          onChange={onEfficiencySplitChange}
          options={efficiencySplitOptions}
          size="small"
          style={{ width: 60 }}
        />
        <span>分钟计算效率</span>
      </Space>
      <Button
        type="primary"
        icon={<SearchOutlined />}
        onClick={onQueryCount}
        loading={queryLoading}
      >
        产量查询
      </Button>
      <Button
        type="primary"
        icon={<SearchOutlined />}
        onClick={onQueryEfficiency}
        loading={queryLoading}
      >
        效率查询
      </Button>
    </Flex>
  );
}

export default ProductionQueryToolbar;
