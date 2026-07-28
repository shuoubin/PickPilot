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
  Modal,
  Form,
  InputNumber,
  Typography,
} from "antd";
import type { TableColumnsType } from "antd";
import { SettingOutlined } from "@ant-design/icons";
import type { ServerInfo } from "../types/server";
import { ConvertToServerStatus, ServerStatus } from "../types/server";
import type { WorkstationDisplayInfo } from "../types/workstation";
import NewServerComponent from "./NewServerComponent";
import NewWorkstationComponent from "./NewWorkstationComponent";
import DeleteConfirmComponent from "./DeleteConfirmComponent";
import PublishModelComponent from "./PublishModelComponent";
import WorkstationTable from "./WorkstationTable";
import { ProductionExportSection } from "./production-query";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import { deleteServer, updateServer } from "../api/MonitorAPI";
import { useMonitor } from "../context/MonitorContext";
import { ContainerStatus, hasContainer } from "../types/container";
import {
  groupWorkstationsByServer,
  type ServerWithWorkstations,
} from "../utils/groupWorkstationsByServer";

const ServerComponent: React.FC = () => {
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
      <PublishModelComponent />
      <ProductionExportSection
        workstations={workstations}
        selectedWorkstationIds={selectedWorkstationIds}
      />
      <ServerLists
        grouped={grouped}
        orphans={orphans}
        selectedWorkstationIds={selectedWorkstationIds}
        onSelectionChange={setSelectedWorkstationIds}
      />
      <div style={{ display: "flex", gap: 8, marginTop: 16 }}>
        <NewServerComponent />
      </div>
    </>
  );
};

const ServerLists = ({
  grouped,
  orphans,
  selectedWorkstationIds,
  onSelectionChange,
}: {
  grouped: ServerWithWorkstations[];
  orphans: WorkstationDisplayInfo[];
  selectedWorkstationIds: string[];
  onSelectionChange: (ids: string[]) => void;
}) => {
  const queryClient = useQueryClient();
  const [isSettingsModalOpen, setIsSettingsModalOpen] = useState(false);
  const [currentServer, setCurrentServer] = useState<ServerInfo | null>(null);
  const [settingsForm] = Form.useForm();

  const mutation = useMutation({
    mutationFn: deleteServer,
    onSuccess: () => {
      message.success("删除服务器成功");
    },
    onError: (error) => {
      message.error("删除服务器失败: " + error.message);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["serverData"] }),
  });

  const updateMutation = useMutation({
    mutationFn: updateServer,
    onSuccess: () => {
      message.success("设置更新成功（重启后失效）");
      setIsSettingsModalOpen(false);
      settingsForm.resetFields();
    },
    onError: (error) => {
      message.error("设置更新失败: " + error.message);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["serverData"] }),
  });

  const showSettingsModal = (record: ServerInfo) => {
    setCurrentServer(record);
    settingsForm.setFieldsValue({
      disk_threshold_percent: (record.disk_threshold_percent || 0.8) * 100,
    });
    setIsSettingsModalOpen(true);
  };

  const handleSettingsOk = () => {
    settingsForm
      .validateFields()
      .then((values) => {
        if (currentServer) {
          updateMutation.mutate({
            id: currentServer.id,
            disk_threshold_percent: values.disk_threshold_percent / 100,
          });
        }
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
      render: (_: unknown, record: ServerWithWorkstations) => {
        const { server } = record;
        return server.status === ServerStatus.ONLINE && server.vip
          ? server.vip
          : "-";
      },
    },
    {
      title: "状态",
      key: "status",
      render: (_: unknown, record: ServerWithWorkstations) => (
        <Badge
          status={
            record.server.status == ServerStatus.ONLINE ? "success" : "error"
          }
          text={ConvertToServerStatus(record.server.status)}
        />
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
      render: (_: unknown, record: ServerWithWorkstations) => (
        <div style={{ display: "flex", gap: "8px", alignItems: "center" }}>
          <NewWorkstationComponent
            server={record.server}
            existingWorkstationCount={record.workstations.length}
          />
          <Button
            icon={<SettingOutlined />}
            size="small"
            onClick={() => showSettingsModal(record.server)}
            disabled={record.server.status !== ServerStatus.ONLINE}
          />
          <DeleteConfirmComponent
            confirm={() => {
              mutation.mutate({ id: record.server.id });
            }}
          />
        </div>
      ),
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
          />
        </div>
      ) : null}
      <Modal
        title="设置报警阈值"
        open={isSettingsModalOpen}
        onOk={handleSettingsOk}
        onCancel={handleSettingsCancel}
      >
        <Form form={settingsForm} layout="vertical">
          <Form.Item
            name="disk_threshold_percent"
            label="磁盘使用率报警阈值 (%)"
            extra="设置仅在当前运行期间有效，重启服务后将重置。"
            rules={[{ required: true, message: "请输入阈值!" }]}
          >
            <InputNumber min={1} max={100} style={{ width: "100%" }} />
          </Form.Item>
        </Form>
      </Modal>
    </>
  );
};

export default ServerComponent;
