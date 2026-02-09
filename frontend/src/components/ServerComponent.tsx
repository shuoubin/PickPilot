"use client";
import React from "react";
import { Alert, Badge, message, Skeleton, Table } from "antd";
import type { TableColumnsType } from "antd";
import type { ServerInfo } from "../types/server";
import { ConvertToServerStatus, ServerStatus } from "../types/server";
import NewServerComponent from "./NewServerComponent";
import DeleteConfirmComponent from "./DeleteConfirmComponent";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import { deleteServer } from "../api/MonitorAPI";

interface ServerComponentProps {
  isPending: boolean;
  error: Error | null;
  data: { servers: ServerInfo[] };
}

const ServerComponent: React.FC<ServerComponentProps> = ({
  isPending,
  error,
  data,
}) => {
  if (isPending) {
    return <Skeleton active />;
  }

  if (error) {
    return (
      <Alert
        message={"获取服务器信息失败: " + error.message}
        type="error"
        showIcon
      />
    );
  }

  return (
    <>
      <ServerLists servers={data.servers} />
      <NewServerComponent></NewServerComponent>
    </>
  );
};

const ServerLists = ({ servers }: { servers: ServerInfo[] }) => {
  const queryClient = useQueryClient();
  const mutation = useMutation({
    mutationFn: deleteServer,
    onSuccess: () => {
      message.success("删除服务器成功");
    },
    onError: (error) => {
      console.error("删除服务器失败:", error);
      message.error("删除服务器失败: " + error.message);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["serverData"] }),
  });

  const ServerColumns: TableColumnsType<ServerInfo> = [
    { title: "名称", dataIndex: "name", key: "name" },
    { title: "IP", dataIndex: "ip", key: "ip" },
    { title: "端口", dataIndex: "port", key: "port" },
    {
      title: "状态",
      dataIndex: "status",
      key: "status",
      render: (status: ServerStatus) => (
        <Badge
          status={status == ServerStatus.ONLINE ? "success" : "error"}
          text={ConvertToServerStatus(status)}
        />
      ),
    },
    { title: "描述", dataIndex: "description", key: "description" },
    {
      title: "操作",
      key: "action",
      render: (value) => (
        <DeleteConfirmComponent
          confirm={() => {
            mutation.mutate({ id: value.id });
          }}
        ></DeleteConfirmComponent>
      ),
    },
  ];

  return (
    <Table<ServerInfo>
      rowKey={(e: ServerInfo) => e.id}
      columns={ServerColumns}
      dataSource={servers}
      footer={() =>
        mutation.isError ? (
          <Alert
            message="Error"
            description={mutation.error.message}
            type="error"
            closable
            showIcon
          ></Alert>
        ) : (
          <></>
        )
      }
    />
  );
};

export default ServerComponent;
