import { SettingOutlined } from "@ant-design/icons";
import { Button, Popconfirm, Space } from "antd";
import { deleteServer, sleepServer, wakeServer } from "../api/serverApi";
import { queryKeys } from "../api/queryKeys";
import { useApiMutation } from "../hooks/useApiMutation";
import { ServerStatus } from "../types/server";
import type { LiveServer } from "../types/server";
import NewWorkstationComponent from "./NewWorkstationComponent";

interface ServerActionsProps {
  server: LiveServer;
  onOpenVersions: (server: LiveServer) => void;
  onOpenSettings: (server: LiveServer) => void;
  onOpenUpdateAgent: (server: LiveServer) => void;
}

// 服务器行操作列：添加工位、版本、更新Agent、设置、休眠/唤醒/删除
export default function ServerActions({
  server,
  onOpenVersions,
  onOpenSettings,
  onOpenUpdateAgent,
}: ServerActionsProps) {
  const status = server.status ?? ServerStatus.OFFLINE;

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

  const sleepDisabled =
    status !== ServerStatus.ONLINE || sleepMutation.isPending;
  const wakeDisabled =
    status !== ServerStatus.SLEEPING || wakeMutation.isPending;

  return (
    <Space wrap>
      <NewWorkstationComponent server={server} />
      <Button size="small" onClick={() => onOpenVersions(server)}>
        版本
      </Button>
      <Button
        size="small"
        disabled={status === ServerStatus.OFFLINE}
        onClick={() => onOpenUpdateAgent(server)}
      >
        更新Agent
      </Button>
      <Button
        size="small"
        icon={<SettingOutlined />}
        disabled={status === ServerStatus.OFFLINE}
        onClick={() => onOpenSettings(server)}
      >
        设置
      </Button>
      <Popconfirm
        title="确认休眠"
        description="将停止所有necessi工位容器并关闭keepalived，VIP可能漂移到备机。"
        okText="休眠"
        onConfirm={() => sleepMutation.mutate({ id: server.id })}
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
        onClick={() => wakeMutation.mutate({ id: server.id })}
      >
        唤醒
      </Button>
      <Popconfirm
        title="确认删除该服务器？"
        onConfirm={() => deleteMutation.mutate({ id: server.id })}
      >
        <Button size="small" danger loading={deleteMutation.isPending}>
          删除
        </Button>
      </Popconfirm>
    </Space>
  );
}
