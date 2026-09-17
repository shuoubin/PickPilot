import React, {
  useCallback,
  useMemo,
  useState,
  useSyncExternalStore,
} from "react";
import { App, Badge, Button, Card, Form, Table, Typography } from "antd";
import type { TableColumnsType } from "antd";
import { useQuery } from "@tanstack/react-query";
import { queryKeys } from "../api/queryKeys";
import { getServers, updateServerSettings } from "../api/serverApi";
import { getWorkstations } from "../api/workstationApi";
import BatchActionToolbar from "../components/BatchActionToolbar";
import CreateServerDrawer from "../components/CreateServerDrawer";
import ListErrorAlert from "../components/ListErrorAlert";
import RuntimeVipCards from "../components/RuntimeVipCards";
import ServerActions from "../components/ServerActions";
import ServerSettingsModal from "../components/ServerSettingsModal";
import ServerVersionsModal from "../components/ServerVersionsModal";
import UpdateAgentModal from "../components/UpdateAgentModal";
import UsageProgress, { PercentBar } from "../components/UsageProgress";
import WorkstationTable from "../components/WorkstationTable";
import { useAuth } from "../context/AuthContext";
import { useBatchTaskPanel } from "../context/BatchTaskPanelContext";
import { useApiMutation } from "../hooks/useApiMutation";
import {
  getSnapshot,
  mergeLiveServer,
  subscribe,
} from "../mqtt/serverReportStore";
import {
  ServerStatus,
  serverStatusBadge,
  serverStatusLabel,
} from "../types/server";
import type { LiveServer, VipConfig } from "../types/server";
import type { ContainerInfo } from "../types/container";
import type { WorkstationInfo } from "../types/workstation";
import { compareDotVersions } from "../utils/compareDotVersions";
import { formatProgressPercent, orDash } from "../utils/format";
import { groupWorkstationsByServer } from "../utils/groupWorkstationsByServer";
import type { ServerWithWorkstations } from "../utils/groupWorkstationsByServer";
import {
  getActiveVipConfigs,
  normalizeVipConfigForForm,
} from "../utils/serverVip";
import {
  defaultVipConfigFormValues,
  validateVipConfigs,
} from "../utils/vipValidation";

// 空值筛选哨兵：场地名称/Agent 版本缺失时归入该选项（与 Excel 的"空白"项一致）
const BLANK_FILTER_VALUE = "__blank__";

const STATUS_FILTER_OPTIONS = [
  ServerStatus.ONLINE,
  ServerStatus.OFFLINE,
  ServerStatus.SLEEPING,
].map((value) => ({ text: serverStatusLabel(value), value }));

const ServerManagementPage: React.FC = () => {
  const { message } = App.useApp();
  const { canWrite, canControlContainers } = useAuth();
  const { openPanel, refresh } = useBatchTaskPanel();
  const [drawerOpen, setDrawerOpen] = useState(false);
  const [versionsServer, setVersionsServer] = useState<LiveServer | null>(null);
  const [updateAgentServer, setUpdateAgentServer] = useState<LiveServer | null>(
    null,
  );
  const [settingsServer, setSettingsServer] = useState<LiveServer | null>(null);
  const [settingsForm] = Form.useForm();
  // 主表分页受控：筛选变化时重置回第 1 页
  const [currentPage, setCurrentPage] = useState(1);
  // 批量选择（两级）：主表服务器勾选 + 展开行内工位勾选。
  // state 在页面持有 → 折叠/翻页/筛选均不丢选择
  const [selectedServerIds, setSelectedServerIds] = useState<string[]>([]);
  const [selectedWorkstations, setSelectedWorkstations] = useState<
    Record<string, string[]>
  >({});
  const [selectedOrphanIds, setSelectedOrphanIds] = useState<string[]>([]);

  const clearSelection = () => {
    setSelectedServerIds([]);
    setSelectedWorkstations({});
    setSelectedOrphanIds([]);
  };

  // 批量任务提交成功：清空选择后打开任务面板并刷新列表
  const handleBatchSubmitted = () => {
    refresh();
    openPanel();
  };

  // 订阅 MQTT 实时状态：每次上报生成新 snapshot，触发重渲染
  const liveSnapshot = useSyncExternalStore(subscribe, getSnapshot);

  const { data, isPending, error } = useQuery({
    queryKey: queryKeys.servers,
    queryFn: getServers,
  });

  const workstationsQuery = useQuery({
    queryKey: queryKeys.workstations,
    queryFn: getWorkstations,
  });

  // 行数据 = HTTP 静态信息 + MQTT 实时状态；工位按服务器持有的运行时
  // VIP 分组（需在线且持有配置内的 .10/.11 VIP），未匹配的进入孤儿区
  const { grouped, orphans } = useMemo(() => {
    const liveServers = (data?.servers ?? []).map((server) =>
      mergeLiveServer(server, liveSnapshot.states),
    );
    return groupWorkstationsByServer(
      liveServers,
      workstationsQuery.data?.workstations ?? [],
    );
  }, [data, workstationsQuery.data, liveSnapshot]);

  // 各列筛选候选项：从当前行数据去重（与列展示同源），空值另设哨兵项
  const filterOptions = useMemo(() => {
    const names = new Set<string>();
    const ips = new Set<string>();
    const sites = new Set<string>();
    const vips = new Set<string>();
    const versions = new Set<string>();
    for (const { server } of grouped) {
      names.add(server.name);
      if (server.ip) {
        ips.add(server.ip);
      }
      if (server.site_name) {
        sites.add(server.site_name);
      }
      for (const config of getActiveVipConfigs(server)) {
        if (config.virtual_ip) {
          vips.add(config.virtual_ip);
        }
      }
      if (server.agentVersion) {
        versions.add(server.agentVersion);
      }
    }
    return {
      nameOptions: Array.from(names)
        .sort((a, b) => a.localeCompare(b))
        .map((value) => ({ text: value, value })),
      ipOptions: Array.from(ips)
        .sort((a, b) => a.localeCompare(b))
        .map((value) => ({ text: value, value })),
      siteOptions: Array.from(sites)
        .sort((a, b) => a.localeCompare(b))
        .map((value) => ({ text: value, value })),
      vipOptions: Array.from(vips)
        .sort((a, b) => a.localeCompare(b))
        .map((value) => ({ text: value, value })),
      versionOptions: [
        ...Array.from(versions)
          .sort(compareDotVersions)
          .map((value) => ({ text: value, value })),
        { text: "（未上报）", value: BLANK_FILTER_VALUE },
      ],
    };
  }, [grouped]);

  // 工位容器视图由后端按 VIP 归属解析推送（对齐 develop 的 GetByVip
  // 分层：后端解析、前端纯展示），不再跨服务器聚合按名匹配——旧持有者
  // 的残留列表因此不可达。按 site_id + workstation_id 取视图，有容器
  // 则生成 ContainerInfo 供表格解析，无视图 → 空列表 → 表格显示 "-"
  const buildWorkstationContainers = (
    workstations: WorkstationInfo[],
  ): ContainerInfo[] => {
    const containers: ContainerInfo[] = [];
    for (const ws of workstations) {
      const view = liveSnapshot.workstationContainers
        .get(ws.site_id)
        ?.get(ws.workstation_id);
      if (view && view.containerName) {
        containers.push({
          name: view.containerName,
          status: view.containerStatus,
          cpuPercent: view.containerCpuPercent,
          memoryUsedBytes: view.containerMemoryUsedBytes,
          memoryLimitBytes: view.containerMemoryLimitBytes,
        });
      }
    }
    return containers;
  };

  // 批量容器操作按工位解析容器名（live 视图；解析不到 = 该工位暂无容器，
  // 工具栏提交时剔除并在确认文案中提示）
  const getContainerName = (workstation: WorkstationInfo): string | undefined =>
    liveSnapshot.workstationContainers
      .get(workstation.site_id)
      ?.get(workstation.workstation_id)?.containerName;

  const settingsMutation = useApiMutation({
    mutationFn: updateServerSettings,
    successMessage: (response) => response.message || "设置已保存并应用",
    invalidateKeys: queryKeys.servers,
    onSuccess: () => setSettingsServer(null),
  });

  const openSettings = useCallback(
    (server: LiveServer) => {
      const configs =
        server.vip_configs && server.vip_configs.length > 0
          ? server.vip_configs.map((config) =>
              normalizeVipConfigForForm(config, server.name),
            )
          : [defaultVipConfigFormValues(server)];
      settingsForm.setFieldsValue({ vip_configs: configs });
      setSettingsServer(server);
    },
    [settingsForm],
  );

  const handleSettingsOk = async () => {
    if (!settingsServer) {
      return;
    }
    const values = (await settingsForm.validateFields()) as {
      vip_configs: VipConfig[];
    };
    const filtered = values.vip_configs.map((config) => ({
      ...config,
      router_id: settingsServer.name,
    }));
    const validationError = validateVipConfigs(
      filtered,
      settingsServer,
      data?.servers ?? [],
    );
    if (validationError) {
      message.error(validationError);
      return;
    }
    settingsMutation.mutate({ id: settingsServer.id, vip_configs: filtered });
  };

  // 弹窗打开期间 MQTT 上报仍会刷新运行时 VIP 展示
  const settingsView = settingsServer
    ? mergeLiveServer(settingsServer, liveSnapshot.states)
    : null;

  const columns = useMemo<TableColumnsType<ServerWithWorkstations>>(() => {
    const base: TableColumnsType<ServerWithWorkstations> = [
      {
        title: "名称",
        key: "name",
        filters: filterOptions.nameOptions,
        filterSearch: true,
        filterMode: "tree",
        onFilter: (value, record) => record.server.name === value,
        render: (_, record) => (
          <>
            {record.server.name}
            <Badge
              count={`${record.workstations.length} 个工位`}
              style={{ marginLeft: 8, backgroundColor: "#1677ff" }}
              showZero
            />
          </>
        ),
      },
      {
        title: "IP",
        dataIndex: ["server", "ip"],
        key: "ip",
        filters: filterOptions.ipOptions,
        filterSearch: true,
        filterMode: "tree",
        onFilter: (value, record) => record.server.ip === value,
      },
      {
        title: "场地名称",
        dataIndex: ["server", "site_name"],
        key: "site_name",
        filters: filterOptions.siteOptions,
        filterSearch: true,
        filterMode: "tree",
        onFilter: (value, record) => record.server.site_name === value,
      },
      {
        title: "VIP",
        key: "vip",
        filters: filterOptions.vipOptions,
        filterSearch: true,
        filterMode: "tree",
        onFilter: (value, record) =>
          getActiveVipConfigs(record.server).some(
            (config) => config.virtual_ip === value,
          ),
        render: (_, record) => <RuntimeVipCards server={record.server} />,
      },
      {
        title: "状态",
        key: "status",
        filters: STATUS_FILTER_OPTIONS,
        filterMode: "tree",
        onFilter: (value, record) =>
          (record.server.status ?? ServerStatus.OFFLINE) === value,
        render: (_, record) => {
          const status = record.server.status ?? ServerStatus.OFFLINE;
          return (
            <Badge
              status={serverStatusBadge(status)}
              text={serverStatusLabel(status)}
            />
          );
        },
      },
      {
        title: "Agent版本",
        key: "agent_version",
        filters: filterOptions.versionOptions,
        filterSearch: true,
        filterMode: "tree",
        onFilter: (value, record) =>
          value === BLANK_FILTER_VALUE
            ? !record.server.agentVersion
            : record.server.agentVersion === value,
        render: (_, record) => orDash(record.server.agentVersion),
      },
      {
        title: "CPU使用率",
        key: "cpu",
        render: (_, record) => {
          const usage = record.server.cpuUsage;
          return usage == null ? (
            "-"
          ) : (
            <PercentBar percent={formatProgressPercent(usage)} />
          );
        },
      },
      {
        title: "内存使用率",
        key: "memory",
        render: (_, record) => (
          <UsageProgress
            used={record.server.memoryUsedBytes}
            total={record.server.memoryTotalBytes}
          />
        ),
      },
      {
        title: "磁盘使用率",
        key: "disk",
        render: (_, record) => (
          <UsageProgress
            used={record.server.diskUsedBytes}
            total={record.server.diskTotalBytes}
          />
        ),
      },
    ];
    if (canWrite) {
      base.push({
        title: "操作",
        key: "action",
        render: (_, record) => (
          <ServerActions
            server={record.server}
            onOpenVersions={setVersionsServer}
            onOpenUpdateAgent={setUpdateAgentServer}
            onOpenSettings={openSettings}
          />
        ),
      });
    }
    return base;
  }, [canWrite, openSettings, filterOptions]);

  if (error) {
    return <ListErrorAlert prefix="加载服务器列表失败" error={error} />;
  }

  if (workstationsQuery.error) {
    return (
      <ListErrorAlert
        prefix="加载工位列表失败"
        error={workstationsQuery.error}
      />
    );
  }

  return (
    <>
      <Card styles={{ body: { padding: 0 } }}>
        <div className="page-action-toolbar-host">
          <BatchActionToolbar
            selectedServerIds={selectedServerIds}
            selectedWorkstations={selectedWorkstations}
            grouped={grouped}
            orphans={orphans}
            selectedOrphanIds={selectedOrphanIds}
            getContainerName={getContainerName}
            canWrite={canWrite}
            canControlContainers={canControlContainers}
            onClearSelection={clearSelection}
            onSubmitted={handleBatchSubmitted}
            leading={
              canWrite ? (
                <Button type="primary" onClick={() => setDrawerOpen(true)}>
                  添加服务器
                </Button>
              ) : undefined
            }
          />
        </div>
        <div className="page-action-toolbar-body">
          <Table<ServerWithWorkstations>
            rowKey={(record) => record.server.id}
            loading={isPending}
            columns={columns}
            dataSource={grouped}
            locale={{
              filterSearchPlaceholder: "搜索",
              filterCheckAll: "全选",
              filterConfirm: "确定",
              filterReset: "重置",
            }}
            pagination={{
              current: currentPage,
              pageSize: 10,
              onChange: setCurrentPage,
            }}
            onChange={(_pagination, _filters, _sorter, extra) => {
              if (extra.action === "filter") {
                setCurrentPage(1);
              }
            }}
            rowSelection={{
              selectedRowKeys: selectedServerIds,
              onChange: (keys) => setSelectedServerIds(keys as string[]),
              // 翻页/筛选后跨页保留勾选
              preserveSelectedRowKeys: true,
            }}
            expandable={{
              expandedRowRender: (record) => (
                <WorkstationTable
                  workstations={record.workstations}
                  containers={buildWorkstationContainers(record.workstations)}
                  size="small"
                  rowSelection={{
                    selectedRowKeys:
                      selectedWorkstations[record.server.id] ?? [],
                    onChange: (keys) =>
                      setSelectedWorkstations((prev) => ({
                        ...prev,
                        [record.server.id]: keys as string[],
                      })),
                    preserveSelectedRowKeys: true,
                  }}
                />
              ),
            }}
          />

          {orphans.length > 0 ? (
            <div style={{ marginTop: 24 }}>
              <Typography.Title level={5}>未关联服务器的工位</Typography.Title>
              <WorkstationTable
                workstations={orphans}
                containers={buildWorkstationContainers(orphans)}
                size="small"
                showSiteAndVip
                pagination={{ pageSize: 10 }}
                rowSelection={{
                  selectedRowKeys: selectedOrphanIds,
                  onChange: (keys) => setSelectedOrphanIds(keys as string[]),
                  preserveSelectedRowKeys: true,
                }}
              />
            </div>
          ) : null}
        </div>
      </Card>

      <CreateServerDrawer
        open={drawerOpen}
        onClose={() => setDrawerOpen(false)}
      />

      <ServerVersionsModal
        serverId={versionsServer?.id ?? null}
        serverName={versionsServer?.name ?? ""}
        open={versionsServer != null}
        onClose={() => setVersionsServer(null)}
      />

      <UpdateAgentModal
        server={updateAgentServer}
        open={updateAgentServer != null}
        onClose={() => setUpdateAgentServer(null)}
      />

      <ServerSettingsModal
        open={settingsServer != null}
        confirmLoading={settingsMutation.isPending}
        currentServer={settingsView}
        form={settingsForm}
        onOk={() => void handleSettingsOk()}
        onCancel={() => setSettingsServer(null)}
      />
    </>
  );
};

export default ServerManagementPage;
