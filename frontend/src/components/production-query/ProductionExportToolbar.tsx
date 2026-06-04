import { Button, DatePicker, Flex } from "antd";
import { FileExcelOutlined } from "@ant-design/icons";
import type { Dayjs } from "dayjs";

const { RangePicker } = DatePicker;

interface ProductionExportToolbarProps {
  timeRange: [Dayjs, Dayjs] | null;
  onTimeRangeChange: (range: [Dayjs, Dayjs] | null) => void;
  onExportExcel: () => void;
  exporting: boolean;
}

function ProductionExportToolbar({
  timeRange,
  onTimeRangeChange,
  onExportExcel,
  exporting,
}: ProductionExportToolbarProps) {
  return (
    <Flex wrap="wrap" gap={12} align="center" style={{ marginBottom: 16 }}>
      <RangePicker
        value={timeRange}
        onChange={(dates) => {
          if (!dates?.[0] || !dates[1]) {
            onTimeRangeChange(null);
            return;
          }
          onTimeRangeChange([dates[0].startOf("day"), dates[1].endOf("day")]);
        }}
        format="YYYY-MM-DD"
        placeholder={["开始日期", "结束日期"]}
        style={{ width: 240, minWidth: 240, maxWidth: 300, flex: "none" }}
        allowClear
      />
      <Button
        type="primary"
        icon={<FileExcelOutlined />}
        onClick={onExportExcel}
        loading={exporting}
      >
        导出 Excel
      </Button>
    </Flex>
  );
}

export default ProductionExportToolbar;
