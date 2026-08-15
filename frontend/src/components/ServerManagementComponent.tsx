"use client";
import React, { useState } from "react";
import {
  Alert,
  Badge,
  Button,
  Drawer,
  Form,
  Input,
  Popconfirm,
  Progress,
  Select,
  Space,
  Table,
  message,
} from "antd";
import type { TableColumnsType } from "antd";
import { SettingOutlined } from "@ant-design/icons";
import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query";
import { useSyncExternalStore } from "react";
import {
  createServer,
  deleteServer,
  getServers,
  sleepServer,
  updateServerSettings,
  wakeServer,
} from "../api/serverApi";
import { getSites } from "../api/siteApi";
import { useAuth } from "../context/AuthContext";
import { getLiveState, getVersion, subscribe } from "../mqtt/serverReportStore";
import type { ServerInfo, VipConfig } from "../types/server";
import { ConvertToServerStatus, ServerStatus, VipRole } from "../types/server";
import { formatBytes, formatProgressPercent } from "../utils/format";
import { normalizeVipConfigForForm } from "../utils/serverVip";
import {
  defaultVipConfigFormValues,
  validateVipConfigs,
} from "../utils/vipValidation";
import RuntimeVipCards from "./RuntimeVipCards";
import ServerSettingsModal from "./ServerSettingsModal";
import ServerVersionsModal from "./ServerVersionsModal";

const validateIpv4 = (_rule: unknown, value: string): Promise<void> => {
  const ipv4Pattern =
    /^((25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\.){3}(25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)$/;
  if (!value || ipv4Pattern.test(value)) {
    return Promise.resolve();
  }
  return Promise.reject(new Error("请输入有效的IPv4地址"));
};

// 进度条一行、字节数单独一行，避免文字挤占进度条宽度
const UsageProgress: React.FC<{ used?: number; total?: number }> = ({
  used,
  total,
}) => {
  if (total == null) {
    return "-";
  }
  const percent = formatProgressPercent((used ?? 0) / total);
  return (
    <div style={{ width: 120 }}>
      <Progress
        percent={percent}
        status={percent >= 90 ? "exception" : "normal"}
        size="small"
      />
      <div style={{ fontSize: 12, color: "rgba(0, 0, 0, 0.45)" }}>
        {formatBytes(used)} / {formatBytes(total)}
      </div>
    </div>
  );
};

const ServerManagementComponent: React.FC = () => {
  const { isAdmin } = useAuth();
  const queryClient = useQueryClient();
  const [drawerOpen, setDrawerOpen] = useState(false);
  const [form] = Form.useForm();
  const [versionsServer, setVersionsServer] = useState<ServerInfo | null>(null);
  const [settingsServer, setSettingsServer] = useState<ServerInfo | null>(null);
  const [settingsForm] = Form.useForm();

  // 订阅 store 版本号：MQTT 上报变化时触发重渲染
  useSyncExternalStore(subscribe, getVersion);

  const { data, isPending, error } = useQuery({
    queryKey: ["servers"],
    queryFn: getServers,
  });

  const { data: siteData } = useQuery({
    queryKey: ["sites"],
    queryFn: getSites,
  });

  const createMutation = useMutation({
    mutationFn: createServer,
    onSuccess: () => {
      message.success("服务器创建成功");
      setDrawerOpen(false);
      form.resetFields();
      void queryClient.invalidateQueries({ queryKey: ["servers"] });
    },
    onError: (err: Error) => message.error(err.message),
  });

  const deleteMutation = useMutation({
    mutationFn: deleteServer,
    onSuccess: () => {
      message.success("服务器已删除");
      void queryClient.invalidateQueries({ queryKey: ["servers"] });
    },
    onError: (err: Error) => message.error(err.message),
  });

  const sleepMutation = useMutation({
    mutationFn: sleepServer,
    onSuccess: (response) => {
      message.success(response.message || "休眠成功");
    },
    onError: (err: Error) => message.error(err.message),
  });

  const wakeMutation = useMutation({
    mutationFn: wakeServer,
    onSuccess: (response) => {
      message.success(response.message || "唤醒成功");
    },
    onError: (err: Error) => message.error(err.message),
  });

  const settingsMutation = useMutation({
    mutationFn: updateServerSettings,
    onSuccess: (response) => {
      message.success(response.message || "设置已保存并应用");
      setSettingsServer(null);
      void queryClient.invalidateQueries({ queryKey: ["servers"] });
    },
    onError: (err: Error) => message.error(err.message),
  });

  const openSettings = (record: ServerInfo) => {
    const configs =
      record.vip_configs && record.vip_configs.length > 0
        ? record.vip_configs.map((config) =>
            normalizeVipConfigForForm(config, record.name),
          )
        : [defaultVipConfigFormValues(record)];
    settingsForm.setFieldsValue({ vip_configs: configs });
    setSettingsServer(record);
  };

  const handleSettingsOk = async () => {
    if (!settingsServer) {
      return;
    }
    const values = (await settingsForm.validateFields()) as {
      vip_configs: VipConfig[];
    };
    const filtered = values.vip_configs
      .filter((config) => config.role !== VipRole.UNSPECIFIED)
      .map((config) => ({ ...config, router_id: settingsServer.name }));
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

  // VIP 展示助手需要 status/vips，从 live store 合并
  const settingsView: ServerInfo | null = settingsServer
    ? (() => {
        const live = getLiveState(settingsServer.id);
        return { ...settingsServer, status: live?.status, vips: live?.vips };
      })()
    : null;

  const columns: TableColumnsType<ServerInfo> = [
    { title: "名称", dataIndex: "name", key: "name" },
    { title: "IP", dataIndex: "ip", key: "ip" },
    { title: "场地名称", dataIndex: "site_name", key: "site_name" },
    {
      title: "VIP",
      key: "vip",
      render: (_: unknown, record) => {
        const live = getLiveState(record.id);
        return (
          <RuntimeVipCards
            server={{ ...record, status: live?.status, vips: live?.vips }}
          />
        );
      },
    },
    {
      title: "状态",
      key: "status",
      render: (_: unknown, record) => {
        const live = getLiveState(record.id);
        const status = live?.status ?? ServerStatus.OFFLINE;
        const badgeStatus =
          status === ServerStatus.ONLINE
            ? "success"
            : status === ServerStatus.SLEEPING
              ? "warning"
              : "error";
        return (
          <Badge status={badgeStatus} text={ConvertToServerStatus(status)} />
        );
      },
    },
    {
      title: "Agent版本",
      key: "agent_version",
      render: (_: unknown, record) =>
        getLiveState(record.id)?.agentVersion || "-",
    },
    {
      title: "CPU使用率",
      key: "cpu",
      render: (_: unknown, record) => {
        const usage = getLiveState(record.id)?.cpuUsage;
        if (usage == null) {
          return "-";
        }
        const percent = formatProgressPercent(usage);
        return (
          <div style={{ width: 120 }}>
            <Progress
              percent={percent}
              status={percent >= 90 ? "exception" : "normal"}
              size="small"
            />
          </div>
        );
      },
    },
    {
      title: "内存使用率",
      key: "memory",
      render: (_: unknown, record) => {
        const live = getLiveState(record.id);
        return (
          <UsageProgress
            used={live?.memoryUsedBytes}
            total={live?.memoryTotalBytes}
          />
        );
      },
    },
    {
      title: "磁盘使用率",
      key: "disk",
      render: (_: unknown, record) => {
        const live = getLiveState(record.id);
        return (
          <UsageProgress
            used={live?.diskUsedBytes}
            total={live?.diskTotalBytes}
          />
        );
      },
    },
    ...(isAdmin
      ? [
          {
            title: "操作",
            key: "action",
            render: (_: unknown, record: ServerInfo) => {
              const status =
                getLiveState(record.id)?.status ?? ServerStatus.OFFLINE;
              const sleepDisabled =
                status !== ServerStatus.ONLINE || sleepMutation.isPending;
              const wakeDisabled =
                status !== ServerStatus.SLEEPING || wakeMutation.isPending;
              return (
                <Space wrap>
                  <Button
                    size="small"
                    onClick={() => setVersionsServer(record)}
                  >
                    版本
                  </Button>
                  <Button
                    size="small"
                    icon={<SettingOutlined />}
                    disabled={status === ServerStatus.OFFLINE}
                    onClick={() => openSettings(record)}
                  >
                    设置
                  </Button>
                  <Popconfirm
                    title="确认休眠"
                    description="将停止所有necessi工位容器并关闭keepalived，VIP可能漂移到备机。"
                    okText="休眠"
                    onConfirm={() => sleepMutation.mutate({ id: record.id })}
                    disabled={sleepDisabled}
                  >
                    <Button
                      size="small"
                      disabled={sleepDisabled}
                      loading={sleepMutation.isPending}
                    >
                      休眠
                    </Button>
                  </Popconfirm>
                  <Button
                    size="small"
                    disabled={wakeDisabled}
                    loading={wakeMutation.isPending}
                    onClick={() => wakeMutation.mutate({ id: record.id })}
                  >
                    唤醒
                  </Button>
                  <Popconfirm
                    title="确认删除该服务器？"
                    onConfirm={() => deleteMutation.mutate({ id: record.id })}
                  >
                    <Button
                      size="small"
                      danger
                      loading={deleteMutation.isPending}
                    >
                      删除
                    </Button>
                  </Popconfirm>
                </Space>
              );
            },
          },
        ]
      : []),
  ];

  if (error) {
    return (
      <Alert
        type="error"
        showIcon
        message={"加载服务器列表失败: " + error.message}
      />
    );
  }

  return (
    <>
      {isAdmin ? (
        <div style={{ marginBottom: 16 }}>
          <Button type="primary" onClick={() => setDrawerOpen(true)}>
            添加服务器
          </Button>
        </div>
      ) : null}
      <Table<ServerInfo>
        rowKey="id"
        loading={isPending}
        columns={columns}
        dataSource={data?.servers ?? []}
        pagination={false}
      />

      <Drawer
        title="添加服务器"
        width={420}
        open={drawerOpen}
        onClose={() => setDrawerOpen(false)}
        destroyOnClose
      >
        <Form
          form={form}
          layout="vertical"
          onFinish={(values) => {
            createMutation.mutate({
              name: values.name,
              ip: values.ip,
              site_id: values.site_id,
              description: values.description ?? "",
            });
          }}
        >
          <Form.Item
            label="名称"
            name="name"
            rules={[{ required: true, message: "请输入服务器名称" }]}
          >
            <Input />
          </Form.Item>
          <Form.Item
            label="IP"
            name="ip"
            rules={[
              { required: true, message: "请输入IP地址" },
              { validator: validateIpv4 },
            ]}
          >
            <Input />
          </Form.Item>
          <Form.Item
            label="场地"
            name="site_id"
            rules={[{ required: true, message: "请选择场地" }]}
          >
            <Select
              showSearch
              optionFilterProp="label"
              options={(siteData?.sites ?? []).map((site) => ({
                value: site.id,
                label: `${site.site_name} (${site.region || site.country || site.customer_id})`,
              }))}
            />
          </Form.Item>
          <Form.Item label="描述" name="description">
            <Input.TextArea rows={2} />
          </Form.Item>
          <Button
            type="primary"
            htmlType="submit"
            loading={createMutation.isPending}
          >
            提交
          </Button>
        </Form>
      </Drawer>

      <ServerVersionsModal
        serverId={versionsServer?.id ?? null}
        serverName={versionsServer?.name ?? ""}
        open={versionsServer != null}
        onClose={() => setVersionsServer(null)}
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

export default ServerManagementComponent;
