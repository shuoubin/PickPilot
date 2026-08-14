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
  Table,
  message,
} from "antd";
import type { TableColumnsType } from "antd";
import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query";
import { useSyncExternalStore } from "react";
import { createServer, deleteServer, getServers } from "../api/serverAPI";
import { getSites } from "../api/siteAPI";
import { useAuth } from "../context/AuthContext";
import { getLiveState, getVersion, subscribe } from "../mqtt/serverReportStore";
import type { ServerInfo } from "../types/server";
import { ConvertToServerStatus, ServerStatus } from "../types/server";
import { formatBytes, formatProgressPercent } from "../utils/format";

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

  const columns: TableColumnsType<ServerInfo> = [
    { title: "名称", dataIndex: "name", key: "name" },
    { title: "IP", dataIndex: "ip", key: "ip" },
    { title: "场地名称", dataIndex: "site_name", key: "site_name" },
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
            render: (_: unknown, record: ServerInfo) => (
              <Popconfirm
                title="确认删除该服务器？"
                onConfirm={() => deleteMutation.mutate({ id: record.id })}
              >
                <Button size="small" danger loading={deleteMutation.isPending}>
                  删除
                </Button>
              </Popconfirm>
            ),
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
    </>
  );
};

export default ServerManagementComponent;
