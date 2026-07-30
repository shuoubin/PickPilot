import { useEffect, useMemo, useState } from "react";
import { useQuery } from "@tanstack/react-query";
import { Alert, Button, DatePicker, Flex, Select, Table } from "antd";
import type { TableColumnsType } from "antd";
import { ReloadOutlined, SearchOutlined } from "@ant-design/icons";
import dayjs, { type Dayjs } from "dayjs";
import { getSites, queryUpdateVersions } from "../api/MonitorAPI";
import { useMonitor } from "../context/MonitorContext";
import { useAuth } from "../context/AuthContext";
import { UserRole } from "../types/user";
import type { UpdateVersionRecord } from "../types/updateVersion";
import { parseEpochMs } from "../utils/parseEpochMs";

const { RangePicker } = DatePicker;

interface UpdateVersionDisplay extends UpdateVersionRecord {
  workstation_name: string;
  site_name: string;
  vip: string;
}

interface QueryFilters {
  siteId: string;
  workstationId: string;
  startTime: number;
  endTime: number;
  pageSize: number;
  pageOffset: number;
}

const DEFAULT_PAGE_SIZE = 10;

const EMPTY_FILTER: QueryFilters = {
  siteId: "",
  workstationId: "",
  startTime: 0,
  endTime: 0,
  pageSize: DEFAULT_PAGE_SIZE,
  pageOffset: 0,
};

function formatUpdateTime(value: string): string {
  const timestamp = parseEpochMs(value);
  return timestamp ? dayjs(timestamp).format("YYYY-MM-DD HH:mm:ss") : "-";
}

function formatVersion(record: UpdateVersionRecord): string {
  return record.previous_version
    ? `${record.previous_version} -> ${record.version}`
    : record.version;
}

const UpdateVersionComponent = () => {
  const { user } = useAuth();
  const { workstations } = useMonitor();
  const [siteId, setSiteId] = useState<string>();
  const [workstationId, setWorkstationId] = useState<string>();
  const [timeRange, setTimeRange] = useState<[Dayjs, Dayjs] | null>(null);
  const [queryFilters, setQueryFilters] = useState<QueryFilters>(EMPTY_FILTER);
  const [currentPage, setCurrentPage] = useState(1);
  const isSiteUser = user?.role === UserRole.SITE;

  useEffect(() => {
    if (isSiteUser && user?.site_id) {
      setSiteId(user.site_id);
    }
  }, [isSiteUser, user?.site_id]);

  const {
    data: siteData,
    isPending: isSitePending,
    error: siteError,
  } = useQuery({
    queryKey: ["siteData"],
    queryFn: getSites,
  });

  const { data, isFetching, error, refetch } = useQuery({
    queryKey: [
      "updateVersionData",
      queryFilters.siteId,
      queryFilters.startTime,
      queryFilters.endTime,
      queryFilters.workstationId,
      queryFilters.pageSize,
      queryFilters.pageOffset,
    ],
    queryFn: () =>
      queryUpdateVersions({
        start_time: queryFilters.startTime.toString(),
        end_time: queryFilters.endTime.toString(),
        workstation_id: queryFilters.workstationId,
        site_id: queryFilters.siteId,
        page_size: queryFilters.pageSize,
        page_offset: queryFilters.pageOffset,
      }),
  });

  const siteOptions = useMemo(
    () =>
      (siteData?.sites ?? []).map((site) => ({
        label: site.site_name,
        value: site.id,
      })),
    [siteData],
  );

  const workstationOptions = useMemo(
    () =>
      workstations
        .filter((workstation) => !siteId || workstation.site_id === siteId)
        .map((workstation) => ({
          label: workstation.name,
          value: workstation.id,
        })),
    [siteId, workstations],
  );

  const records = useMemo<UpdateVersionDisplay[]>(() => {
    const workstationById = new Map(
      workstations.map((workstation) => [workstation.id, workstation]),
    );
    const siteById = new Map(
      (siteData?.sites ?? []).map((site) => [site.id, site]),
    );
    return (data?.records ?? []).map((record) => {
      const workstation = workstationById.get(record.workstation_id);
      return {
        ...record,
        workstation_name: workstation?.name ?? "-",
        site_name: siteById.get(workstation?.site_id ?? "")?.site_name ?? "-",
        vip: workstation?.vip || "-",
      };
    });
  }, [data, siteData, workstations]);

  const columns: TableColumnsType<UpdateVersionDisplay> = [
    {
      title: "工位名称",
      dataIndex: "workstation_name",
      key: "workstation_name",
    },
    { title: "场地名称", dataIndex: "site_name", key: "site_name" },
    { title: "VIP", dataIndex: "vip", key: "vip" },
    {
      title: "容器名称",
      dataIndex: "container_name",
      key: "container_name",
    },
    {
      title: "镜像版本",
      key: "version",
      render: (_, record) => formatVersion(record),
    },
    {
      title: "更新时间",
      dataIndex: "update_time",
      key: "update_time",
      render: formatUpdateTime,
    },
  ];

  const applyFilters = (nextFilters: QueryFilters) => {
    if (
      nextFilters.workstationId === queryFilters.workstationId &&
      nextFilters.siteId === queryFilters.siteId &&
      nextFilters.startTime === queryFilters.startTime &&
      nextFilters.endTime === queryFilters.endTime &&
      nextFilters.pageSize === queryFilters.pageSize &&
      nextFilters.pageOffset === queryFilters.pageOffset
    ) {
      void refetch();
      return;
    }
    setQueryFilters(nextFilters);
  };

  const handleSearch = () => {
    setCurrentPage(1);
    applyFilters({
      siteId: siteId ?? "",
      workstationId: workstationId ?? "",
      startTime: timeRange?.[0].valueOf() ?? 0,
      endTime: timeRange?.[1].valueOf() ?? 0,
      pageSize: queryFilters.pageSize,
      pageOffset: 0,
    });
  };

  const handleReset = () => {
    setSiteId(undefined);
    setWorkstationId(undefined);
    setTimeRange(null);
    setCurrentPage(1);
    setQueryFilters(EMPTY_FILTER);
  };

  return (
    <>
      <Flex wrap="wrap" gap={12} align="center" style={{ marginBottom: 16 }}>
        <Select
          value={siteId}
          options={siteOptions}
          onChange={(value) => {
            setSiteId(value);
            setWorkstationId(undefined);
          }}
          placeholder="请选择场地"
          loading={isSitePending}
          showSearch
          optionFilterProp="label"
          allowClear={!isSiteUser}
          disabled={isSiteUser}
          style={{ width: 200 }}
        />
        <Select
          value={workstationId}
          options={workstationOptions}
          onChange={setWorkstationId}
          placeholder="请选择工位"
          showSearch
          optionFilterProp="label"
          allowClear
          style={{ width: 200 }}
        />
        <RangePicker
          value={timeRange}
          onChange={(dates) => {
            if (!dates?.[0] || !dates[1]) {
              setTimeRange(null);
              return;
            }
            setTimeRange([dates[0].startOf("day"), dates[1].endOf("day")]);
          }}
          format="YYYY-MM-DD"
          placeholder={["开始日期", "结束日期"]}
          allowClear
          style={{ width: 240, minWidth: 240 }}
        />
        <Button
          type="primary"
          icon={<SearchOutlined />}
          onClick={handleSearch}
          loading={isFetching}
        >
          筛选
        </Button>
        <Button icon={<ReloadOutlined />} onClick={handleReset}>
          重置
        </Button>
      </Flex>
      {siteError ? (
        <Alert
          type="error"
          showIcon
          message={`获取场地信息失败: ${siteError.message}`}
          style={{ marginBottom: 16 }}
        />
      ) : null}
      {error ? (
        <Alert
          type="error"
          showIcon
          message={`获取镜像更新记录失败: ${error.message}`}
          style={{ marginBottom: 16 }}
        />
      ) : null}
      <Table<UpdateVersionDisplay>
        rowKey={(record) => record.id}
        columns={columns}
        dataSource={records}
        loading={isFetching}
        locale={{
          emptyText: "暂无更新记录",
        }}
        pagination={{
          current: currentPage,
          pageSize: queryFilters.pageSize,
          total: Number(data?.total_count ?? 0),
          showSizeChanger: true,
          pageSizeOptions: [10, 20, 30],
          onChange: (page, pageSize) => {
            const nextPage = pageSize === queryFilters.pageSize ? page : 1;
            setCurrentPage(nextPage);
            setQueryFilters((current) => ({
              ...current,
              pageSize,
              pageOffset: (nextPage - 1) * pageSize,
            }));
          },
        }}
      />
    </>
  );
};

export default UpdateVersionComponent;
