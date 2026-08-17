import React, { useMemo, useState } from "react";
import {
  Badge,
  Button,
  Drawer,
  Form,
  Input,
  Popconfirm,
  Progress,
  Space,
  Table,
  Typography,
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
import { queryKeys } from "../api/queryKeys";
import { getWorkstations } from "../api/workstationApi";
import { useAuth } from "../context/AuthContext";
import {
  getLiveState,
  getVersion,
  mergeLiveServer,
  subscribe,
} from "../mqtt/serverReportStore";
import type { ServerInfo, VipConfig } from "../types/server";
import { ConvertToServerStatus, ServerStatus } from "../types/server";
import { formatProgressPercent } from "../utils/format";
import { normalizeVipConfigForForm } from "../utils/serverVip";
import {
  defaultVipConfigFormValues,
  validateVipConfigs,
} from "../utils/vipValidation";
import ListErrorAlert from "../components/ListErrorAlert";
import NewWorkstationComponent from "../components/NewWorkstationComponent";
import RuntimeVipCards from "../components/RuntimeVipCards";
import ServerSettingsModal from "../components/ServerSettingsModal";
import ServerVersionsModal from "../components/ServerVersionsModal";
import SiteSelect from "../components/SiteSelect";
import UsageProgress from "../components/UsageProgress";
import WorkstationTable from "../components/WorkstationTable";
import { groupWorkstationsByServer } from "../utils/groupWorkstationsByServer";
import type { ServerWithWorkstations } from "../utils/groupWorkstationsByServer";

const validateIpv4 = (_rule: unknown, value: string): Promise<void> => {
  const ipv4Pattern =
    /^((25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\.){3}(25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)$/;
  if (!value || ipv4Pattern.test(value)) {
    return Promise.resolve();
  }
  return Promise.reject(new Error("请输入有效的IPv4地址"));
};

const ServerManagementPage: React.FC = () => {
  const { isAdmin } = useAuth();
  const queryClient = useQueryClient();
  const [drawerOpen, setDrawerOpen] = useState(false);
  const [form] = Form.useForm();
  const [versionsServer, setVersionsServer] = useState<ServerInfo | null>(null);
  const [settingsServer, setSettingsServer] = useState<ServerInfo | null>(null);
  const [settingsForm] = Form.useForm();

  // 订阅 store 版本号：MQTT 上报变化时触发重渲染，同时作为分组
  // memo 的依赖（分组读取 live 状态，须随 MQTT 上报刷新）
  const liveVersion = useSyncExternalStore(subscribe, getVersion);

  const { data, isPending, error } = useQuery({
    queryKey: queryKeys.servers,
    queryFn: getServers,
  });

  const workstationsQuery = useQuery({
    queryKey: queryKeys.workstations,
    queryFn: getWorkstations,
  });

  // 工位按服务器持有的运行时 VIP 分组（需在线且持有配置内的 .10/.11 VIP），
  // 未匹配任何服务器的进入孤儿区
  const { grouped, orphans } = useMemo(() => {
    const liveServers = (data?.servers ?? []).map(mergeLiveServer);
    return groupWorkstationsByServer(
      liveServers,
      workstationsQuery.data?.workstations ?? [],
    );
  }, [data, workstationsQuery.data, liveVersion]);

  const createMutation = useMutation({
    mutationFn: createServer,
    onSuccess: () => {
      message.success("服务器创建成功");
      setDrawerOpen(false);
      form.resetFields();
      void queryClient.invalidateQueries({ queryKey: queryKeys.servers });
    },
    onError: (err: Error) => message.error(err.message),
  });

  const deleteMutation = useMutation({
    mutationFn: deleteServer,
    onSuccess: () => {
      message.success("服务器已删除");
      void queryClient.invalidateQueries({ queryKey: queryKeys.servers });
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
      void queryClient.invalidateQueries({ queryKey: queryKeys.servers });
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

  // VIP 展示助手需要 status/vips，从 live store 合并
  const settingsView: ServerInfo | null = settingsServer
    ? mergeLiveServer(settingsServer)
    : null;

  const columns: TableColumnsType<ServerWithWorkstations> = [
    {
      title: "名称",
      key: "name",
      render: (_: unknown, record) => (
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
    { title: "IP", dataIndex: ["server", "ip"], key: "ip" },
    {
      title: "场地名称",
      dataIndex: ["server", "site_name"],
      key: "site_name",
    },
    {
      title: "VIP",
      key: "vip",
      render: (_: unknown, record) => (
        <RuntimeVipCards server={record.server} />
      ),
    },
    {
      title: "状态",
      key: "status",
      render: (_: unknown, record) => {
        const live = getLiveState(record.server.id);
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
        getLiveState(record.server.id)?.agentVersion || "-",
    },
    {
      title: "CPU使用率",
      key: "cpu",
      render: (_: unknown, record) => {
        const usage = getLiveState(record.server.id)?.cpuUsage;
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
        const live = getLiveState(record.server.id);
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
        const live = getLiveState(record.server.id);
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
            render: (_: unknown, record: ServerWithWorkstations) => {
              const status =
                getLiveState(record.server.id)?.status ?? ServerStatus.OFFLINE;
              const sleepDisabled =
                status !== ServerStatus.ONLINE || sleepMutation.isPending;
              const wakeDisabled =
                status !== ServerStatus.SLEEPING || wakeMutation.isPending;
              return (
                <Space wrap>
                  <NewWorkstationComponent server={record.server} />
                  <Button
                    size="small"
                    onClick={() => setVersionsServer(record.server)}
                  >
                    版本
                  </Button>
                  <Button
                    size="small"
                    icon={<SettingOutlined />}
                    disabled={status === ServerStatus.OFFLINE}
                    onClick={() => openSettings(record.server)}
                  >
                    设置
                  </Button>
                  <Popconfirm
                    title="确认休眠"
                    description="将停止所有necessi工位容器并关闭keepalived，VIP可能漂移到备机。"
                    okText="休眠"
                    onConfirm={() =>
                      sleepMutation.mutate({ id: record.server.id })
                    }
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
                    onClick={() =>
                      wakeMutation.mutate({ id: record.server.id })
                    }
                  >
                    唤醒
                  </Button>
                  <Popconfirm
                    title="确认删除该服务器？"
                    onConfirm={() =>
                      deleteMutation.mutate({ id: record.server.id })
                    }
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
      {isAdmin ? (
        <div style={{ marginBottom: 16 }}>
          <Button type="primary" onClick={() => setDrawerOpen(true)}>
            添加服务器
          </Button>
        </div>
      ) : null}
      <Table<ServerWithWorkstations>
        rowKey={(record) => record.server.id}
        loading={isPending}
        columns={columns}
        dataSource={grouped}
        pagination={false}
        expandable={{
          expandedRowRender: (record) => (
            <WorkstationTable
              workstations={record.workstations}
              size="small"
              canWrite={isAdmin}
            />
          ),
        }}
      />

      {orphans.length > 0 ? (
        <div style={{ marginTop: 24 }}>
          <Typography.Title level={5}>未关联服务器的工位</Typography.Title>
          <WorkstationTable
            workstations={orphans}
            size="small"
            showSiteAndVip
            canWrite={isAdmin}
          />
        </div>
      ) : null}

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
            <SiteSelect withRegionDetail />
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

export default ServerManagementPage;
