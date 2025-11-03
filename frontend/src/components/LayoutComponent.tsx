"use client";
import React, { useState } from "react";
import {
  ContainerOutlined,
  DesktopOutlined,
  ProductOutlined,
} from "@ant-design/icons";
import { Layout, Menu, theme, type MenuProps } from "antd";
import { Footer } from "antd/es/layout/layout";

const { Header, Sider, Content } = Layout;

const LayoutComponent: React.FC<{ children: React.ReactNode }> = ({
  children,
}) => {
  const [current, setCurrent] = useState("1");
  const [collapsed, setCollapsed] = useState(false);
  const {
    token: { colorBgContainer, borderRadiusLG },
  } = theme.useToken();
  const onClick: MenuProps["onClick"] = (e) => {
    console.log("click ", e);
    setCurrent(e.key);
  };
  const siderStyle: React.CSSProperties = {
    overflow: "auto",
    height: "100vh",
    position: "sticky",
    insetInlineStart: 0,
    top: 0,
    bottom: 0,
    scrollbarWidth: "thin",
    scrollbarGutter: "stable",
    zIndex: 1,
  };

  return (
    <Layout style={{ minHeight: "100vh", minWidth: "800px", width: "100vw" }}>
      <Sider
        style={siderStyle}
        collapsible
        collapsed={collapsed}
        onCollapse={(value) => setCollapsed(value)}
      >
        <Menu
          onClick={onClick}
          theme="dark"
          mode="inline"
          selectedKeys={[current]}
          items={[
            {
              key: "1",
              icon: <DesktopOutlined />,
              label: <a href="#server">服务器</a>,
            },
            {
              key: "2",
              icon: <ProductOutlined />,
              label: <a href="#workstation">工作站</a>,
            },
            {
              key: "3",
              icon: <ContainerOutlined />,
              label: <a href="#container">容器</a>,
            },
          ]}
        />
      </Sider>
      <Layout>
        <Header style={{ padding: 0, background: colorBgContainer }}></Header>
        <Content
          style={{
            margin: "24px 16px",
            padding: 24,
            minHeight: 280,
            background: "rgba(0,0,0,0)",
            borderRadius: borderRadiusLG,
          }}
        >
          {children}
        </Content>
        <Footer style={{ textAlign: "center" }}>
          Greenseer ©2025 Created by Shanghai Yincheng Team
        </Footer>
      </Layout>
    </Layout>
  );
};

export default LayoutComponent;
