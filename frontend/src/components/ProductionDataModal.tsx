import React, { useRef, useState } from "react";
import {
  Modal,
  DatePicker,
  Button,
  Table,
  Space,
  message,
  Spin,
  Typography,
  Card,
  Select,
  Progress,
} from "antd";
import { SearchOutlined, DownloadOutlined } from "@ant-design/icons";
import type { ColumnsType } from "antd/es/table";
import type { Key } from "antd/es/table/interface";
import type { Dayjs } from "dayjs";
import dayjs from "dayjs";
import {
  queryProductionCount,
  queryProductionEfficiency,
} from "../api/MonitorAPI";
import type {
  ProductionCountResponse,
  ProductionEfficiencyItem,
  ProductionMetrics,
} from "../types/production";
import { useMonitor } from "../context/MonitorContext";

const { RangePicker } = DatePicker;
const { Text } = Typography;

const emptyMetrics = (): ProductionMetrics => ({
  release_count: 0,
  failed_count: 0,
  ng_back_count: 0,
  oversize_back_count: 0,
  rolling_back: 0,
});

const efficiencyColumns: ColumnsType<ProductionEfficiencyItem> = [
  {
    title: "起始时间",
    dataIndex: "start_time",
    key: "start_time",
    width: 120,
    align: "center",
  },
  {
    title: "截止时间",
    dataIndex: "end_time",
    key: "end_time",
    width: 120,
    align: "center",
  },
  {
    title: "供件量",
    dataIndex: "release_count",
    key: "release_count",
    width: 100,
    align: "center",
  },
  {
    title: "折算效率(件/小时)",
    dataIndex: "efficiency",
    key: "efficiency",
    width: 160,
    align: "center",
    render: (value: number) => (value != null ? value.toFixed(1) : "-"),
  },
];

interface ProductionDataModalProps {
  workstationIds: string[];
  visible: boolean;
  onClose: () => void;
}

// 方案一：只区分总量与效率，工位字段必选（每次查询都带工位列表）
type CountRow = {
  workstation_id: string;
  workstation_name: string;
  time_ms: number;
  hour: string;
  release_count: number;
  failed_count: number;
  ng_back_count: number;
  oversize_back_count: number;
  rolling_back: number;
};
type EfficiencyRow = ProductionEfficiencyItem & {
  workstation_id: string;
  workstation_name: string;
};
type ProductionTableRow = CountRow | EfficiencyRow;

const countColumns: ColumnsType<CountRow> = [
  {
    title: "供件时段",
    dataIndex: "hour",
    key: "hour",
    width: 120,
    align: "center",
  },
  {
    title: "供件量",
    dataIndex: "release_count",
    key: "release_count",
    width: 120,
    align: "center",
  },
  {
    title: "多件回退数",
    dataIndex: "ng_back_count",
    key: "ng_back_count",
    width: 140,
    align: "center",
  },
  {
    title: "超边回退数",
    dataIndex: "oversize_back_count",
    key: "oversize_back_count",
    width: 160,
    align: "center",
  },
  {
    title: "滚动回退数",
    dataIndex: "rolling_back",
    key: "rolling_back",
    width: 140,
    align: "center",
  },
  {
    title: "失败数",
    dataIndex: "failed_count",
    key: "failed_count",
    width: 120,
    align: "center",
  },
];

const EXPORT_FORMAT = "YYYYMMDDHHmm";

const efficiencySplitOptions = [
  { label: "1", value: 1 },
  { label: "5", value: 5 },
  { label: "10", value: 10 },
];

const ProductionDataModal: React.FC<ProductionDataModalProps> = ({
  workstationIds,
  visible,
  onClose,
}) => {
  const { workstations } = useMonitor();
  const [timeRange, setTimeRange] = useState<[Dayjs, Dayjs] | null>(null);
  const [tableData, setTableData] = useState<(CountRow | EfficiencyRow)[]>([]);
  const [totalData, setTotalData] = useState<ProductionCountResponse | null>(
    null,
  );
  const [efficiencyData, setEfficiencyData] = useState<
    ProductionEfficiencyItem[] | null
  >(null);
  const [loading, setLoading] = useState(false);
  const [queryProgress, setQueryProgress] = useState(0);
  const [efficiencySplit, setEfficiencySplit] = useState<number>(5);
  const [selectedRowKeys, setSelectedRowKeys] = useState<Key[]>([]);
  const isQueryCount = useRef(true);

  const validateTimeRange = (): boolean => {
    if (!timeRange || !timeRange[0] || !timeRange[1]) {
      message.warning("请选择有效的开始和结束时间！");
      return false;
    }
    if (timeRange[0].isAfter(timeRange[1])) {
      message.warning("开始时间不能晚于结束时间！");
      return false;
    }
    return true;
  };

  const fetchData = async () => {
    if (!validateTimeRange()) return;
    if (!workstationIds?.length) {
      message.warning("没有可查询的工位！");
      return;
    }
    const startTimeMs = timeRange![0].valueOf();
    const endTimeMs = timeRange![1].valueOf();

    try {
      setLoading(true);
      setTableData([]);
      setTotalData(null);
      setEfficiencyData(null);
      setQueryProgress(0);

      const allData: (CountRow | EfficiencyRow)[] = [];
      const workstationMap = new Map(workstations.map((w) => [w.id, w.name]));
      const countTotalsAgg = emptyMetrics();
      const efficiencyItemsAccum: ProductionEfficiencyItem[] = [];

      const promises = workstationIds.map((wsId) => {
        const wsName = workstationMap.get(wsId) ?? wsId;
        if (isQueryCount.current) {
          return queryProductionCount(wsId, startTimeMs, endTimeMs).then(
            (data) => ({
              wsId,
              wsName,
              data,
              type: "count" as const,
            }),
          );
        }
        return queryProductionEfficiency(
          wsId,
          startTimeMs,
          endTimeMs,
          efficiencySplit,
        ).then((data) => ({
          wsId,
          wsName,
          data,
          type: "efficiency" as const,
        }));
      });

      const results = await Promise.allSettled(promises);

      results.forEach((result, i) => {
        const wsName =
          workstationMap.get(workstationIds[i]) ?? workstationIds[i];
        if (result.status === "fulfilled") {
          const { wsId, data, type } = result.value;
          if (type === "count" && data?.total_metrics) {
            const tm = data.total_metrics;
            countTotalsAgg.release_count += tm.release_count;
            countTotalsAgg.failed_count += tm.failed_count;
            countTotalsAgg.ng_back_count += tm.ng_back_count;
            countTotalsAgg.oversize_back_count += tm.oversize_back_count;
            countTotalsAgg.rolling_back += tm.rolling_back;
            data.hourly_counts?.forEach((item) => {
              const m = item.metrics ?? emptyMetrics();
              allData.push({
                time_ms: item.time_ms,
                hour: dayjs(item.time_ms).format("YYYY-MM-DD HH:mm") + "点",
                release_count: m.release_count,
                failed_count: m.failed_count,
                ng_back_count: m.ng_back_count,
                oversize_back_count: m.oversize_back_count,
                rolling_back: m.rolling_back,
                workstation_id: wsId,
                workstation_name: wsName,
              });
            });
          } else if (type === "efficiency" && data?.items) {
            efficiencyItemsAccum.push(...data.items);
            data.items.forEach((item) => {
              allData.push({
                ...item,
                workstation_id: wsId,
                workstation_name: wsName,
              } as EfficiencyRow);
            });
          }
        } else {
          console.error(`查询工位 ${wsName} 数据失败：`, result.reason);
          message.warning(`工位 ${wsName} 查询失败`);
        }
      });

      if (isQueryCount.current) {
        setTotalData({
          total_metrics: { ...countTotalsAgg },
          hourly_counts: [],
        });
        setEfficiencyData(null);
      } else {
        efficiencyItemsAccum.sort((a, b) => b.efficiency - a.efficiency);
        setEfficiencyData(efficiencyItemsAccum);
        setTotalData(null);
      }

      setTableData(allData);
      setSelectedRowKeys(
        allData.map((_, index) => {
          const item = allData[index];
          return `${item.workstation_id}_${index}` as Key;
        }),
      );
      setQueryProgress(100);
      message.success(`成功查询 ${workstationIds.length} 个工位的数据！`);
    } catch (error) {
      console.error("批量查询失败：", error);
      message.error("批量查询失败");
    } finally {
      setLoading(false);
    }
  };

  const exportTableToCsv = () => {
    if (tableData.length === 0) {
      message.warning("暂无数据，无法导出！");
      return;
    }
    if (selectedRowKeys.length === 0) {
      message.warning("请先勾选要导出的数据");
      return;
    }
    if (!validateTimeRange()) return;
    const startTimeStr = timeRange![0].format(EXPORT_FORMAT);
    const endTimeStr = timeRange![1].format(EXPORT_FORMAT);

    const keySet = new Set(selectedRowKeys);
    const dataToExport = tableData.filter((_, index) => {
      const item = tableData[index];
      return keySet.has(`${item.workstation_id}_${index}` as Key);
    });

    const columns = getColumns();
    const headers = columns.map((item) => item.title as string);
    let rows: (string | number)[][] = [];
    if (isQueryCount.current) {
      const countData = dataToExport as CountRow[];
      rows = countData.map((item) => [
        item.workstation_name,
        item.hour,
        item.release_count,
        item.ng_back_count,
        item.oversize_back_count,
        item.rolling_back,
        item.failed_count,
      ]);
    } else {
      const effData = dataToExport as EfficiencyRow[];
      rows = effData.map((item) => [
        item.workstation_name,
        item.start_time,
        item.end_time,
        item.release_count,
        item.efficiency.toFixed(1),
      ]);
    }

    const csvContent = `\uFEFF${headers.join(",")}\n${rows.map((row) => row.join(",")).join("\n")}`;
    const blob = new Blob([csvContent], { type: "text/csv;charset=utf-8;" });
    const url = URL.createObjectURL(blob);
    const link = document.createElement("a");
    link.href = url;
    const fileName = isQueryCount.current ? "生产" : "效率";
    const workstationMap = new Map(workstations.map((w) => [w.id, w.name]));
    const nameParts = workstationIds.map((id) => workstationMap.get(id) ?? id);
    link.download = `${fileName}数据_${nameParts.join("_")}_${startTimeStr}_${endTimeStr}.csv`;
    document.body.appendChild(link);
    link.click();
    document.body.removeChild(link);
    URL.revokeObjectURL(url);
    message.success(`${fileName}文件导出成功`);
  };

  const TotalCard: React.FC = () => {
    if (isQueryCount.current && totalData) {
      const t = totalData.total_metrics;
      return (
        <Space size={30} wrap>
          <Text strong>供件总量：{t.release_count}</Text>
          <Text strong>失败总数：{t.failed_count}</Text>
          <Text strong>多件回退总数：{t.ng_back_count}</Text>
          <Text strong>超边回退总数：{t.oversize_back_count}</Text>
          <Text strong>滚动回退总数：{t.rolling_back}</Text>
        </Space>
      );
    }
    if (!isQueryCount.current && efficiencyData && efficiencyData.length > 0) {
      const max = efficiencyData[0];
      return (
        <Space size={30} wrap>
          <Text strong>峰值时间段: {max.start_time}</Text>
          <Text strong>{max.end_time}</Text>
          <Text strong>供件量: {max.release_count}</Text>
          <Text strong>峰值效率: {max.efficiency.toFixed(1)}</Text>
        </Space>
      );
    }
    return null;
  };

  // 获取动态列定义（始终带工位列）
  const getColumns = (): ColumnsType<ProductionTableRow> => {
    const baseColumns = isQueryCount.current ? countColumns : efficiencyColumns;
    const workstationNames = Array.from(
      new Set(tableData.map((item) => item.workstation_name)),
    );
    const workstationColumn = {
      title: "工位名称",
      dataIndex: "workstation_name",
      key: "workstation_name",
      width: 150,
      align: "center" as const,
      filters:
        tableData.length > 0
          ? workstationNames.map((name) => ({ text: name, value: name }))
          : [],
      onFilter: (value: Key | boolean, record: ProductionTableRow) =>
        (record as CountRow | EfficiencyRow).workstation_name === value,
    };
    return [
      workstationColumn,
      ...baseColumns,
    ] as ColumnsType<ProductionTableRow>;
  };

  const resetState = () => {
    setTimeRange(null);
    setTableData([]);
    setTotalData(null);
    setEfficiencyData(null);
    setQueryProgress(0);
    setSelectedRowKeys([]);
  };

  const handleClose = () => {
    resetState();
    onClose();
  };

  return (
    <Modal
      title={
        workstationIds.length > 1 ? "批量查询所有工位生产数据" : "生产数据查询"
      }
      open={visible}
      onCancel={handleClose}
      width={workstationIds.length > 1 ? 1200 : 1000}
      destroyOnClose
      footer={[
        <div
          key="footer-container"
          style={{
            width: "100%",
            display: "flex",
            flexDirection: "row",
            justifyContent: "space-between",
            alignItems: "center",
          }}
        >
          <Space size={16}>
            <Button
              type="primary"
              icon={<SearchOutlined />}
              onClick={() => {
                isQueryCount.current = true;
                fetchData();
              }}
              loading={loading}
            >
              产量查询
            </Button>
            <Button
              type="primary"
              icon={<SearchOutlined />}
              onClick={() => {
                isQueryCount.current = false;
                fetchData();
              }}
              loading={loading}
            >
              效率查询
            </Button>
          </Space>

          <Space size={8}>
            <Button
              type="primary"
              icon={<DownloadOutlined />}
              onClick={exportTableToCsv}
              disabled={
                loading ||
                tableData.length === 0 ||
                selectedRowKeys.length === 0
              }
            >
              导出
            </Button>
            <Button key="ok" type="primary" onClick={handleClose}>
              关闭
            </Button>
          </Space>
        </div>,
      ]}
    >
      <Spin spinning={loading} tip="正在查询数据...">
        <Space
          direction="vertical"
          style={{
            width: "100%",
            marginBottom: 20,
          }}
        >
          <Space
            direction="horizontal"
            style={{
              display: "flex",
              alignItems: "center",
              width: "100%",
            }}
          >
            <RangePicker
              showTime
              value={timeRange}
              onChange={(dates) => setTimeRange(dates as [Dayjs, Dayjs] | null)}
              format="YYYY-MM-DD HH:mm"
              placeholder={["开始时间", "结束时间"]}
              style={{ flexGrow: 1 }}
              allowClear
            />
            <span
              style={{
                border: "1px solid #d9d9d9",
                borderRadius: "6px",
                padding: "4px 8px",
                display: "inline-flex",
                alignItems: "center",
              }}
            >
              按
              <Select
                value={efficiencySplit}
                onChange={setEfficiencySplit}
                options={efficiencySplitOptions}
                size="small"
                style={{ width: 60, margin: "0 4px" }}
                variant="borderless"
                popupMatchSelectWidth={false}
              />
              分钟计算效率
            </span>
          </Space>

          {workstationIds.length > 1 && loading && (
            <Progress
              percent={queryProgress}
              status="active"
              format={(percent) => `查询进度: ${percent}%`}
            />
          )}
        </Space>

        {(totalData || (efficiencyData && efficiencyData.length > 0)) && (
          <Card
            style={{ marginBottom: 20 }}
            bordered
            styles={{ body: { padding: "12px" } }}
          >
            <TotalCard />
          </Card>
        )}

        <Table
          columns={getColumns()}
          dataSource={tableData}
          rowSelection={{
            selectedRowKeys,
            onChange: (keys) => setSelectedRowKeys(keys as Key[]),
          }}
          loading={loading}
          bordered
          pagination={
            workstationIds.length > 1
              ? {
                  pageSize: 50,
                  showSizeChanger: true,
                  showTotal: (total) => `共 ${total} 条记录`,
                }
              : false
          }
          scroll={{ x: "max-content", y: 350 }}
          locale={{ emptyText: "暂无生产数据，请先查询" }}
          size="middle"
          rowKey={(record, index) => {
            const item = record as CountRow | EfficiencyRow;
            return `${item.workstation_id}_${index}`;
          }}
        />
      </Spin>
    </Modal>
  );
};

export default ProductionDataModal;
