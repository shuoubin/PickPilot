"use client";
import React, { useEffect, useMemo, useState } from "react";
import {
  Alert,
  message,
  Table,
  Button,
  Space,
  Modal,
  Select,
  Badge,
  Collapse,
  Popconfirm,
  Tooltip,
  Empty,
} from "antd";
import type { TableColumnsType, TableProps } from "antd";
import type {
  WorkstationDisplayInfo,
  WorkstationInfo,
} from "../types/workstation";
import DeleteConfirmComponent from "./DeleteConfirmComponent";
import { useMutation, useQuery, useQueryClient } from "@tanstack/react-query";
import {
  deleteContainer,
  deleteWorkstation,
  getNecessiVersionList,
  pullNecessiVersion,
  restartContainer,
  startContainer,
  stopContainer,
  updateNecessi,
} from "../api/MonitorAPI";
import {
  ContainerStatus,
  ConvertToContainerStatus,
  hasContainer,
  type ContainerInfo,
} from "../types/container";

const getContainerIdentifier = (container: ContainerInfo): string =>
  container.name || container.id;

const extractImageTag = (image?: string): string => {
  if (!image) {
    return "";
  }
  const colonIndex = image.lastIndexOf(":");
  return colonIndex >= 0 ? image.slice(colonIndex + 1) : image;
};

const encodeVersionOption = (isLocal: boolean, version: string): string =>
  `${isLocal ? "l" : "r"}/${version}`;

/** Compare dot-separated numeric versions; positive if a > b. */
const compareDotVersions = (a: string, b: string): number => {
  const partsA = a.split(".").map((p) => Number(p) || 0);
  const partsB = b.split(".").map((p) => Number(p) || 0);
  const len = Math.max(partsA.length, partsB.length);
  for (let i = 0; i < len; i++) {
    const diff = (partsA[i] ?? 0) - (partsB[i] ?? 0);
    if (diff !== 0) {
      return diff;
    }
  }
  return 0;
};

const parseVersionOption = (
  optionValue: string,
): { version: string; isLocal: boolean } | null => {
  const slashIndex = optionValue.indexOf("/");
  if (slashIndex != 1) {
    console.warn("parseVersionOption input error: ", optionValue);
    return null;
  }
  const scope = optionValue.slice(0, slashIndex);
  const version = optionValue.slice(slashIndex + 1);
  if (scope === "l") {
    return { isLocal: true, version };
  }
  if (scope === "r") {
    return { isLocal: false, version };
  }
  console.warn("parseVersionOption input error: ", optionValue);
  return null;
};

interface WorkstationTableProps {
  workstations: WorkstationDisplayInfo[];
  selectedIds?: string[];
  onSelectionChange?: (ids: string[]) => void;
  size?: TableProps<WorkstationDisplayInfo>["size"];
  showEmpty?: boolean;
  showSiteAndVip?: boolean;
  canWrite?: boolean;
  canControlContainers?: boolean;
}

const WorkstationTable: React.FC<WorkstationTableProps> = ({
  workstations,
  selectedIds,
  onSelectionChange,
  size,
  showEmpty = true,
  showSiteAndVip = false,
  canWrite = false,
  canControlContainers = false,
}) => {
  const columns: TableColumnsType<WorkstationDisplayInfo> = [
    {
      title: "名称",
      dataIndex: "name",
      key: "name",
    },
    ...(showSiteAndVip
      ? [
          {
            title: "场地名称",
            dataIndex: "site_name",
            key: "site_name",
            render: (siteName: string | undefined) => siteName || "-",
          },
          {
            title: "VIP",
            dataIndex: "vip",
            key: "vip",
            render: (vip: string | undefined) => vip || "-",
          },
        ]
      : []),
    {
      title: "镜像版本",
      dataIndex: "imageVersion",
      key: "imageVersion",
      render: (imageVersion: string | undefined) =>
        extractImageTag(imageVersion) || "-",
    },
    {
      title: "状态",
      dataIndex: "status",
      key: "status",
      render: (status: ContainerStatus) => (
        <Badge
          status={status == ContainerStatus.RUNNING ? "success" : "error"}
          text={ConvertToContainerStatus(status)}
        />
      ),
    },
    {
      title: "操作",
      key: "action",
      render: (value: WorkstationInfo) =>
        canControlContainers || canWrite ? (
          <WorkstationActionButtons
            workstation={value}
            canWrite={canWrite}
            canControlContainers={canControlContainers}
          />
        ) : (
          "-"
        ),
    },
    { title: "描述", dataIndex: "description", key: "description" },
  ];

  if (workstations.length === 0 && showEmpty) {
    return (
      <Empty description="暂无工位" image={Empty.PRESENTED_IMAGE_SIMPLE} />
    );
  }

  return (
    <Table<WorkstationDisplayInfo>
      rowKey={(e: WorkstationDisplayInfo) => e.id}
      columns={columns}
      dataSource={workstations}
      size={size}
      pagination={false}
      rowSelection={
        selectedIds && onSelectionChange
          ? {
              selectedRowKeys: selectedIds,
              onChange: (keys) => {
                const tableIds = new Set(workstations.map((w) => w.id));
                const otherSelected = selectedIds.filter(
                  (id) => !tableIds.has(id),
                );
                onSelectionChange([...otherSelected, ...(keys as string[])]);
              },
            }
          : undefined
      }
    />
  );
};

const WorkstationActionButtons = ({
  workstation,
  canWrite,
  canControlContainers,
}: {
  workstation: WorkstationInfo;
  canWrite: boolean;
  canControlContainers: boolean;
}) => {
  const queryClient = useQueryClient();
  const [isModalOpen, setIsModalOpen] = useState(false);
  const [version, setVersion] = useState<string>("");

  const {
    data: versionListData,
    isPending: isVersionListPending,
    isError: isVersionListError,
    error: versionListError,
  } = useQuery({
    queryKey: ["necessiVersionList", workstation.id],
    queryFn: () =>
      getNecessiVersionList({
        workstation_id: workstation.id,
        vip: workstation.vip,
      }),
    enabled: isModalOpen,
  });

  const versionOptions = useMemo(() => {
    const list = versionListData?.list ?? [];
    const byNewest = (a: { version: string }, b: { version: string }) =>
      compareDotVersions(b.version, a.version);
    const localVersions = list
      .filter((item) => item.is_local)
      .slice()
      .sort(byNewest);
    const remoteVersions = list
      .filter((item) => !item.is_local)
      .slice()
      .sort(byNewest);
    const groups: {
      label: string;
      options: { value: string; label: string }[];
    }[] = [];

    if (localVersions.length > 0) {
      groups.push({
        label: "本地镜像",
        options: localVersions.map((item) => ({
          value: encodeVersionOption(true, item.version),
          label: item.version,
        })),
      });
    }
    if (remoteVersions.length > 0) {
      groups.push({
        label: "远程镜像",
        options: remoteVersions.map((item) => ({
          value: encodeVersionOption(false, item.version),
          label: item.version,
        })),
      });
    }
    return groups;
  }, [versionListData]);

  useEffect(() => {
    if (!isModalOpen || !versionListData || version) {
      return;
    }
    const currentTag = extractImageTag(workstation.container?.image);
    if (!currentTag) {
      return;
    }
    const local = versionListData.list.find(
      (item) => item.is_local && item.version === currentTag,
    );
    const remote = versionListData.list.find(
      (item) => !item.is_local && item.version === currentTag,
    );
    if (local) {
      setVersion(encodeVersionOption(true, currentTag));
    } else if (remote) {
      setVersion(encodeVersionOption(false, currentTag));
    }
  }, [isModalOpen, versionListData, version, workstation.container?.image]);

  const startContainerMutation = useMutation({
    mutationFn: startContainer,
    onSuccess: () => {
      message.success("启动容器成功");
    },
    onError: (error) => {
      console.error("启动容器失败:", error);
      message.error("启动容器失败: " + error.message);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["workstationData"] }),
  });

  const stopContainerMutation = useMutation({
    mutationFn: stopContainer,
    onSuccess: () => {
      message.success("停止容器成功");
    },
    onError: (error) => {
      message.error("停止容器失败: " + error.message);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["workstationData"] }),
  });

  const restartContainerMutation = useMutation({
    mutationFn: restartContainer,
    onSuccess: () => {
      message.success("重启容器成功");
    },
    onError: (error) => {
      message.error("重启容器失败: " + error.message);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["workstationData"] }),
  });

  const deleteContainerMutation = useMutation({
    mutationFn: deleteContainer,
    onSuccess: () => {
      message.success("删除容器成功");
    },
    onError: (error) => {
      message.error("删除容器失败: " + error.message);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["workstationData"] }),
  });

  const updateMutation = useMutation({
    mutationFn: async (data: {
      workstation_id: string;
      version: string;
      isLocal: boolean;
    }) => {
      if (!data.isLocal) {
        await pullNecessiVersion({
          workstation_id: data.workstation_id,
          version: data.version,
          vip: workstation.vip,
        });
      }
      return updateNecessi({
        workstation_id: data.workstation_id,
        version: data.version,
      });
    },
    onSuccess: () => {
      message.success("necessi更新成功");
      setIsModalOpen(false);
    },
    onError: (error) => {
      message.error(error.message);
    },
    onSettled: () => {
      queryClient.invalidateQueries({ queryKey: ["workstationData"] });
      queryClient.invalidateQueries({ queryKey: ["updateVersionData"] });
    },
  });

  const deleteMutation = useMutation({
    mutationFn: deleteWorkstation,
    onSuccess: () => {
      message.success("删除工位成功");
    },
    onError: (error) => {
      message.error("删除工位失败: " + error.message);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["workstationData"] }),
  });

  const isCurrentActionPending =
    updateMutation.isPending ||
    deleteMutation.isPending ||
    deleteContainerMutation.isPending;

  const anyDeletePending =
    deleteContainerMutation.isPending || deleteMutation.isPending;

  const isContainerRunning = hasContainer(workstation.container)
    ? workstation.container?.status === ContainerStatus.RUNNING
    : false;

  const handleOk = () => {
    if (isContainerRunning) {
      message.warning("容器正在运行，请先停止后再更新");
      return;
    }
    const parsed = parseVersionOption(version);
    if (!parsed) {
      return;
    }
    updateMutation.mutate({
      workstation_id: workstation.id,
      version: parsed.version,
      isLocal: parsed.isLocal,
    });
  };

  const containerActionButtons = () => {
    if (!workstation.container) {
      return <></>;
    }
    const container: ContainerInfo = workstation.container;
    const isPending =
      startContainerMutation.isPending ||
      stopContainerMutation.isPending ||
      restartContainerMutation.isPending ||
      deleteContainerMutation.isPending;

    return (
      <>
        <Button
          type="primary"
          loading={isPending}
          onClick={() => {
            startContainerMutation.mutate({
              id: getContainerIdentifier(container),
              workstation_id: workstation.id,
              vip: workstation.vip,
            });
          }}
        >
          启动
        </Button>
        <Popconfirm
          title="停止确认"
          description="即将停止容器，请再次确认现场已停线，是否继续？"
          onConfirm={() => {
            stopContainerMutation.mutate({
              id: getContainerIdentifier(container),
              workstation_id: workstation.id,
              vip: workstation.vip,
            });
          }}
          okText="是"
          cancelText="否"
        >
          <Button type="link" loading={isPending}>
            停止
          </Button>
        </Popconfirm>
        <Popconfirm
          title="重启确认"
          description="即将重启容器，请再次确认现场已停线，是否继续？"
          onConfirm={() => {
            restartContainerMutation.mutate({
              id: getContainerIdentifier(container),
              workstation_id: workstation.id,
              vip: workstation.vip,
            });
          }}
          okText="是"
          cancelText="否"
        >
          <Button type="link" loading={isPending}>
            重启
          </Button>
        </Popconfirm>
      </>
    );
  };

  return (
    <Space>
      {canControlContainers ? containerActionButtons() : null}
      {canWrite ? (
        <>
          <Tooltip
            title={
              isContainerRunning ? "容器正在运行，请先停止后再更新" : undefined
            }
          >
            <span>
              <Button
                type="link"
                onClick={() => {
                  if (isContainerRunning) {
                    message.warning("容器正在运行，请先停止后再更新");
                    return;
                  }
                  setVersion("");
                  setIsModalOpen(true);
                }}
                disabled={isCurrentActionPending || isContainerRunning}
                loading={updateMutation.isPending}
              >
                更新
              </Button>
            </span>
          </Tooltip>

          <Collapse
            ghost
            bordered={false}
            size="small"
            defaultActiveKey={[]}
            items={[
              {
                key: "danger",
                label: "危险操作",
                children: (
                  <Space direction="vertical" size="small">
                    {workstation.container ? (
                      <DeleteConfirmComponent
                        loading={anyDeletePending}
                        confirm={() => {
                          const c = workstation.container;
                          if (!c) return;
                          deleteContainerMutation.mutate({
                            id: getContainerIdentifier(c),
                            workstation_id: workstation.id,
                            vip: workstation.vip,
                          });
                        }}
                        label="删除容器"
                      />
                    ) : null}
                    <DeleteConfirmComponent
                      loading={anyDeletePending}
                      confirm={() => {
                        deleteMutation.mutate({
                          id: workstation.id,
                          vip: workstation.vip,
                        });
                      }}
                      label="删除工位"
                    />
                  </Space>
                ),
              },
            ]}
          />

          <Modal
            title="更新necessi服务"
            open={isModalOpen}
            onOk={handleOk}
            onCancel={() => setIsModalOpen(false)}
            confirmLoading={updateMutation.isPending}
            okButtonProps={{ disabled: !version || isVersionListPending }}
          >
            {isVersionListError ? (
              <Alert
                type="error"
                showIcon
                message={
                  versionListError instanceof Error
                    ? versionListError.message
                    : "获取镜像列表失败"
                }
                style={{ marginBottom: 12 }}
              />
            ) : versionListData?.message ? (
              <Alert
                type="warning"
                showIcon
                message={versionListData.message}
                style={{ marginBottom: 12 }}
              />
            ) : null}
            <Select
              style={{ width: "100%" }}
              value={version || undefined}
              onChange={setVersion}
              placeholder="请选择镜像版本"
              loading={isVersionListPending}
              showSearch
              optionFilterProp="label"
              options={versionOptions}
              notFoundContent={
                isVersionListPending ? "加载中..." : "暂无可用镜像"
              }
            />
          </Modal>
        </>
      ) : null}
    </Space>
  );
};

export default WorkstationTable;
