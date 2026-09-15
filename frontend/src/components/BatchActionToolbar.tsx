import React, { useMemo, useState } from "react";
import { App, Button, Popconfirm, Space, Typography } from "antd";
import {
  submitBatchContainer,
  submitBatchServerSleep,
  submitBatchServerWake,
} from "../api/batchApi";
import { useApiMutation } from "../hooks/useApiMutation";
import type { SubmitBatchContainerRequest } from "../types/batch";
import type { WorkstationInfo } from "../types/workstation";
import type { ServerWithWorkstations } from "../utils/groupWorkstationsByServer";
import BatchUpdateAgentModal from "./BatchUpdateAgentModal";
import BatchUpdateNecessiModal from "./BatchUpdateNecessiModal";
import type { BatchNecessiEntry } from "./BatchUpdateNecessiModal";

interface BatchActionToolbarProps {
  selectedServerIds: string[];
  selectedWorkstations: Record<string, string[]>;
  grouped: ServerWithWorkstations[];
  /** 按工位解析容器名（live 视图；解析不到 = 该工位暂无容器） */
  getContainerName: (workstation: WorkstationInfo) => string | undefined;
  canWrite: boolean;
  canControlContainers: boolean;
  onClearSelection: () => void;
  /** 提交成功：清空选择由调用方处理，此处负责打开任务面板 */
  onSubmitted: () => void;
  /** 行首元素（如「添加服务器」按钮），与批量操作同一行 */
  leading?: React.ReactNode;
}

// 批量操作工具栏：勾选行后显示于表格上方。左侧两组操作
// （服务器操作：休眠/唤醒/更新 Agent；容器操作：启动/停止/重启/更新
// necessi），右侧选中计数与清空按钮。直接操作用 Popconfirm 确认后提交，
// 更新类操作走批量弹窗；提交成功清空选择并打开任务面板
const BatchActionToolbar: React.FC<BatchActionToolbarProps> = ({
  selectedServerIds,
  selectedWorkstations,
  grouped,
  getContainerName,
  canWrite,
  canControlContainers,
  onClearSelection,
  onSubmitted,
  leading,
}) => {
  const { message } = App.useApp();
  const [necessiModalOpen, setNecessiModalOpen] = useState(false);
  const [agentModalOpen, setAgentModalOpen] = useState(false);

  const selectedServers = useMemo(
    () =>
      grouped
        .filter((row) => selectedServerIds.includes(row.server.id))
        .map((row) => row.server),
    [grouped, selectedServerIds],
  );

  // 选中工位 + 其托管服务器（批量 necessi 需要 server_id 做拉镜像路由）
  const workstationEntries = useMemo<BatchNecessiEntry[]>(() => {
    const entries: BatchNecessiEntry[] = [];
    for (const row of grouped) {
      const selectedIds = selectedWorkstations[row.server.id];
      if (!selectedIds || selectedIds.length === 0) {
        continue;
      }
      for (const workstation of row.workstations) {
        if (selectedIds.includes(workstation.workstation_id)) {
          entries.push({ workstation, serverId: row.server.id });
        }
      }
    }
    return entries;
  }, [grouped, selectedWorkstations]);

  // 容器操作 items：解析不到容器名的工位剔除（确认文案中提示跳过数量）
  const containerItems = useMemo(() => {
    const items: { workstation_id: string; container_id: string }[] = [];
    for (const entry of workstationEntries) {
      const containerName = getContainerName(entry.workstation);
      if (containerName) {
        items.push({
          workstation_id: entry.workstation.workstation_id,
          container_id: containerName,
        });
      }
    }
    return items;
  }, [workstationEntries, getContainerName]);

  const skippedCount = workstationEntries.length - containerItems.length;
  const serverCount = selectedServerIds.length;
  const workstationCount = workstationEntries.length;

  const sleepMutation = useApiMutation({
    mutationFn: submitBatchServerSleep,
    successMessage: (response) => response.message || "批量休眠已提交",
    errorPrefix: "提交批量休眠失败",
    onSuccess: () => {
      onClearSelection();
      onSubmitted();
    },
  });
  const wakeMutation = useApiMutation({
    mutationFn: submitBatchServerWake,
    successMessage: (response) => response.message || "批量唤醒已提交",
    errorPrefix: "提交批量唤醒失败",
    onSuccess: () => {
      onClearSelection();
      onSubmitted();
    },
  });
  const containerMutation = useApiMutation<
    Awaited<ReturnType<typeof submitBatchContainer>>,
    { type: "start" | "stop" | "restart"; request: SubmitBatchContainerRequest }
  >({
    mutationFn: (vars) => submitBatchContainer(vars.type, vars.request),
    successMessage: (response) => response.message || "批量任务已提交",
    errorPrefix: "提交批量任务失败",
    onSuccess: () => {
      onClearSelection();
      onSubmitted();
    },
  });

  const submitContainerBatch = (type: "start" | "stop" | "restart") => {
    if (containerItems.length === 0) {
      message.warning("所选工位均无容器");
      return;
    }
    containerMutation.mutate({ type, request: { items: containerItems } });
  };

  const containerPending = containerMutation.isPending;
  const serverPending = sleepMutation.isPending || wakeMutation.isPending;

  const containerConfirmDescription = (action: string) =>
    `即将${action} ${containerItems.length} 个容器${
      skippedCount > 0 ? `（${skippedCount} 个工位无容器，已跳过）` : ""
    }，请再次确认现场已停线，是否继续？`;

  return (
    <>
      <div
        style={{
          marginBottom: 16,
          display: "flex",
          alignItems: "center",
          justifyContent: "space-between",
          flexWrap: "wrap",
          gap: 8,
        }}
      >
        <Space size="small" wrap>
          {leading}
          {canWrite && serverCount > 0 ? (
            <>
              <Typography.Text strong>服务器操作：</Typography.Text>
              <Popconfirm
                title="批量休眠确认"
                description={`即将休眠 ${serverCount} 台服务器，是否继续？`}
                okText="是"
                cancelText="否"
                onConfirm={() =>
                  sleepMutation.mutate({
                    items: selectedServerIds.map((id) => ({ server_id: id })),
                  })
                }
              >
                <Button loading={serverPending}>批量休眠</Button>
              </Popconfirm>
              <Popconfirm
                title="批量唤醒确认"
                description={`即将唤醒 ${serverCount} 台服务器，是否继续？`}
                okText="是"
                cancelText="否"
                onConfirm={() =>
                  wakeMutation.mutate({
                    items: selectedServerIds.map((id) => ({ server_id: id })),
                  })
                }
              >
                <Button loading={serverPending}>批量唤醒</Button>
              </Popconfirm>
              <Button
                onClick={() => setAgentModalOpen(true)}
                disabled={serverPending}
              >
                批量更新 Agent
              </Button>
            </>
          ) : null}
          {workstationCount > 0 ? (
            <>
              <Typography.Text strong>容器操作：</Typography.Text>
              {canControlContainers ? (
                <>
                  <Popconfirm
                    title="批量启动确认"
                    description={containerConfirmDescription("启动")}
                    okText="是"
                    cancelText="否"
                    onConfirm={() => submitContainerBatch("start")}
                  >
                    <Button type="primary" loading={containerPending}>
                      批量启动
                    </Button>
                  </Popconfirm>
                  <Popconfirm
                    title="批量停止确认"
                    description={containerConfirmDescription("停止")}
                    okText="是"
                    cancelText="否"
                    onConfirm={() => submitContainerBatch("stop")}
                  >
                    <Button loading={containerPending}>批量停止</Button>
                  </Popconfirm>
                  <Popconfirm
                    title="批量重启确认"
                    description={containerConfirmDescription("重启")}
                    okText="是"
                    cancelText="否"
                    onConfirm={() => submitContainerBatch("restart")}
                  >
                    <Button loading={containerPending}>批量重启</Button>
                  </Popconfirm>
                </>
              ) : null}
              {canWrite ? (
                <Button
                  onClick={() => setNecessiModalOpen(true)}
                  disabled={containerPending}
                >
                  批量更新 necessi
                </Button>
              ) : null}
            </>
          ) : null}
        </Space>
        {serverCount > 0 || workstationCount > 0 ? (
          <Space size="small">
            <Typography.Text type="secondary">
              已选 {serverCount} 台服务器 · {workstationCount} 个工位
            </Typography.Text>
            <Button size="small" onClick={onClearSelection}>
              清空
            </Button>
          </Space>
        ) : null}
      </div>

      <BatchUpdateNecessiModal
        open={necessiModalOpen}
        onClose={() => setNecessiModalOpen(false)}
        entries={workstationEntries}
        onSubmitted={() => {
          onClearSelection();
          onSubmitted();
        }}
      />

      <BatchUpdateAgentModal
        open={agentModalOpen}
        onClose={() => setAgentModalOpen(false)}
        servers={selectedServers}
        onSubmitted={() => {
          onClearSelection();
          onSubmitted();
        }}
      />
    </>
  );
};

export default BatchActionToolbar;
