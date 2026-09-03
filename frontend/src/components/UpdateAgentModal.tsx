import React, { useEffect, useMemo, useState } from "react";
import { Alert, Divider, Form, Input, Modal, Select, Typography } from "antd";
import { useQuery } from "@tanstack/react-query";
import { queryKeys } from "../api/queryKeys";
import {
  getAgentCurrentConfig,
  getAgentVersions,
  updateAgent,
} from "../api/serverApi";
import { useApiMutation } from "../hooks/useApiMutation";
import type { LiveServer } from "../types/server";
import { compareDotVersions } from "../utils/compareDotVersions";

interface UpdateAgentModalProps {
  server: LiveServer | null;
  open: boolean;
  onClose: () => void;
}

interface UpdateAgentFormValues {
  env?: string;
  entrypoint?: string;
  volumes?: string;
}

// 多行文本按行拆分为列表（去空白行）
function splitLines(text: string | undefined): string[] {
  return (text ?? "")
    .split("\n")
    .map((line) => line.trim())
    .filter((line) => line !== "");
}

// 版本选项编码来源："l/<版本>" 本地镜像、"r/<版本>" 远程镜像
const encodeVersionOption = (isLocal: boolean, version: string): string =>
  `${isLocal ? "l" : "r"}/${version}`;

function parseVersionOption(
  value: string,
): { isLocal: boolean; version: string } | null {
  if (
    value.length < 3 ||
    (value[0] !== "l" && value[0] !== "r") ||
    value[1] !== "/"
  ) {
    return null;
  }
  return { isLocal: value[0] === "l", version: value.slice(2) };
}

// 「更新 Agent」弹窗：选择远程版本 + 新容器配置编辑（env/entrypoint/
// volumes 三个多行大框，每行一项，默认预填旧容器实际配置，可自由增删；
// 清空某框 = 继承旧配置）。提交后 backend 经 MQTT update_agent 下发，
// agent 拉新镜像自替换，期间短暂离线约 10 秒，工位与 VIP 不受影响。
const UpdateAgentModal: React.FC<UpdateAgentModalProps> = ({
  server,
  open,
  onClose,
}) => {
  const serverId = server?.id ?? null;
  const [form] = Form.useForm();
  const [versionOption, setVersionOption] = useState<string>("");

  const versionListQuery = useQuery({
    queryKey: queryKeys.agentVersions(serverId),
    queryFn: () => getAgentVersions(serverId ?? ""),
    enabled: open && serverId != null,
  });

  // 当前旧容器的启动配置（预填用）；agent 离线时失败，表单留空沿用旧配置
  const currentConfigQuery = useQuery({
    queryKey: queryKeys.agentCurrentConfig(serverId),
    queryFn: () => getAgentCurrentConfig({ id: serverId ?? "" }),
    enabled: open && serverId != null,
  });

  // 拿到当前配置后预填三个大框（每行一项）
  useEffect(() => {
    if (!open || !currentConfigQuery.data) {
      return;
    }
    form.setFieldsValue({
      env: (currentConfigQuery.data.env ?? []).join("\n"),
      entrypoint: (currentConfigQuery.data.entrypoint ?? []).join("\n"),
      volumes: (currentConfigQuery.data.volumes ?? []).join("\n"),
    });
  }, [open, currentConfigQuery.data, form]);

  // 版本分组：本地镜像（预置/离线）与远程 tag，各自按版本号倒序；
  // 选项值编码来源（l/<v> / r/<v>），提交时据此区分镜像获取方式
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

  const updateMutation = useApiMutation({
    mutationFn: updateAgent,
    successMessage: (response) => response.message || "Agent更新已下发",
    invalidateKeys: [queryKeys.agentUpdateVersionData],
    onSuccess: () => {
      setVersionOption("");
      form.resetFields();
      onClose();
    },
  });

  const handleOk = async () => {
    if (!serverId) {
      return;
    }
    const parsed = parseVersionOption(versionOption);
    if (!parsed) {
      return;
    }
    const values = (await form.validateFields()) as UpdateAgentFormValues;
    updateMutation.mutate({
      id: serverId,
      version: parsed.version,
      env: splitLines(values.env),
      entrypoint: splitLines(values.entrypoint),
      volumes: splitLines(values.volumes),
      use_local_image: parsed.isLocal,
    });
  };

  return (
    <Modal
      title={`更新 Agent - ${server?.name ?? ""}`}
      open={open}
      onOk={() => void handleOk()}
      onCancel={onClose}
      okText="更新"
      cancelText="取消"
      confirmLoading={updateMutation.isPending}
      okButtonProps={{ disabled: !versionOption || versionListQuery.isPending }}
      width={680}
    >
      <Alert
        type="warning"
        showIcon
        style={{ marginBottom: 16 }}
        message="更新期间 agent 会短暂离线约 10 秒，工位与 VIP 不受影响"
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
        placeholder="选择目标版本"
        value={versionOption || undefined}
        onChange={(value) => setVersionOption(value)}
        loading={versionListQuery.isPending}
        options={versionOptions}
        notFoundContent={
          versionListQuery.isPending ? "加载中..." : "暂无可用版本"
        }
      />
      <Typography.Text type="secondary">
        当前版本：{server?.agentVersion ?? "-"};配置默认预填旧容器实际值 (agent
        在线时),清空某框则继承旧配置
      </Typography.Text>
      <Divider style={{ margin: "12px 0" }} />
      <Form form={form} layout="vertical">
        <Form.Item name="env" label="env" style={{ marginBottom: 12 }}>
          <Input.TextArea rows={3} placeholder="KEY=VALUE(每行一项)" />
        </Form.Item>
        <Form.Item
          name="entrypoint"
          label="entrypoint(完整启动命令)"
          style={{ marginBottom: 12 }}
        >
          <Input.TextArea rows={4} placeholder="启动命令参数(每行一项)" />
        </Form.Item>
        <Form.Item name="volumes" label="volumes" style={{ marginBottom: 0 }}>
          <Input.TextArea
            rows={3}
            placeholder="宿主机路径:容器路径(每行一项)"
          />
        </Form.Item>
      </Form>
    </Modal>
  );
};

export default UpdateAgentModal;
