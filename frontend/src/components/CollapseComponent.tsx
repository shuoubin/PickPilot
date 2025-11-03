"use client";
import React from "react";
import { CaretRightOutlined } from "@ant-design/icons";
import { Collapse, theme } from "antd";
import ServerComponent from "./ServerComponent";
import WorkstationComponent from "./WorkstationComponent";
import ContainerComponent from "./ContainerComponent";
import { useQuery } from "@tanstack/react-query";
import type { ServerInfo } from "../types/server";
import type { ServerOption } from "../types/option";
import type { WorkstationInfo } from "../types/workstation";

const CollapseComponent: React.FC = () => {
  const { token } = theme.useToken();

  const panelStyle: React.CSSProperties = {
    marginBottom: 24,
    background: token.colorBgContainer,
    borderRadius: token.borderRadiusLG,
    border: "none",
  };

  const {
    isPending: isServerPending,
    error: serverError,
    data: serverData,
  } = useQuery({
    queryKey: ["serverData"],
    queryFn: () => fetch("/api/servers").then((res) => res.json()),
    refetchInterval: 5000,
  });

  const {
    isPending: isWorkstationPending,
    error: workstationError,
    data: workstationData,
  } = useQuery({
    queryKey: ["workstationData"],
    queryFn: () => fetch("/api/workstations").then((res) => res.json()),
    // refetchInterval: 5000
  });

  const {
    isPending: isContainerPending,
    error: containerError,
    data: containerData,
  } = useQuery({
    queryKey: ["containerData"],
    queryFn: () => fetch("/api/containers").then((res) => res.json()),
    refetchInterval: 5000,
  });

  const serverOptions: ServerOption[] = [];
  if (!isServerPending && serverError == null) {
    (serverData.servers as ServerInfo[]).forEach((value) => {
      serverOptions.push({ id: value.id, name: value.name });
    });
    console.log(serverOptions);
  }

  const workstationOptions: ServerOption[] = [];
  if (!isWorkstationPending && workstationError == null) {
    (workstationData.workstations as WorkstationInfo[]).forEach((value) => {
      workstationOptions.push({ id: value.id, name: value.name });
    });
    console.log(workstationOptions);
  }

  return (
    <Collapse
      bordered={false}
      defaultActiveKey={["1"]}
      expandIcon={({ isActive }: { isActive?: boolean }) => (
        <CaretRightOutlined rotate={isActive ? 90 : 0} />
      )}
      style={{ background: "rgba(0,0,0,0)", minWidth: "700px" }}
      items={[
        {
          id: "server",
          key: "1",
          label: "服务器",
          children: (
            <ServerComponent
              isPending={isServerPending}
              error={serverError}
              data={serverData}
            />
          ),
          style: panelStyle,
        },
        {
          id: "workstation",
          key: "2",
          label: "工作站",
          children: (
            <WorkstationComponent
              isPending={isWorkstationPending}
              error={workstationError}
              data={workstationData}
              serverOptions={serverOptions}
            />
          ),
          style: panelStyle,
        },
        {
          id: "container",
          key: "3",
          label: "容器",
          children: (
            <ContainerComponent
              isPending={isContainerPending}
              error={containerError}
              data={containerData}
              workstationOptions={workstationOptions}
            />
          ),
          style: panelStyle,
        },
      ]}
    />
  );
};

export default CollapseComponent;
