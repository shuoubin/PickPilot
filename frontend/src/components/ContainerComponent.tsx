"use client";
import React from "react";
import {
  Alert,
  Badge,
  Button,
  Dropdown,
  message,
  Skeleton,
  Space,
  Table,
} from "antd";
import type { TableColumnsType } from "antd";
import { DownOutlined } from "@ant-design/icons";
import type { ContainerInfo } from "../types/container";
import { ContainerStatus, ConvertToContainerStatus } from "../types/container";
import DeleteConfirmComponent from "./DeleteConfirmComponent";
import NewContainerComponent from "./NewContainerComponent";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import {
  deleteContainer,
  restartContainer,
  startContainer,
  stopContainer,
} from "../api/MonitorAPI";
import type { WorkstationOption } from "../types/option";

interface ContainerComponentProps {
  isPending: boolean;
  error: Error | null;
  data: { containers: ContainerInfo[] };
  workstationOptions: WorkstationOption[];
}

interface ContainerDisplayInfo extends ContainerInfo {
  workstationName: string;
}

const ContainerComponent: React.FC<ContainerComponentProps> = ({
  isPending,
  error,
  data,
  workstationOptions,
}) => {
  if (isPending) {
    return <Skeleton active />;
  }

  if (error) {
    return (
      <Alert
        message={"获取容器信息失败" + error.message}
        type="error"
        showIcon
      />
    );
  }

  const containers: ContainerDisplayInfo[] =
    data.containers as ContainerDisplayInfo[];
  const workstation_idToName = new Map<string, string>();
  workstationOptions.forEach((workstation) => {
    workstation_idToName.set(workstation.id, workstation.name);
  });
  containers.forEach((container) => {
    if (workstation_idToName.has(container.workstation_id)) {
      container.workstationName = workstation_idToName.get(
        container.workstation_id,
      )!;
    }
  });
  return (
    <>
      <ContainerLists containers={containers} />
      <NewContainerComponent
        workstationOptions={workstationOptions}
      ></NewContainerComponent>
    </>
  );
};

const ContainerLists = ({ containers }: { containers: ContainerInfo[] }) => {
  const queryClient = useQueryClient();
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
      console.error("停止容器失败:", error);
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
      console.error("重启容器失败:", error);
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
      console.error("删除容器失败:", error);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["containerData"] }),
  });

  const Operations = (value: ContainerInfo) => {
    return [
      {
        key: "1",
        label: (
          <Button
            type="primary"
            onClick={() => {
              startContainerMutation.mutate({
                id: value.id,
                workstation_id: value.workstation_id,
              });
            }}
          >
            启动
          </Button>
        ),
      },
      {
        key: "2",
        label: (
          <Button
            onClick={() => {
              stopContainerMutation.mutate({
                id: value.id,
                workstation_id: value.workstation_id,
              });
            }}
          >
            停止
          </Button>
        ),
      },
      {
        key: "3",
        label: (
          <Button
            onClick={() => {
              restartContainerMutation.mutate({
                id: value.id,
                workstation_id: value.workstation_id,
              });
            }}
          >
            重启
          </Button>
        ),
      },
      {
        key: "4",
        label: (
          <DeleteConfirmComponent
            confirm={() => {
              deleteContainerMutation.mutate({
                id: value.id,
                workstation_id: value.workstation_id,
              });
            }}
          ></DeleteConfirmComponent>
        ),
      },
    ];
  };

  const ContainerColumns: TableColumnsType<ContainerInfo> = [
    {
      title: "id",
      dataIndex: "id",
      key: "id",
      render(value: string) {
        return value.slice(0, 8);
      },
    },
    { title: "名称", dataIndex: "name", key: "name" },
    {
      title: "镜像",
      dataIndex: "image",
      key: "image",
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
      title: "工作站名称",
      dataIndex: "workstationName",
      key: "workstationName",
    },
    {
      title: "操作",
      key: "action",
      render: (value) => (
        <Space size="middle">
          <Dropdown menu={{ items: Operations(value) }}>
            <a>
              <DownOutlined />
            </a>
          </Dropdown>
        </Space>
      ),
    },
  ];

  return (
    <Table<ContainerInfo>
      columns={ContainerColumns}
      rowKey={(e: ContainerInfo) => e._id}
      dataSource={containers}
      pagination={false}
      footer={() => (
        <>
          {startContainerMutation.isError ? (
            <Alert
              message="Error"
              description={startContainerMutation.error.message}
              type="error"
              closable
              showIcon
            ></Alert>
          ) : (
            <></>
          )}
          {stopContainerMutation.isError ? (
            <Alert
              message="Error"
              description={stopContainerMutation.error.message}
              type="error"
              closable
              showIcon
            ></Alert>
          ) : (
            <></>
          )}
          {deleteContainerMutation.isError ? (
            <Alert
              message="Error"
              description={deleteContainerMutation.error.message}
              type="error"
              closable
              showIcon
            ></Alert>
          ) : (
            <></>
          )}
        </>
      )}
    />
  );
};

export default ContainerComponent;
