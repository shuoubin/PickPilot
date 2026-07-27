"use client";
import React, { useState } from "react";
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
} from "antd";
import type { TableColumnsType } from "antd";
import { SettingOutlined } from "@ant-design/icons";
import type { ServerInfo } from "../types/server";
import { ConvertToServerStatus, ServerStatus } from "../types/server";
import NewServerComponent from "./NewServerComponent";
import DeleteConfirmComponent from "./DeleteConfirmComponent";
import PublishModelComponent from "./PublishModelComponent";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import { deleteServer, updateServer } from "../api/MonitorAPI";
import { useMonitor } from "../context/MonitorContext";

const ServerComponent: React.FC = () => {
  const {
    servers,
    isServerPending: isPending,
    serverError: error,
  } = useMonitor();
  const data = { servers };
  if (isPending) {
    return <Skeleton active />;
  }

  if (error) {
    return (
      <Alert
        message={"获取服务器信息失败: " + error.message}
        type="error"
        showIcon
      />
    );
  }

  return (
    <>
      <PublishModelComponent />
      <ServerLists servers={data.servers} />
      <NewServerComponent></NewServerComponent>
    </>
  );
};

const ServerLists = ({ servers }: { servers: ServerInfo[] }) => {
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

  const ServerColumns: TableColumnsType<ServerInfo> = [
    { title: "名称", dataIndex: "name", key: "name" },
    {
      title: "IP",
      dataIndex: "ip",
      key: "ip",
      render: (ip: string) => ip || "-",
    },
    {
      title: "场地名称",
      dataIndex: "site_name",
      key: "site_name",
      render: (siteName: string) => siteName || "-",
    },
    {
      title: "VIP",
      dataIndex: "vip",
      key: "vip",
      render: (vip: string, record: ServerInfo) =>
        record.status === ServerStatus.ONLINE && vip ? vip : "-",
    },
    {
      title: "状态",
      dataIndex: "status",
      key: "status",
      render: (status: ServerStatus) => (
        <Badge
          status={status == ServerStatus.ONLINE ? "success" : "error"}
          text={ConvertToServerStatus(status)}
        />
      ),
    },
    {
      title: "CPU 使用率",
      key: "cpu",
      render: (_: unknown, record: ServerInfo) => {
        if (record.status !== ServerStatus.ONLINE) return "-";
        if (record.cpu_usage_percent == null) return "-";
        const percent = formatProgressPercent(record.cpu_usage_percent);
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
      render: (_: unknown, record: ServerInfo) => {
        if (record.status !== ServerStatus.ONLINE) return "-";
        if (
          record.memory_total_bytes == null ||
          record.memory_used_bytes == null
        ) {
          return "-";
        }
        const memoryTotalBytes = Number(record.memory_total_bytes);
        const memoryUsedBytes = Number(record.memory_used_bytes);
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
              {formatBytes(record.memory_used_bytes)} /{" "}
              {formatBytes(record.memory_total_bytes)}
            </div>
          </div>
        );
      },
    },
    {
      title: "磁盘使用率",
      key: "disk",
      render: (_: unknown, record: ServerInfo) => {
        if (record.status !== ServerStatus.ONLINE) return "-";

        const percent = (record.disk_usage_percent || 0) * 100;
        const threshold = (record.disk_threshold_percent || 0.8) * 100;
        const status = percent >= threshold ? "exception" : "normal";

        return (
          <div style={{ width: 150 }}>
            <Progress
              percent={parseFloat(percent.toFixed(1))}
              status={status}
              size="small"
            />
            <div style={{ fontSize: "12px", color: "#888" }}>
              {formatBytes(record.disk_used_bytes)} /{" "}
              {formatBytes(record.disk_total_bytes)}
            </div>
          </div>
        );
      },
    },
    {
      title: "操作",
      key: "action",
      render: (value, record) => (
        <div style={{ display: "flex", gap: "8px", alignItems: "center" }}>
          <Button
            icon={<SettingOutlined />}
            size="small"
            onClick={() => showSettingsModal(record)}
            disabled={record.status !== ServerStatus.ONLINE}
          />
          <DeleteConfirmComponent
            confirm={() => {
              mutation.mutate({ id: value.id });
            }}
          ></DeleteConfirmComponent>
        </div>
      ),
    },
    {
      title: "描述",
      dataIndex: "description",
      key: "description",
      render: (description: string | undefined) => description || "-",
    },
  ];

  return (
    <>
      <Table<ServerInfo>
        rowKey={(e: ServerInfo) => e.id}
        columns={ServerColumns}
        dataSource={servers}
        footer={() =>
          mutation.isError ? (
            <Alert
              message="Error"
              description={mutation.error.message}
              type="error"
              closable
              showIcon
            ></Alert>
          ) : (
            <></>
          )
        }
      />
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
