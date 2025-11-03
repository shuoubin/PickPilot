"use client";
import React from "react";
import { Alert, Skeleton, Table } from "antd";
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
  console.log("render workstation component");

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
  const serverIdToName = new Map<string, string>();
  serverOptions.forEach((server) => {
    serverIdToName.set(server.id, server.name);
  });
  workstations.forEach((workstation) => {
    if (serverIdToName.has(workstation.serverId)) {
      workstation.serverName = serverIdToName.get(workstation.serverId)!;
    }
  });
  console.log(workstations);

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
    onSuccess: (data) => {
      console.log("删除工作站成功:", data);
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
