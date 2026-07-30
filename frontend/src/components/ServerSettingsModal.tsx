"use client";
import { Divider, Form, InputNumber, Modal, Typography } from "antd";
import type { FormInstance } from "antd";
import type { ServerInfo } from "../types/server";
import {
  formatSavedVipConfigLine,
  getActiveVipConfigs,
  getServerRuntimeVips,
  isVipConfigPendingApply,
} from "../utils/serverVip";
import VipConfigListFields from "./VipConfigListFields";

interface ServerSettingsModalProps {
  open: boolean;
  confirmLoading: boolean;
  currentServer: ServerInfo | null;
  form: FormInstance;
  onOk: () => void;
  onCancel: () => void;
}

export default function ServerSettingsModal({
  open,
  confirmLoading,
  currentServer,
  form,
  onOk,
  onCancel,
}: ServerSettingsModalProps) {
  const runtimeVips = currentServer ? getServerRuntimeVips(currentServer) : [];
  const pendingApply = currentServer
    ? isVipConfigPendingApply(currentServer)
    : false;
  const savedConfigVips = currentServer
    ? getActiveVipConfigs(currentServer).map(formatSavedVipConfigLine)
    : [];

  return (
    <Modal
      title="服务器设置"
      open={open}
      onOk={onOk}
      onCancel={onCancel}
      confirmLoading={confirmLoading}
      width={720}
    >
      <Form form={form} layout="vertical">
        <Form.Item
          name="disk_threshold_percent"
          label="磁盘使用率报警阈值 (%)"
          extra="设置仅在当前运行期间有效，重启服务后将重置。"
          rules={[{ required: true, message: "请输入阈值!" }]}
        >
          <InputNumber min={1} max={100} style={{ width: "100%" }} />
        </Form.Item>
        <Divider />
        <Typography.Title level={5}>VIP / HA 配置</Typography.Title>
        {runtimeVips.length > 0 ? (
          <Typography.Text type="secondary" style={{ display: "block" }}>
            当前运行时 VIP：{runtimeVips.join(", ")}
          </Typography.Text>
        ) : (
          <Typography.Text type="secondary" style={{ display: "block" }}>
            当前运行时 VIP：无
          </Typography.Text>
        )}
        {pendingApply && savedConfigVips.length > 0 ? (
          <Typography.Text
            type="warning"
            style={{ display: "block", marginTop: 8 }}
          >
            已保存配置（待应用）：{savedConfigVips.join(", ")}
          </Typography.Text>
        ) : null}
        <VipConfigListFields currentServer={currentServer} />
        <Typography.Text type="secondary" style={{ display: "block" }}>
          保存时将自动下发到 agent-node 并重启 keepalived。
        </Typography.Text>
      </Form>
    </Modal>
  );
}
