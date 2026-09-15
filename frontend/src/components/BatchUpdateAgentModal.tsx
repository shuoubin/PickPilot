import React, { useEffect, useMemo, useRef, useState } from "react";
import { useQueries, useQuery } from "@tanstack/react-query";
import {
  Alert,
  Divider,
  Form,
  Input,
  Modal,
  Select,
  Tabs,
  Typography,
} from "antd";
import { submitBatchAgentUpdate } from "../api/batchApi";
import { queryKeys } from "../api/queryKeys";
import { getAgentCurrentConfig, getAgentVersions } from "../api/serverApi";
import { useApiMutation } from "../hooks/useApiMutation";
import type { LiveServer } from "../types/server";
import { compareDotVersions } from "../utils/compareDotVersions";
import {
  encodeVersionOption,
  parseVersionOption,
} from "../utils/versionOption";

interface BatchUpdateAgentModalProps {
  open: boolean;
  onClose: () => void;
  /** 选中的服务器（版本列表取首台的合并列表） */
  servers: LiveServer[];
  /** 提交成功：清空选择并打开任务面板 */
  onSubmitted: () => void;
}

// 多行文本按行拆分为列表（去空白行）
function splitLines(text: string | undefined): string[] {
  return (text ?? "")
    .split("\n")
    .map((line) => line.trim())
    .filter((line) => line !== "");
}

// 表单字段按服务器分路径：[serverId, "env"|"entrypoint"|"volumes"]，
// 提交时逐服务器收集各自配置
type AgentConfigFormValues = Record<
  string,
  { env?: string; entrypoint?: string; volumes?: string }
>;

// 「批量更新 Agent」弹窗：版本全局统一，每台选中服务器一个页签，
// 各自编辑 env/entrypoint/volumes（打开时预填该 agent 的当前配置，
// 清空某框 = 该服务器继承旧配置）。提交后 backend 逐服务器经 MQTT
// update_agent 下发，agent 拉新镜像自替换，期间短暂离线约 10 秒
const BatchUpdateAgentModal: React.FC<BatchUpdateAgentModalProps> = ({
  open,
  onClose,
  servers,
  onSubmitted,
}) => {
  const [form] = Form.useForm<AgentConfigFormValues>();
  const [versionOption, setVersionOption] = useState<string>("");
  const firstServerId = servers[0]?.id ?? null;
  // 已预填当前配置的服务器（每个 server 只预填一次，避免轮询/重渲染
  // 覆盖用户正在编辑的内容）
  const prefilledRef = useRef<Set<string>>(new Set());

  const versionListQuery = useQuery({
    queryKey: queryKeys.agentVersions(firstServerId),
    queryFn: () => getAgentVersions(firstServerId ?? ""),
    enabled: open && firstServerId != null,
  });

  // 每台服务器的当前启动配置（预填用；agent 离线时失败，该页签留空
  // = 继承旧配置）
  const currentConfigQueries = useQueries({
    queries: servers.map((server) => ({
      queryKey: queryKeys.agentCurrentConfig(server.id),
      queryFn: () => getAgentCurrentConfig({ id: server.id }),
      enabled: open,
      refetchOnWindowFocus: false,
    })),
  });

  useEffect(() => {
    if (!open) {
      setVersionOption("");
      form.resetFields();
      prefilledRef.current.clear();
      return;
    }
    // 每台服务器预填一次当前配置
    servers.forEach((server, index) => {
      if (prefilledRef.current.has(server.id)) {
        return;
      }
      const data = currentConfigQueries[index]?.data;
      if (!data) {
        return;
      }
      form.setFields([
        { name: [server.id, "env"], value: (data.env ?? []).join("\n") },
        {
          name: [server.id, "entrypoint"],
          value: (data.entrypoint ?? []).join("\n"),
        },
        {
          name: [server.id, "volumes"],
          value: (data.volumes ?? []).join("\n"),
        },
      ]);
      prefilledRef.current.add(server.id);
    });
  }, [open, servers, currentConfigQueries, form]);

  const versionOptions = useMemo(() => {
    const byNewest = (a: { version: string }, b: { version: string }) =>
      compareDotVersions(b.version, a.version);
    const versions = versionListQuery.data?.versions ?? [];
    const local = versions
      .filter((item) => item.is_local)
      .sort(byNewest)
      .map((item) => ({
        label: item.version,
        value: encodeVersionOption(true, item.version),
      }));
    const remote = versions
      .filter((item) => !item.is_local)
      .sort(byNewest)
      .map((item) => ({
        label: item.version,
        value: encodeVersionOption(false, item.version),
      }));
    const groups: {
      label: string;
      options: { label: string; value: string }[];
    }[] = [];
    if (local.length > 0) {
      groups.push({ label: "本地镜像", options: local });
    }
    if (remote.length > 0) {
      groups.push({ label: "远程镜像", options: remote });
    }
    return groups;
  }, [versionListQuery.data]);

  const submitMutation = useApiMutation({
    mutationFn: submitBatchAgentUpdate,
    successMessage: (response) => response.message || "批量任务已提交",
    errorPrefix: "提交批量任务失败",
    onSuccess: () => {
      setVersionOption("");
      form.resetFields();
      prefilledRef.current.clear();
      onClose();
      onSubmitted();
    },
  });

  const handleOk = async () => {
    const parsed = parseVersionOption(versionOption);
    if (!parsed) {
      return;
    }
    const values = (await form.validateFields()) ?? {};
    submitMutation.mutate({
      version: parsed.version,
      use_local_image: parsed.isLocal,
      items: servers.map((server) => {
        const config = values[server.id] ?? {};
        return {
          server_id: server.id,
          env: splitLines(config.env),
          entrypoint: splitLines(config.entrypoint),
          volumes: splitLines(config.volumes),
        };
      }),
    });
  };

  const tabItems = servers.map((server, index) => {
    const configError = currentConfigQueries[index]?.error;
    return {
      key: server.id,
      label: server.name,
      children: (
        <>
          <Typography.Text type="secondary">
            当前版本：{server.agentVersion ?? "-"}；配置预填该 agent 的实际值
            (agent 在线时)，清空某框则继承旧配置
          </Typography.Text>
          {configError ? (
            <Alert
              type="warning"
              showIcon
              style={{ marginTop: 12 }}
              message={`获取当前配置失败：${configError.message}（留空 = 继承旧配置）`}
            />
          ) : null}
          <Divider style={{ margin: "12px 0" }} />
          <Form.Item
            name={[server.id, "env"]}
            label="env"
            style={{ marginBottom: 12 }}
          >
            <Input.TextArea
              rows={3}
              placeholder="KEY=VALUE(每行一项，留空 = 该服务器继承旧配置)"
            />
          </Form.Item>
          <Form.Item
            name={[server.id, "entrypoint"]}
            label="entrypoint(完整启动命令)"
            style={{ marginBottom: 12 }}
          >
            <Input.TextArea
              rows={4}
              placeholder="启动命令参数(每行一项，留空 = 该服务器继承旧配置)"
            />
          </Form.Item>
          <Form.Item
            name={[server.id, "volumes"]}
            label="volumes"
            style={{ marginBottom: 0 }}
          >
            <Input.TextArea
              rows={3}
              placeholder="宿主机路径:容器路径(每行一项，留空 = 该服务器继承旧配置)"
            />
          </Form.Item>
        </>
      ),
    };
  });

  return (
    <Modal
      title={`批量更新 Agent（${servers.length} 台服务器）`}
      open={open}
      onOk={() => void handleOk()}
      onCancel={onClose}
      okText="更新"
      cancelText="取消"
      confirmLoading={submitMutation.isPending}
      okButtonProps={{ disabled: !versionOption || versionListQuery.isPending }}
      width={760}
    >
      <Alert
        type="warning"
        showIcon
        style={{ marginBottom: 16 }}
        message="更新期间各 agent 会短暂离线约 10 秒，工位与 VIP 不受影响"
      />
      {versionListQuery.isError ? (
        <Alert
          type="error"
          showIcon
          style={{ marginBottom: 16 }}
          message={versionListQuery.error.message}
        />
      ) : null}
      {versionListQuery.data?.message ? (
        <Alert
          type="warning"
          showIcon
          style={{ marginBottom: 16 }}
          message={versionListQuery.data.message}
        />
      ) : null}
      <Select
        style={{ width: "100%", marginBottom: 8 }}
        placeholder="选择目标版本（应用到全部选中服务器）"
        value={versionOption || undefined}
        onChange={(value) => setVersionOption(value)}
        loading={versionListQuery.isPending}
        options={versionOptions}
        notFoundContent={
          versionListQuery.isPending ? "加载中..." : "暂无可用版本"
        }
      />
      <Form form={form} layout="vertical">
        <Tabs size="small" items={tabItems} tabBarStyle={{ marginBottom: 0 }} />
      </Form>
    </Modal>
  );
};

export default BatchUpdateAgentModal;
