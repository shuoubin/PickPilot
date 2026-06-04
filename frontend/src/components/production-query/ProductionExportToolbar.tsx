import { Button, DatePicker, Flex, InputNumber } from "antd";
import { FileExcelOutlined } from "@ant-design/icons";
import type { Dayjs } from "dayjs";

const { RangePicker } = DatePicker;

interface ProductionExportToolbarProps {
  timeRange: [Dayjs, Dayjs] | null;
  onTimeRangeChange: (range: [Dayjs, Dayjs] | null) => void;
  peakIntervalMinutes: number;
  onPeakIntervalChange: (minutes: number) => void;
  onExportExcel: () => void;
  exporting: boolean;
}

function ProductionExportToolbar({
  timeRange,
  onTimeRangeChange,
  peakIntervalMinutes,
  onPeakIntervalChange,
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
      <InputNumber
        min={1}
        max={120}
        precision={0}
        value={peakIntervalMinutes}
        onChange={(value) => {
          if (value != null) {
            onPeakIntervalChange(value);
          }
        }}
        addonBefore="峰值窗口"
        addonAfter="分钟"
        style={{ width: 200, flex: "none" }}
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
