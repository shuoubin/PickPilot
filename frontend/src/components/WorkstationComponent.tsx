"use client";
import React from "react";
import { Alert, message, Skeleton, Table } from "antd";
import type { TableColumnsType } from "antd";
import type { WorkstationInfo } from "../types/workstation";
import NewWorkstationComponent from "./NewWorkstationComponent";
import DeleteConfirmComponent from "./DeleteConfirmComponent";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import { deleteWorkstation } from "../api/MonitorAPI";
import type { ServerOption } from "../types/option";

interface WorkstationComponentProps {
  isPending: boolean;
  error: Error | null;
  data: { workstations: WorkstationInfo[] };
  serverOptions: ServerOption[];
}

interface WorkstationDisplayInfo extends WorkstationInfo {
  serverName: string;
}

const WorkstationComponent: React.FC<WorkstationComponentProps> = ({
  isPending,
  error,
  data,
  serverOptions,
}) => {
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

  const workstations: WorkstationDisplayInfo[] =
    data.workstations as WorkstationDisplayInfo[];
  const server_idToName = new Map<string, string>();
  serverOptions.forEach((server) => {
    server_idToName.set(server.id, server.name);
  });
  workstations.forEach((workstation) => {
    if (server_idToName.has(workstation.server_id)) {
      workstation.serverName = server_idToName.get(workstation.server_id)!;
    }
  });

  return (
    <>
      <WorkstationLists workstations={workstations} />
      <NewWorkstationComponent
        serverOptions={serverOptions}
      ></NewWorkstationComponent>
    </>
  );
};

const WorkstationLists = ({
  workstations,
}: {
  workstations: WorkstationInfo[];
}) => {
  const queryClient = useQueryClient();
  const mutation = useMutation({
    mutationFn: deleteWorkstation,
    onSuccess: () => {
      message.success("删除工作站成功");
    },
    onError: (error) => {
      console.error("删除工作站失败:", error);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["workstationData"] }),
  });

  const WorksationColumns: TableColumnsType<WorkstationInfo> = [
    { title: "名称", dataIndex: "name", key: "name" },
    { title: "描述", dataIndex: "description", key: "description" },
    { title: "服务器名称", dataIndex: "serverName", key: "serverName" },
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
    <Table<WorkstationInfo>
      rowKey={(e: WorkstationInfo) => e.id}
      columns={WorksationColumns}
      dataSource={workstations}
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

export default WorkstationComponent;
