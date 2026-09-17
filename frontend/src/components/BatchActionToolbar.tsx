import React, { useMemo, useState } from "react";
import {
  App,
  Button,
  Divider,
  Flex,
  Popconfirm,
  Space,
  Tag,
  Tooltip,
  Typography,
} from "antd";
import {
  submitBatchContainer,
  submitBatchServerSleep,
  submitBatchServerWake,
} from "../api/batchApi";
import { removeContainer } from "../api/containerApi";
import { queryKeys } from "../api/queryKeys";
import { deleteWorkstation } from "../api/workstationApi";
import { useApiMutation } from "../hooks/useApiMutation";
import type { SubmitBatchContainerRequest } from "../types/batch";
import type { WorkstationInfo } from "../types/workstation";
import type { ServerWithWorkstations } from "../utils/groupWorkstationsByServer";
import BatchUpdateAgentModal from "./BatchUpdateAgentModal";
import BatchUpdateNecessiModal from "./BatchUpdateNecessiModal";
import type { BatchNecessiEntry } from "./BatchUpdateNecessiModal";

async function runAllSettled<T>(
  items: T[],
  fn: (item: T) => Promise<unknown>,
): Promise<{ successCount: number; failedCount: number; firstError?: string }> {
  const results = await Promise.allSettled(items.map(fn));
  let successCount = 0;
  let failedCount = 0;
  let firstError: string | undefined;
  for (const result of results) {
    if (result.status === "fulfilled") {
      successCount += 1;
      continue;
    }
    failedCount += 1;
    if (!firstError) {
      firstError =
        result.reason instanceof Error
          ? result.reason.message
          : String(result.reason);
    }
  }
  return { successCount, failedCount, firstError };
}

interface BatchActionToolbarProps {
  selectedServerIds: string[];
  selectedWorkstations: Record<string, string[]>;
  grouped: ServerWithWorkstations[];
  orphans?: WorkstationInfo[];
  selectedOrphanIds?: string[];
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

function ToolbarHint({
  hint,
  children,
}: {
  hint?: string;
  children: React.ReactNode;
}) {
  if (!hint) {
    return children;
  }
  return (
    <Tooltip title={hint}>
      <span>{children}</span>
    </Tooltip>
  );
}

function ToolbarGroup({
  label,
  children,
}: {
  label: string;
  children: React.ReactNode;
}) {
  return (
    <div className="page-action-toolbar__group">
      <Typography.Text type="secondary" className="page-action-toolbar__label">
        {label}
      </Typography.Text>
      {children}
    </div>
  );
}

// 页面顶部统一操作栏：工位/服务器操作分组展示，由外层 sticky 容器固定于视口
const BatchActionToolbar: React.FC<BatchActionToolbarProps> = ({
  selectedServerIds,
  selectedWorkstations,
  grouped,
  orphans = [],
  selectedOrphanIds = [],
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
    for (const workstation of orphans) {
      if (selectedOrphanIds.includes(workstation.workstation_id)) {
        entries.push({ workstation, serverId: "" });
      }
    }
    return entries;
  }, [grouped, selectedWorkstations, orphans, selectedOrphanIds]);

  const necessiEntries = useMemo(
    () => workstationEntries.filter((entry) => entry.serverId !== ""),
    [workstationEntries],
  );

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

  const removeContainersMutation = useApiMutation({
    mutationFn: (items: { workstation_id: string; container_id: string }[]) =>
      runAllSettled(items, removeContainer).then((result) => {
        if (result.failedCount > 0 && result.successCount === 0) {
          throw new Error(result.firstError || "删除容器失败");
        }
        return result;
      }),
    successMessage: (result) =>
      result.failedCount > 0
        ? `删除容器完成：成功 ${result.successCount}，失败 ${result.failedCount}`
        : "删除容器成功",
    onSuccess: () => {
      onClearSelection();
    },
  });

  const deleteWorkstationsMutation = useApiMutation({
    mutationFn: (ids: string[]) =>
      runAllSettled(ids, (workstation_id) =>
        deleteWorkstation({ workstation_id }),
      ).then((result) => {
        if (result.failedCount > 0 && result.successCount === 0) {
          throw new Error(result.firstError || "删除工位失败");
        }
        return result;
      }),
    successMessage: (result) =>
      result.failedCount > 0
        ? `删除工位完成：成功 ${result.successCount}，失败 ${result.failedCount}`
        : "删除工位成功",
    invalidateKeys: queryKeys.workstations,
    onSuccess: () => {
      onClearSelection();
    },
  });

  const submitRemoveContainers = () => {
    if (containerItems.length === 0) {
      message.warning("所选工位均无容器");
      return;
    }
    removeContainersMutation.mutate(containerItems);
  };

  const containerPending =
    containerMutation.isPending || removeContainersMutation.isPending;
  const deletePending = deleteWorkstationsMutation.isPending;
  const serverPending = sleepMutation.isPending || wakeMutation.isPending;

  const containerConfirmDescription = (action: string) =>
    `即将${action} ${containerItems.length} 个容器${
      skippedCount > 0 ? `（${skippedCount} 个工位无容器，已跳过）` : ""
    }，请再次确认现场已停线，是否继续？`;

  const noWorkstation = workstationCount === 0;
  const workstationDisabled =
    noWorkstation || containerPending || deletePending;
  const workstationHint = noWorkstation ? "请先勾选工位" : undefined;
  const updateHint = noWorkstation
    ? "请先勾选工位"
    : necessiEntries.length === 0
      ? "所选工位未关联服务器，无法更新"
      : undefined;

  const showWorkstationGroup = canControlContainers || canWrite;
  const showServerGroup = canWrite && serverCount > 0;
  const hasSelection = serverCount > 0 || workstationCount > 0;

  return (
    <>
      <Flex
        className="page-action-toolbar"
        align="center"
        justify="space-between"
        gap={12}
        wrap="wrap"
      >
        <Flex
          className="page-action-toolbar__actions"
          align="center"
          wrap="wrap"
        >
          {leading ? (
            <>
              <div className="page-action-toolbar__leading">{leading}</div>
              {showWorkstationGroup || showServerGroup ? (
                <Divider
                  type="vertical"
                  className="page-action-toolbar__divider"
                />
              ) : null}
            </>
          ) : null}

          {showWorkstationGroup ? (
            <ToolbarGroup label="工位">
              <Space size={4} wrap>
                {canControlContainers ? (
                  <Space.Compact>
                    <ToolbarHint hint={workstationHint}>
                      <Popconfirm
                        title="启动确认"
                        description={containerConfirmDescription("启动")}
                        okText="是"
                        cancelText="否"
                        disabled={noWorkstation}
                        onConfirm={() => submitContainerBatch("start")}
                      >
                        <Button
                          type="primary"
                          size="small"
                          loading={containerPending}
                          disabled={workstationDisabled}
                        >
                          启动
                        </Button>
                      </Popconfirm>
                    </ToolbarHint>
                    <ToolbarHint hint={workstationHint}>
                      <Popconfirm
                        title="停止确认"
                        description={containerConfirmDescription("停止")}
                        okText="是"
                        cancelText="否"
                        disabled={noWorkstation}
                        onConfirm={() => submitContainerBatch("stop")}
                      >
                        <Button
                          size="small"
                          loading={containerPending}
                          disabled={workstationDisabled}
                        >
                          停止
                        </Button>
                      </Popconfirm>
                    </ToolbarHint>
                    <ToolbarHint hint={workstationHint}>
                      <Popconfirm
                        title="重启确认"
                        description={containerConfirmDescription("重启")}
                        okText="是"
                        cancelText="否"
                        disabled={noWorkstation}
                        onConfirm={() => submitContainerBatch("restart")}
                      >
                        <Button
                          size="small"
                          loading={containerPending}
                          disabled={workstationDisabled}
                        >
                          重启
                        </Button>
                      </Popconfirm>
                    </ToolbarHint>
                  </Space.Compact>
                ) : null}
                {canWrite ? (
                  <>
                    <ToolbarHint hint={updateHint}>
                      <Button
                        size="small"
                        onClick={() => setNecessiModalOpen(true)}
                        disabled={
                          workstationDisabled || necessiEntries.length === 0
                        }
                      >
                        更新
                      </Button>
                    </ToolbarHint>
                    <ToolbarHint hint={workstationHint}>
                      <Popconfirm
                        title="删除容器确认"
                        description={containerConfirmDescription("删除")}
                        okText="是"
                        cancelText="否"
                        disabled={noWorkstation}
                        onConfirm={submitRemoveContainers}
                      >
                        <Button
                          size="small"
                          danger
                          loading={containerPending || deletePending}
                          disabled={workstationDisabled}
                        >
                          删容器
                        </Button>
                      </Popconfirm>
                    </ToolbarHint>
                    <ToolbarHint hint={workstationHint}>
                      <Popconfirm
                        title="删除工位确认"
                        description={`即将删除 ${workstationCount} 个工位（工位下仍有容器时会失败），是否继续？`}
                        okText="是"
                        cancelText="否"
                        disabled={noWorkstation}
                        onConfirm={() =>
                          deleteWorkstationsMutation.mutate(
                            workstationEntries.map(
                              (entry) => entry.workstation.workstation_id,
                            ),
                          )
                        }
                      >
                        <Button
                          size="small"
                          danger
                          loading={containerPending || deletePending}
                          disabled={workstationDisabled}
                        >
                          删工位
                        </Button>
                      </Popconfirm>
                    </ToolbarHint>
                  </>
                ) : null}
              </Space>
            </ToolbarGroup>
          ) : null}

          {showWorkstationGroup && showServerGroup ? (
            <Divider type="vertical" className="page-action-toolbar__divider" />
          ) : null}

          {showServerGroup ? (
            <ToolbarGroup label="服务器">
              <Space.Compact>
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
                  <Button size="small" loading={serverPending}>
                    休眠
                  </Button>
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
                  <Button size="small" loading={serverPending}>
                    唤醒
                  </Button>
                </Popconfirm>
                <Button
                  size="small"
                  onClick={() => setAgentModalOpen(true)}
                  disabled={serverPending}
                >
                  更新 Agent
                </Button>
              </Space.Compact>
            </ToolbarGroup>
          ) : null}
        </Flex>

        <div className="page-action-toolbar__selection">
          {hasSelection ? (
            <>
              <Tag color="processing">
                已选 {serverCount} 服务器 · {workstationCount} 工位
              </Tag>
              <Button type="link" size="small" onClick={onClearSelection}>
                清空
              </Button>
            </>
          ) : (
            <Typography.Text
              type="secondary"
              className="page-action-toolbar__hint"
            >
              勾选工位或服务器后操作
            </Typography.Text>
          )}
        </div>
      </Flex>

      <BatchUpdateNecessiModal
        open={necessiModalOpen}
        onClose={() => setNecessiModalOpen(false)}
        entries={necessiEntries}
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
