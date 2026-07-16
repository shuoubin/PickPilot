"use client";
import React from "react";
import { CaretRightOutlined } from "@ant-design/icons";
import { Collapse, theme } from "antd";
import ServerComponent from "./ServerComponent";
import WorkstationComponent from "./WorkstationComponent";
import UpdateVersionComponent from "./UpdateVersionComponent";

const CollapseComponent: React.FC = () => {
  const { token } = theme.useToken();

  const panelStyle: React.CSSProperties = {
    marginBottom: 24,
    background: token.colorBgContainer,
    borderRadius: token.borderRadiusLG,
    border: "none",
  };

  return (
    <Collapse
      bordered={false}
      defaultActiveKey={["1", "2", "3"]}
      expandIcon={({ isActive }: { isActive?: boolean }) => (
        <CaretRightOutlined rotate={isActive ? 90 : 0} />
      )}
      style={{ background: "rgba(0,0,0,0)", minWidth: "700px" }}
      items={[
        {
          id: "server",
          key: "1",
          label: "服务器",
          children: <ServerComponent />,
          style: panelStyle,
        },
        {
          id: "workstation",
          key: "2",
          label: "工位",
          children: <WorkstationComponent />,
          style: panelStyle,
        },
        {
          id: "update-version",
          key: "3",
          label: "更新镜像记录",
          children: <UpdateVersionComponent />,
          style: panelStyle,
        },
      ]}
    />
  );
};

export default CollapseComponent;
