"use client";
import React, { useState } from "react";
import {
  Alert,
  message,
  Skeleton,
  Table,
  Button,
  Space,
  Modal,
  Input,
  Badge,
  Collapse,
} from "antd";
import type { TableColumnsType } from "antd";
import type { WorkstationInfo } from "../types/workstation";
import NewWorkstationComponent from "./NewWorkstationComponent";
import DeleteConfirmComponent from "./DeleteConfirmComponent";
import ProductionDataModal from "./ProductionDataModal";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import {
  deleteContainer,
  deleteWorkstation,
  restartContainer,
  startContainer,
  stopContainer,
  updateNecessi,
} from "../api/MonitorAPI";
import { useMonitor } from "../context/MonitorContext";
import {
  ContainerStatus,
  ConvertToContainerStatus,
  type ContainerInfo,
} from "../types/container";

interface WorkstationDisplayInfo extends WorkstationInfo {
  serverName: string;
  serverIp: string;
  imageVersion?: string;
  status?: ContainerStatus;
}

const WorkstationComponent: React.FC = () => {
  const {
    workstations: rawWorkstations,
    containers,
    isWorkstationPending: isPending,
    workstationError: error,
    servers,
  } = useMonitor();
  if (isPending) {
    return <Skeleton active />;
  }

  if (error) {
    return (
      <Alert
        message={"获取工作站信息失败" + error.message}
        type="error"
        showIcon
      />
    );
  }

  const serverMap = new Map(
    servers.map((s) => [s.id, { name: s.name, ip: s.ip }]),
  );
  const containerMap = new Map(containers.map((c) => [c.workstation_id, c]));
  const workstations: WorkstationDisplayInfo[] = rawWorkstations.map((w) => {
    const server = serverMap.get(w.server_id);
    const container = containerMap.get(w.id);
    return {
      ...w,
      serverName: server?.name ?? "",
      serverIp: server?.ip ?? "",
      container: container,
      imageVersion: container?.image ?? "",
      status: container?.status ?? ContainerStatus.UNSPECIFIED,
    };
  });

  return (
    <>
      <BatchQueryButton />
      <WorkstationLists workstations={workstations} />
      <NewWorkstationComponent />
    </>
  );
};

const BatchQueryButton: React.FC = () => {
  const { workstations } = useMonitor();
  const [isBatchModalOpen, setIsBatchModalOpen] = useState(false);

  return (
    <>
      <Button
        type="primary"
        onClick={() => setIsBatchModalOpen(true)}
        style={{ marginBottom: 16 }}
      >
        一键查询所有工位
      </Button>
      <ProductionDataModal
        workstationIds={workstations.map((w) => w.id)}
        visible={isBatchModalOpen}
        onClose={() => setIsBatchModalOpen(false)}
      />
    </>
  );
};

const WorkstationLists = ({
  workstations,
}: {
  workstations: WorkstationInfo[];
}) => {
  const WorksationColumns: TableColumnsType<WorkstationInfo> = [
    {
      title: "名称",
      dataIndex: "name",
      key: "name",
      render(value, record) {
        return (
          <a href={record.app_link} target="_blank">
            {value}
          </a>
        );
      },
    },
    { title: "服务器名称", dataIndex: "serverName", key: "serverName" },
    { title: "镜像版本", dataIndex: "imageVersion", key: "imageVersion" },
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
      render: (value: WorkstationInfo) => (
        <WorkstationActionButtons workstation={value} />
      ),
    },
    { title: "描述", dataIndex: "description", key: "description" },
  ];

  return (
    <Table<WorkstationInfo>
      rowKey={(e: WorkstationInfo) => e.id}
      columns={WorksationColumns}
      dataSource={workstations}
    />
  );
};

const WorkstationActionButtons = ({
  workstation,
}: {
  workstation: WorkstationInfo;
}) => {
  const queryClient = useQueryClient();
  const [isModalOpen, setIsModalOpen] = useState(false);
  const [version, setVersion] = useState<string>("");

  const startContainerMutation = useMutation({
    mutationFn: startContainer,
    onSuccess: () => {
      message.success("启动容器成功");
    },
    onError: (error) => {
      console.error("启动容器失败:", error);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["containerData"] }),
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
      queryClient.invalidateQueries({ queryKey: ["containerData"] }),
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
      queryClient.invalidateQueries({ queryKey: ["containerData"] }),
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
      queryClient.invalidateQueries({ queryKey: ["containerData"] }),
  });

  const updateMutation = useMutation({
    mutationFn: updateNecessi,
    onSuccess: () => {
      message.success("更新necessi成功");
      setIsModalOpen(false);
    },
    onError: (error) => {
      message.error("更新necessi失败: " + error.message);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["containerData"] }),
  });

  const deleteMutation = useMutation({
    mutationFn: deleteWorkstation,
    onSuccess: () => {
      message.success("删除工作站成功");
    },
    onError: (error) => {
      message.error("删除工作站失败: " + error.message);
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

  const handleOk = () => {
    updateMutation.mutate({
      workstation_id: workstation.id,
      version: version,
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
              id: container.id,
              workstation_id: workstation.id,
            });
          }}
        >
          启动
        </Button>
        <Button
          type="link"
          loading={isPending}
          onClick={() => {
            stopContainerMutation.mutate({
              id: container.id,
              workstation_id: workstation.id,
            });
          }}
        >
          停止
        </Button>
        <Button
          type="link"
          loading={isPending}
          onClick={() => {
            restartContainerMutation.mutate({
              id: container.id,
              workstation_id: workstation.id,
            });
          }}
        >
          重启
        </Button>
      </>
    );
  };

  return (
    <Space>
      {containerActionButtons()}
      <Button
        type="link"
        onClick={() => {
          setIsModalOpen(true);
        }}
        disabled={isCurrentActionPending}
        loading={updateMutation.isPending}
      >
        更新
      </Button>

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
                        id: c.id,
                        workstation_id: workstation.id,
                      });
                    }}
                    label="删除容器"
                  />
                ) : null}
                <DeleteConfirmComponent
                  loading={anyDeletePending}
                  confirm={() => {
                    deleteMutation.mutate({ id: workstation.id });
                  }}
                  label="删除工作站"
                />
              </Space>
            ),
          },
        ]}
      />

      <Modal
        title="更新 necessi 服务"
        open={isModalOpen}
        onOk={handleOk}
        onCancel={() => setIsModalOpen(false)}
        confirmLoading={updateMutation.isPending}
      >
        <Input
          value={version}
          onChange={(e) => {
            setVersion(e.target.value);
          }}
          placeholder="请输入版本号，例如: latest, 1.0.0"
        />
      </Modal>
    </Space>
  );
};

export default WorkstationComponent;
