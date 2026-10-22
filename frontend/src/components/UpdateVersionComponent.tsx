import React, { useEffect, useMemo, useState } from "react";
import { useQuery } from "@tanstack/react-query";
import {
  Alert,
  Button,
  DatePicker,
  Flex,
  Segmented,
  Select,
  Table,
  Tag,
  Tooltip,
  Typography,
} from "antd";
import type { TableColumnsType } from "antd";
import { ReloadOutlined, SearchOutlined } from "@ant-design/icons";
import dayjs, { type Dayjs } from "dayjs";
import { queryKeys } from "../api/queryKeys";
import { getServers } from "../api/serverApi";
import { getSites } from "../api/siteApi";
import {
  queryAgentUpdateVersions,
  queryUpdateVersions,
} from "../api/updateVersionApi";
import { getWorkstations } from "../api/workstationApi";
import { useAuth } from "../context/AuthContext";
import type {
  AgentUpdateRecord,
  UpdateVersionRecord,
} from "../types/updateVersion";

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
type UpdateVersionMode = "workstation" | "agent";

const UpdateVersionComponent: React.FC = () => {
  const { user, canWrite } = useAuth();
  const [mode, setMode] = useState<UpdateVersionMode>("workstation");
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
      {canWrite ? (
        <Segmented
          style={{ marginBottom: 16 }}
          value={mode}
          onChange={(value) => setMode(value as UpdateVersionMode)}
          options={[
            { label: "工位版本", value: "workstation" },
            { label: "Agent版本", value: "agent" },
          ]}
        />
      ) : null}
      {mode === "agent" && canWrite ? (
        <AgentUpdateVersions />
      ) : (
        <>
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
        </>
      )}
    </div>
  );
};

const AGENT_PAGE_SIZE = 10;

const AGENT_RESULT_LABELS: Record<string, { text: string; color: string }> = {
  acknowledged: { text: "已下发", color: "blue" },
  confirmed: { text: "已确认", color: "green" },
  failed: { text: "失败", color: "red" },
};

// 覆盖参数快照（JSON）→ "key=value; key=value"；空/非法原样展示
function formatAgentOverrides(raw: string | undefined): string {
  if (!raw) {
    return "-";
  }
  try {
    const parsed = JSON.parse(raw) as Record<string, string>;
    return Object.entries(parsed)
      .map(([key, value]) => `${key}=${value}`)
      .join("; ");
  } catch {
    return raw;
  }
}

interface AgentUpdateDisplay extends AgentUpdateRecord {
  server_name: string;
  ip: string;
  site_name: string;
}

// Agent 版本更新记录（仅管理员可见，随 mode=agent 渲染）：
// 数据来自 /api/server/agent/update-versions（云端
// necessi.agent_update_version，update 成功回复后由后端写入）
const AgentUpdateVersions: React.FC = () => {
  const [siteId, setSiteId] = useState<string>();
  const [serverId, setServerId] = useState<string>();
  const [timeRange, setTimeRange] = useState<[Dayjs, Dayjs] | null>(null);
  const [currentPage, setCurrentPage] = useState(1);

  const serversQuery = useQuery({
    queryKey: queryKeys.servers,
    queryFn: getServers,
  });
  const sitesQuery = useQuery({ queryKey: queryKeys.sites, queryFn: getSites });

  const filters = useMemo(
    () => ({
      siteId: siteId ?? "",
      serverId: serverId ?? "",
      startTime: timeRange?.[0] ? timeRange[0].valueOf() : 0,
      endTime: timeRange?.[1] ? timeRange[1].valueOf() : 0,
      pageSize: AGENT_PAGE_SIZE,
      pageOffset: (currentPage - 1) * AGENT_PAGE_SIZE,
    }),
    [siteId, serverId, timeRange, currentPage],
  );

  const { data, isFetching, error, refetch } = useQuery({
    queryKey: [
      ...queryKeys.agentUpdateVersionData,
      filters.siteId,
      filters.serverId,
      filters.startTime,
      filters.endTime,
      filters.pageSize,
      filters.pageOffset,
    ],
    queryFn: () =>
      queryAgentUpdateVersions({
        server_id: filters.serverId,
        site_id: filters.siteId,
        start_time: filters.startTime,
        end_time: filters.endTime,
        page_size: filters.pageSize,
        page_offset: filters.pageOffset,
      }),
  });

  const serverById = useMemo(
    () =>
      new Map(
        (serversQuery.data?.servers ?? []).map((server) => [server.id, server]),
      ),
    [serversQuery.data],
  );

  const records = useMemo<AgentUpdateDisplay[]>(() => {
    return (data?.records ?? []).map((record) => {
      const server = serverById.get(record.server_id ?? "");
      return {
        ...record,
        server_name: server?.name ?? "-",
        ip: server?.ip ?? "-",
        site_name: server?.site_name ?? "-",
      };
    });
  }, [data, serverById]);

  const siteOptions = useMemo(
    () =>
      (sitesQuery.data?.sites ?? []).map((site) => ({
        label: site.site_name,
        value: site.id,
      })),
    [sitesQuery.data],
  );

  // 各场地同一套 IP 模板，选项同时展示场地与 IP，避免跨场地选错服务器；
  // 选中场地后只展示该场地的服务器（与工位面板联动一致）
  const serverOptions = useMemo(
    () =>
      (serversQuery.data?.servers ?? [])
        .filter(
          (server) => !filters.siteId || server.site_id === filters.siteId,
        )
        .map((server) => ({
          label: `${server.name}（${server.site_name ?? "-"} / ${server.ip ?? "-"}）`,
          value: server.id,
        })),
    [serversQuery.data, filters.siteId],
  );

  const columns: TableColumnsType<AgentUpdateDisplay> = [
    { title: "服务器", dataIndex: "server_name", key: "server_name" },
    { title: "IP", dataIndex: "ip", key: "ip" },
    { title: "场地名称", dataIndex: "site_name", key: "site_name" },
    {
      title: "版本",
      key: "version",
      render: (_, record) =>
        record.previous_version
          ? `${record.previous_version} -> ${record.version}`
          : (record.version ?? "-"),
    },
    {
      title: "更新时间",
      dataIndex: "update_time",
      key: "update_time",
      render: (value: number | string | undefined) => formatUpdateTime(value),
    },
    {
      title: "结果",
      dataIndex: "result",
      key: "result",
      render: (value: string | undefined) => {
        const meta = AGENT_RESULT_LABELS[value ?? ""];
        return meta ? (
          <Tag color={meta.color}>{meta.text}</Tag>
        ) : (
          (value ?? "-")
        );
      },
    },
    {
      title: "覆盖参数",
      dataIndex: "config_overrides",
      key: "config_overrides",
      render: (value: string | undefined) => {
        const formatted = formatAgentOverrides(value);
        if (formatted === "-") {
          return "-";
        }
        return (
          <Tooltip title={value}>
            <Typography.Text style={{ maxWidth: 280 }} ellipsis>
              {formatted}
            </Typography.Text>
          </Tooltip>
        );
      },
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
            setServerId(undefined);
            setCurrentPage(1);
          }}
          options={siteOptions}
        />
        <Select
          style={{ width: 300 }}
          placeholder="选择服务器"
          allowClear
          value={serverId}
          onChange={(value) => {
            setServerId(value);
            setCurrentPage(1);
          }}
          options={serverOptions}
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
            setSiteId(undefined);
            setServerId(undefined);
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

      <Table<AgentUpdateDisplay>
        rowKey="id"
        size="small"
        loading={isFetching}
        columns={columns}
        dataSource={records}
        pagination={{
          current: currentPage,
          pageSize: AGENT_PAGE_SIZE,
          total,
          showSizeChanger: false,
          onChange: (page) => setCurrentPage(page),
        }}
      />
    </div>
  );
};

export default UpdateVersionComponent;
