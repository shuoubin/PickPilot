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
        showTime
        value={timeRange}
        onChange={(dates) => onTimeRangeChange(dates as [Dayjs, Dayjs] | null)}
        format="YYYY-MM-DD HH:mm"
        placeholder={["开始时间", "结束时间"]}
        style={{ width: 380, minWidth: 360, maxWidth: 400, flex: "none" }}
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
