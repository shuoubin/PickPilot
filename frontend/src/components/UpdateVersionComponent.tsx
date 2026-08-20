import React, { useEffect, useMemo, useState } from "react";
import { useQuery } from "@tanstack/react-query";
import { Alert, Button, DatePicker, Flex, Select, Table } from "antd";
import type { TableColumnsType } from "antd";
import { ReloadOutlined, SearchOutlined } from "@ant-design/icons";
import dayjs, { type Dayjs } from "dayjs";
import { queryKeys } from "../api/queryKeys";
import { getSites } from "../api/siteApi";
import { queryUpdateVersions } from "../api/updateVersionApi";
import { getWorkstations } from "../api/workstationApi";
import { useAuth } from "../context/AuthContext";
import type { UpdateVersionRecord } from "../types/updateVersion";

const { RangePicker } = DatePicker;

const DEFAULT_PAGE_SIZE = 10;

interface UpdateVersionDisplay extends UpdateVersionRecord {
  workstation_name: string;
  site_name: string;
  vip: string;
}

function toEpochMs(value: number | string | undefined): number {
  return typeof value === "number" ? value : Number(value ?? 0);
}

function formatUpdateTime(value: number | string | undefined): string {
  const ms = toEpochMs(value);
  return ms > 0 ? dayjs(ms).format("YYYY-MM-DD HH:mm:ss") : "-";
}

function formatVersion(record: UpdateVersionRecord): string {
  return record.previous_version
    ? `${record.previous_version} -> ${record.version}`
    : (record.version ?? "-");
}

// 「更新镜像记录」面板：筛选（场地/工位/时间范围）+ 分页表格。
// 数据来自 /api/necessi/update-versions（云端 necessi.update_version，
// deploy 成功后由后端写入）；站点用户锁定自己的场地
const UpdateVersionComponent: React.FC = () => {
  const { user } = useAuth();
  const [siteId, setSiteId] = useState<string>();
  const [workstationId, setWorkstationId] = useState<string>();
  const [timeRange, setTimeRange] = useState<[Dayjs, Dayjs] | null>(null);
  const [currentPage, setCurrentPage] = useState(1);

  // 站点用户锁定自己的场地
  useEffect(() => {
    if (user?.site_id) {
      setSiteId(user.site_id);
    }
  }, [user]);

  const sitesQuery = useQuery({ queryKey: queryKeys.sites, queryFn: getSites });
  const workstationsQuery = useQuery({
    queryKey: queryKeys.workstations,
    queryFn: getWorkstations,
  });

  const filters = useMemo(
    () => ({
      siteId: siteId ?? "",
      workstationId: workstationId ?? "",
      startTime: timeRange?.[0] ? timeRange[0].valueOf() : 0,
      endTime: timeRange?.[1] ? timeRange[1].valueOf() : 0,
      pageSize: DEFAULT_PAGE_SIZE,
      pageOffset: (currentPage - 1) * DEFAULT_PAGE_SIZE,
    }),
    [siteId, workstationId, timeRange, currentPage],
  );

  const { data, isFetching, error, refetch } = useQuery({
    queryKey: [
      ...queryKeys.updateVersionData,
      filters.siteId,
      filters.workstationId,
      filters.startTime,
      filters.endTime,
      filters.pageSize,
      filters.pageOffset,
    ],
    queryFn: () =>
      queryUpdateVersions({
        start_time: filters.startTime,
        end_time: filters.endTime,
        workstation_id: filters.workstationId,
        site_id: filters.siteId,
        page_size: filters.pageSize,
        page_offset: filters.pageOffset,
      }),
  });

  const siteOptions = useMemo(
    () =>
      (sitesQuery.data?.sites ?? []).map((site) => ({
        label: site.site_name,
        value: site.id,
      })),
    [sitesQuery.data],
  );

  const workstationOptions = useMemo(
    () =>
      (workstationsQuery.data?.workstations ?? [])
        .filter(
          (workstation) =>
            !filters.siteId || workstation.site_id === filters.siteId,
        )
        .map((workstation) => ({
          label: workstation.name,
          value: workstation.workstation_id,
        })),
    [workstationsQuery.data, filters.siteId],
  );

  const records = useMemo<UpdateVersionDisplay[]>(() => {
    const workstationById = new Map(
      (workstationsQuery.data?.workstations ?? []).map((workstation) => [
        workstation.workstation_id,
        workstation,
      ]),
    );
    const siteById = new Map(
      (sitesQuery.data?.sites ?? []).map((site) => [site.id, site]),
    );
    return (data?.records ?? []).map((record) => {
      const workstation = workstationById.get(record.workstation_id ?? "");
      return {
        ...record,
        workstation_name: workstation?.name ?? "-",
        site_name: siteById.get(workstation?.site_id ?? "")?.site_name ?? "-",
        vip: workstation?.vip ?? "-",
      };
    });
  }, [data, sitesQuery.data, workstationsQuery.data]);

  const columns: TableColumnsType<UpdateVersionDisplay> = [
    {
      title: "工位名称",
      dataIndex: "workstation_name",
      key: "workstation_name",
    },
    { title: "场地名称", dataIndex: "site_name", key: "site_name" },
    { title: "VIP", dataIndex: "vip", key: "vip" },
    { title: "容器名称", dataIndex: "container_name", key: "container_name" },
    {
      title: "镜像版本",
      key: "version",
      render: (_, record) => formatVersion(record),
    },
    {
      title: "更新时间",
      dataIndex: "update_time",
      key: "update_time",
      render: (value: number | string | undefined) => formatUpdateTime(value),
    },
  ];

  const total = Number(data?.total_count ?? 0);

  return (
    <div>
      <Flex gap="small" wrap style={{ marginBottom: 16 }}>
        <Select
          style={{ width: 220 }}
          placeholder="选择场地"
          allowClear
          value={siteId}
          onChange={(value) => {
            setSiteId(value);
            setWorkstationId(undefined);
            setCurrentPage(1);
          }}
          options={siteOptions}
        />
        <Select
          style={{ width: 220 }}
          placeholder="选择工位"
          allowClear
          value={workstationId}
          onChange={(value) => {
            setWorkstationId(value);
            setCurrentPage(1);
          }}
          options={workstationOptions}
        />
        <RangePicker
          value={timeRange}
          onChange={(value) => {
            setTimeRange(value as [Dayjs, Dayjs] | null);
            setCurrentPage(1);
          }}
        />
        <Button icon={<SearchOutlined />} onClick={() => void refetch()}>
          查询
        </Button>
        <Button
          icon={<ReloadOutlined />}
          onClick={() => {
            setTimeRange(null);
            setWorkstationId(undefined);
            setCurrentPage(1);
            void refetch();
          }}
        >
          刷新
        </Button>
      </Flex>

      {error ? (
        <Alert
          type="error"
          showIcon
          style={{ marginBottom: 16 }}
          message={error.message}
        />
      ) : null}

      <Table<UpdateVersionDisplay>
        rowKey="id"
        size="small"
        loading={isFetching}
        columns={columns}
        dataSource={records}
        pagination={{
          current: currentPage,
          pageSize: DEFAULT_PAGE_SIZE,
          total,
          showSizeChanger: false,
          onChange: (page) => setCurrentPage(page),
        }}
      />
    </div>
  );
};

export default UpdateVersionComponent;
