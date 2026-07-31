"use client";
import React, { useMemo, useState } from "react";
import {
  Alert,
  Badge,
  message,
  Skeleton,
  Table,
  Progress,
  Button,
  Form,
  Popconfirm,
  Typography,
} from "antd";
import type { TableColumnsType } from "antd";
import { SettingOutlined } from "@ant-design/icons";
import type { ServerInfo, VipConfig, GetServerResponse } from "../types/server";
import { ConvertToServerStatus, ServerStatus, VipRole } from "../types/server";
import type { WorkstationDisplayInfo } from "../types/workstation";
import NewServerComponent from "./NewServerComponent";
import NewWorkstationComponent from "./NewWorkstationComponent";
import DeleteConfirmComponent from "./DeleteConfirmComponent";
import PublishModelComponent from "./PublishModelComponent";
import WorkstationTable from "./WorkstationTable";
import RuntimeVipCards from "./RuntimeVipCards";
import ServerSettingsModal from "./ServerSettingsModal";
import { ProductionExportSection } from "./production-query";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import {
  deleteServer,
  sleepServer,
  updateServerSettings,
  wakeServer,
} from "../api/MonitorAPI";
import { SERVER_DATA_QUERY_KEY } from "../queries/serverDataQuery";
import { useMonitor } from "../context/MonitorContext";
import { ContainerStatus, hasContainer } from "../types/container";
import {
  groupWorkstationsByServer,
  type ServerWithWorkstations,
} from "../utils/groupWorkstationsByServer";
import { validateVipConfigs } from "../utils/vipValidation";
import {
  normalizeVipConfigForForm,
  serverHasMasterVipConfig,
} from "../utils/serverVip";
import { patchServerInCache } from "../utils/serverDataCache";
import { waitForVipConvergence } from "../utils/waitForVipConvergence";
import { useAuth } from "../context/AuthContext";

const ServerComponent: React.FC = () => {
  const { canWrite, canControlContainers } = useAuth();
  const {
    servers,
    workstations: rawWorkstations,
    isServerPending,
    isWorkstationPending,
    serverError,
    workstationError,
  } = useMonitor();

  const [selectedWorkstationIds, setSelectedWorkstationIds] = useState<
    string[]
  >([]);

  const workstations: WorkstationDisplayInfo[] = useMemo(
    () =>
      rawWorkstations.map((w) => {
        const container = hasContainer(w.container) ? w.container : undefined;
        return {
          ...w,
          container,
          imageVersion: container?.image ?? "",
          status: container?.status ?? ContainerStatus.UNSPECIFIED,
        };
      }),
    [rawWorkstations],
  );

  const { grouped, orphans } = useMemo(
    () => groupWorkstationsByServer(servers, workstations),
    [servers, workstations],
  );

  if (isServerPending || isWorkstationPending) {
    return <Skeleton active />;
  }

  if (serverError) {
    return (
      <Alert
        message={"获取服务器信息失败: " + serverError.message}
        type="error"
        showIcon
      />
    );
  }

  if (workstationError) {
    return (
      <Alert
        message={"获取工位信息失败: " + workstationError.message}
        type="error"
        showIcon
      />
    );
  }

  return (
    <>
      {canWrite ? <PublishModelComponent /> : null}
      <ProductionExportSection
        workstations={workstations}
        selectedWorkstationIds={selectedWorkstationIds}
      />
      <ServerLists
        grouped={grouped}
        orphans={orphans}
        selectedWorkstationIds={selectedWorkstationIds}
        onSelectionChange={setSelectedWorkstationIds}
        canWrite={canWrite}
        canControlContainers={canControlContainers}
      />
      {canWrite ? (
        <div style={{ display: "flex", gap: 8, marginTop: 16 }}>
          <NewServerComponent />
        </div>
      ) : null}
    </>
  );
};

const ServerLists = ({
  grouped,
  orphans,
  selectedWorkstationIds,
  onSelectionChange,
  canWrite,
  canControlContainers,
}: {
  grouped: ServerWithWorkstations[];
  orphans: WorkstationDisplayInfo[];
  selectedWorkstationIds: string[];
  onSelectionChange: (ids: string[]) => void;
  canWrite: boolean;
  canControlContainers: boolean;
}) => {
  const queryClient = useQueryClient();
  const [isSettingsModalOpen, setIsSettingsModalOpen] = useState(false);
  const [currentServer, setCurrentServer] = useState<ServerInfo | null>(null);
  const [settingsForm] = Form.useForm();
  const [powerActionId, setPowerActionId] = useState<string | null>(null);

  const allServers = useMemo(
    () => grouped.map((item) => item.server),
    [grouped],
  );

  const mutation = useMutation({
    mutationFn: deleteServer,
    onSuccess: () => {
      message.success("删除服务器成功");
    },
    onError: (error) => {
      message.error("删除服务器失败: " + error.message);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: [...SERVER_DATA_QUERY_KEY] }),
  });

  const updateMutation = useMutation({
    mutationFn: async (values: {
      disk_threshold_percent: number;
      vip_configs: VipConfig[];
    }) => {
      if (!currentServer) {
        return;
      }
      await updateServerSettings({
        id: currentServer.id,
        disk_threshold_percent: values.disk_threshold_percent,
        vip_configs: values.vip_configs,
      });
    },
    onMutate: async (variables) => {
      if (!currentServer) {
        return;
      }
      const serverId = currentServer.id;
      await queryClient.cancelQueries({ queryKey: [...SERVER_DATA_QUERY_KEY] });
      const previous = queryClient.getQueryData<GetServerResponse>([
        ...SERVER_DATA_QUERY_KEY,
      ]);
      patchServerInCache(queryClient, serverId, (server) => ({
        ...server,
        disk_threshold_percent: variables.disk_threshold_percent,
        vip_configs: variables.vip_configs,
      }));
      return { previous, serverId };
    },
    onSuccess: (_data, _variables, context) => {
      const serverId = context?.serverId ?? currentServer?.id;
      if (serverId) {
        void waitForVipConvergence(queryClient, serverId);
      }
      message.success("设置已保存并应用");
      setIsSettingsModalOpen(false);
      settingsForm.resetFields();
    },
    onError: (error, _variables, context) => {
      if (context?.previous) {
        queryClient.setQueryData([...SERVER_DATA_QUERY_KEY], context.previous);
      }
      message.error("设置更新失败: " + error.message);
    },
  });

  const patchServerStatus = (serverId: string, status: ServerStatus) => {
    patchServerInCache(queryClient, serverId, (server) => {
      if (status === ServerStatus.SLEEPING) {
        return { ...server, status, vips: [] };
      }
      return { ...server, status };
    });
  };

  const sleepMutation = useMutation({
    mutationFn: sleepServer,
    onSuccess: (data, variables) => {
      patchServerStatus(variables.id, data.status ?? ServerStatus.SLEEPING);
      message.success(data.message || "休眠成功");
    },
    onError: (error) => {
      message.error(error.message);
    },
    onSettled: () => {
      setPowerActionId(null);
      queryClient.invalidateQueries({ queryKey: [...SERVER_DATA_QUERY_KEY] });
      queryClient.invalidateQueries({ queryKey: ["workstationData"] });
    },
  });

  const wakeMutation = useMutation({
    mutationFn: wakeServer,
    onSuccess: (data, variables) => {
      patchServerStatus(variables.id, data.status ?? ServerStatus.ONLINE);
      message.success(data.message || "唤醒成功");
      const server = allServers.find((item) => item.id === variables.id);
      if (server && serverHasMasterVipConfig(server)) {
        void waitForVipConvergence(queryClient, variables.id);
      }
    },
    onError: (error) => {
      message.error(error.message);
    },
    onSettled: () => {
      setPowerActionId(null);
      queryClient.invalidateQueries({ queryKey: [...SERVER_DATA_QUERY_KEY] });
      queryClient.invalidateQueries({ queryKey: ["workstationData"] });
    },
  });

  const showSettingsModal = (record: ServerInfo) => {
    setCurrentServer(record);
    const vipConfigs =
      record.vip_configs && record.vip_configs.length > 0
        ? record.vip_configs.map((vip) =>
            normalizeVipConfigForForm(vip, record.name),
          )
        : [];
    settingsForm.setFieldsValue({
      disk_threshold_percent: (record.disk_threshold_percent || 0.8) * 100,
      vip_configs: vipConfigs,
    });
    setIsSettingsModalOpen(true);
  };

  const validateAndSaveSettings = (vipConfigs: VipConfig[]) => {
    if (!currentServer) {
      return false;
    }
    const error = validateVipConfigs(vipConfigs, currentServer, allServers);
    if (error) {
      message.error(error);
      return false;
    }
    return true;
  };

  const handleWake = (server: ServerInfo) => {
    setPowerActionId(server.id);
    wakeMutation.mutate({ id: server.id });
  };

  const handleSettingsOk = () => {
    settingsForm
      .validateFields()
      .then((values) => {
        const vipConfigs: VipConfig[] = (values.vip_configs ?? [])
          .filter((config: VipConfig) => config.role !== VipRole.UNSPECIFIED)
          .map((config: VipConfig) => ({
            ...config,
            router_id: currentServer?.name ?? config.router_id ?? "",
          }));
        if (!validateAndSaveSettings(vipConfigs)) {
          return;
        }
        updateMutation.mutate({
          disk_threshold_percent: values.disk_threshold_percent / 100,
          vip_configs: vipConfigs,
        });
      })
      .catch((info) => {
        console.log("Validate Failed:", info);
      });
  };

  const handleSettingsCancel = () => {
    setIsSettingsModalOpen(false);
  };

  const formatBytes = (bytes?: string) => {
    const value = Number(bytes ?? 0);
    if (!Number.isFinite(value) || value <= 0) return "0 B";

    const k = 1024;
    const sizes = ["B", "KB", "MB", "GB", "TB"];
    const i = Math.min(
      Math.floor(Math.log(value) / Math.log(k)),
      sizes.length - 1,
    );
    return `${parseFloat((value / Math.pow(k, i)).toFixed(2))} ${sizes[i]}`;
  };

  const formatProgressPercent = (usagePercent?: number) => {
    const percent = Number(usagePercent ?? 0) * 100;
    if (!Number.isFinite(percent)) return 0;
    return parseFloat(Math.min(Math.max(percent, 0), 100).toFixed(1));
  };

  const ServerColumns: TableColumnsType<ServerWithWorkstations> = [
    {
      title: "名称",
      key: "name",
      render: (_: unknown, record: ServerWithWorkstations) => (
        <span>
          {record.server.name}
          <Badge
            count={`${record.workstations.length} 个工位`}
            style={{ marginLeft: 8, backgroundColor: "#1677ff" }}
            showZero
          />
        </span>
      ),
    },
    {
      title: "IP",
      key: "ip",
      render: (_: unknown, record: ServerWithWorkstations) =>
        record.server.ip || "-",
    },
    {
      title: "场地名称",
      key: "site_name",
      render: (_: unknown, record: ServerWithWorkstations) =>
        record.server.site_name || "-",
    },
    {
      title: "VIP",
      key: "vip",
      render: (_: unknown, record: ServerWithWorkstations) => (
        <RuntimeVipCards server={record.server} />
      ),
    },
    {
      title: "状态",
      key: "status",
      width: 96,
      render: (_: unknown, record: ServerWithWorkstations) => (
        <span
          style={{
            display: "inline-flex",
            alignItems: "center",
            whiteSpace: "nowrap",
            gap: 8,
          }}
        >
          <Badge
            status={
              record.server.status === ServerStatus.ONLINE
                ? "success"
                : record.server.status === ServerStatus.SLEEPING
                  ? "warning"
                  : "error"
            }
          />
          {ConvertToServerStatus(record.server.status)}
        </span>
      ),
    },
    {
      title: "CPU 使用率",
      key: "cpu",
      render: (_: unknown, record: ServerWithWorkstations) => {
        const server = record.server;
        if (server.status !== ServerStatus.ONLINE) return "-";
        if (server.cpu_usage_percent == null) return "-";
        const percent = formatProgressPercent(server.cpu_usage_percent);
        const status = percent >= 90 ? "exception" : "normal";

        return (
          <div style={{ width: 120 }}>
            <Progress percent={percent} status={status} size="small" />
          </div>
        );
      },
    },
    {
      title: "内存使用率",
      key: "memory",
      render: (_: unknown, record: ServerWithWorkstations) => {
        const server = record.server;
        if (server.status !== ServerStatus.ONLINE) return "-";
        if (
          server.memory_total_bytes == null ||
          server.memory_used_bytes == null
        ) {
          return "-";
        }
        const memoryTotalBytes = Number(server.memory_total_bytes);
        const memoryUsedBytes = Number(server.memory_used_bytes);
        if (memoryTotalBytes <= 0) {
          return "-";
        }
        const percent = formatProgressPercent(
          memoryUsedBytes / memoryTotalBytes,
        );
        const status = percent >= 90 ? "exception" : "normal";

        return (
          <div style={{ width: 150 }}>
            <Progress percent={percent} status={status} size="small" />
            <div style={{ fontSize: "12px", color: "#888" }}>
              {formatBytes(server.memory_used_bytes)} /{" "}
              {formatBytes(server.memory_total_bytes)}
            </div>
          </div>
        );
      },
    },
    {
      title: "磁盘使用率",
      key: "disk",
      render: (_: unknown, record: ServerWithWorkstations) => {
        const server = record.server;
        if (server.status !== ServerStatus.ONLINE) return "-";

        const percent = (server.disk_usage_percent || 0) * 100;
        const threshold = (server.disk_threshold_percent || 0.8) * 100;
        const status = percent >= threshold ? "exception" : "normal";

        return (
          <div style={{ width: 150 }}>
            <Progress
              percent={parseFloat(percent.toFixed(1))}
              status={status}
              size="small"
            />
            <div style={{ fontSize: "12px", color: "#888" }}>
              {formatBytes(server.disk_used_bytes)} /{" "}
              {formatBytes(server.disk_total_bytes)}
            </div>
          </div>
        );
      },
    },
    {
      title: "操作",
      key: "action",
      render: (_: unknown, record: ServerWithWorkstations) => {
        if (!canWrite) {
          return "-";
        }
        const server = record.server;
        const isPowerLoading = powerActionId === server.id;
        const canSleep =
          server.status === ServerStatus.ONLINE && !isPowerLoading;
        const canWake =
          server.status === ServerStatus.SLEEPING && !isPowerLoading;
        return (
          <div style={{ display: "flex", gap: "8px", alignItems: "center" }}>
            <NewWorkstationComponent
              server={server}
              existingWorkstationCount={record.workstations.length}
            />
            <Popconfirm
              title="确认休眠"
              description="将停止所有 necessi 工位容器并关闭 keepalived，VIP 可能漂移到备机。"
              okText="休眠"
              cancelText="取消"
              disabled={!canSleep}
              onConfirm={() => {
                setPowerActionId(server.id);
                return sleepMutation.mutateAsync({ id: server.id });
              }}
            >
              <Button
                size="small"
                disabled={!canSleep}
                loading={isPowerLoading && sleepMutation.isPending}
              >
                休眠
              </Button>
            </Popconfirm>
            <Button
              size="small"
              type="primary"
              disabled={!canWake}
              loading={isPowerLoading && wakeMutation.isPending}
              onClick={() => handleWake(server)}
            >
              唤醒
            </Button>
            <Button
              icon={<SettingOutlined />}
              size="small"
              onClick={() => showSettingsModal(server)}
              disabled={server.status === ServerStatus.OFFLINE}
            />
            <DeleteConfirmComponent
              confirm={() => {
                mutation.mutate({ id: server.id });
              }}
            />
          </div>
        );
      },
    },
    {
      title: "描述",
      key: "description",
      render: (_: unknown, record: ServerWithWorkstations) =>
        record.server.description || "-",
    },
  ];

  return (
    <>
      <Table<ServerWithWorkstations>
        rowKey={(e: ServerWithWorkstations) => e.server.id}
        columns={ServerColumns}
        dataSource={grouped}
        expandable={{
          expandedRowRender: (record) => (
            <WorkstationTable
              workstations={record.workstations}
              selectedIds={selectedWorkstationIds}
              onSelectionChange={onSelectionChange}
              size="small"
              canWrite={canWrite}
              canControlContainers={canControlContainers}
            />
          ),
          rowExpandable: () => true,
        }}
        footer={() =>
          mutation.isError ? (
            <Alert
              message="Error"
              description={mutation.error.message}
              type="error"
              closable
              showIcon
            />
          ) : (
            <></>
          )
        }
      />
      {orphans.length > 0 ? (
        <div style={{ marginTop: 24 }}>
          <Typography.Title level={5}>未关联服务器的工位</Typography.Title>
          <WorkstationTable
            workstations={orphans}
            selectedIds={selectedWorkstationIds}
            onSelectionChange={onSelectionChange}
            size="small"
            showSiteAndVip
            canWrite={canWrite}
            canControlContainers={canControlContainers}
          />
        </div>
      ) : null}
      <ServerSettingsModal
        open={isSettingsModalOpen}
        confirmLoading={updateMutation.isPending}
        currentServer={currentServer}
        form={settingsForm}
        onOk={handleSettingsOk}
        onCancel={handleSettingsCancel}
      />
    </>
  );
};

export default ServerComponent;
