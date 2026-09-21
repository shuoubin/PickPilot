import { memo, useState } from "react";
import { DownOutlined, PlusOutlined, SettingOutlined } from "@ant-design/icons";
import { App, Button, Dropdown } from "antd";
import type { MenuProps } from "antd";
import { deleteServer, sleepServer, wakeServer } from "../api/serverApi";
import { queryKeys } from "../api/queryKeys";
import { useApiMutation } from "../hooks/useApiMutation";
import { ServerStatus } from "../types/server";
import type { LiveServer } from "../types/server";
import { resolveServerWorkstationVips } from "../utils/serverVip";
import WorkstationDrawer from "./WorkstationDrawer";

interface ServerActionsProps {
  server: LiveServer;
  onOpenVersions: (server: LiveServer) => void;
  onOpenSettings: (server: LiveServer) => void;
  onOpenUpdateAgent: (server: LiveServer) => void;
}

// “添加工位”不可用时的原因：服务器需在线且持有可用于工位的 VIP
function getAddWorkstationDisabledReason(
  server: LiveServer,
): string | undefined {
  if (server.status !== ServerStatus.ONLINE) {
    return "服务器离线，无法添加工位";
  }
  if (resolveServerWorkstationVips(server).length === 0) {
    return "服务器未持有可用于工位的VIP（需在运行中持有配置内的 .10/.11VIP）";
  }
  return undefined;
}

// 服务器行操作列：操作下拉菜单（添加工位、版本、更新Agent、设置、休眠/唤醒/删除）。
// memo：行 server 对象在慢字段变化前引用稳定，避免无谓的行内重渲染
function ServerActions({
  server,
  onOpenVersions,
  onOpenSettings,
  onOpenUpdateAgent,
}: ServerActionsProps) {
  const { modal } = App.useApp();
  const status = server.status ?? ServerStatus.OFFLINE;
  const [workstationOpen, setWorkstationOpen] = useState(false);

  const deleteMutation = useApiMutation({
    mutationFn: deleteServer,
    successMessage: "服务器已删除",
    invalidateKeys: queryKeys.servers,
  });

  const sleepMutation = useApiMutation({
    mutationFn: sleepServer,
    successMessage: (response) => response.message || "休眠成功",
  });

  const wakeMutation = useApiMutation({
    mutationFn: wakeServer,
    successMessage: (response) => response.message || "唤醒成功",
  });

  const offline = status === ServerStatus.OFFLINE;
  const sleepDisabled =
    status !== ServerStatus.ONLINE || sleepMutation.isPending;
  const wakeDisabled =
    status !== ServerStatus.SLEEPING || wakeMutation.isPending;
  const addWorkstationDisabledReason = getAddWorkstationDisabledReason(server);

  // 休眠/删除使用 Modal 确认而不是 Popconfirm：
  // 气泡嵌套在下拉菜单里有事件冒泡、锚点被隐藏等问题，Modal 更稳妥
  const confirmSleep = () => {
    modal.confirm({
      title: "确认休眠",
      content: "将停止所有necessi工位容器并关闭keepalived，VIP可能漂移到备机。",
      okText: "休眠",
      centered: true,
      onOk: async () => {
        try {
          await sleepMutation.mutateAsync({ id: server.id });
        } catch {
          // 失败提示已由 useApiMutation 统一处理，保持弹窗打开以便重试
        }
      },
    });
  };

  const confirmDelete = () => {
    modal.confirm({
      title: "确认删除该服务器？",
      okText: "删除",
      okButtonProps: { danger: true },
      centered: true,
      onOk: async () => {
        try {
          await deleteMutation.mutateAsync({ id: server.id });
        } catch {
          // 失败提示已由 useApiMutation 统一处理，保持弹窗打开以便重试
        }
      },
    });
  };

  const items: MenuProps["items"] = [
    {
      key: "add-workstation",
      icon: <PlusOutlined />,
      label: "添加工位",
      disabled: addWorkstationDisabledReason !== undefined,
      title: addWorkstationDisabledReason,
    },
    { key: "versions", label: "版本" },
    { key: "update-agent", label: "更新Agent", disabled: offline },
    {
      key: "settings",
      icon: <SettingOutlined />,
      label: "设置",
      disabled: offline,
    },
    { type: "divider" },
    { key: "sleep", label: "休眠", disabled: sleepDisabled },
    { key: "wake", label: "唤醒", disabled: wakeDisabled },
    { type: "divider" },
    { key: "delete", label: "删除", danger: true },
  ];

  const handleMenuClick: MenuProps["onClick"] = ({ key }) => {
    switch (key) {
      case "add-workstation":
        setWorkstationOpen(true);
        break;
      case "versions":
        onOpenVersions(server);
        break;
      case "update-agent":
        onOpenUpdateAgent(server);
        break;
      case "settings":
        onOpenSettings(server);
        break;
      case "sleep":
        confirmSleep();
        break;
      case "wake":
        wakeMutation.mutate({ id: server.id });
        break;
      case "delete":
        confirmDelete();
        break;
    }
  };

  return (
    <>
      <Dropdown menu={{ items, onClick: handleMenuClick }} trigger={["click"]}>
        <Button size="small">
          操作 <DownOutlined />
        </Button>
      </Dropdown>
      <WorkstationDrawer
        server={server}
        open={workstationOpen}
        onClose={() => setWorkstationOpen(false)}
      />
    </>
  );
}

export default memo(ServerActions);
