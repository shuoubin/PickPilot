"use client";
import React, { useMemo, useState } from "react";
import {
  CloudSyncOutlined,
  DesktopOutlined,
  LogoutOutlined,
  UserOutlined,
} from "@ant-design/icons";
import {
  Button,
  Layout,
  Menu,
  Space,
  Tag,
  theme,
  Typography,
  type MenuProps,
} from "antd";
import { Footer } from "antd/es/layout/layout";
import { useAuth } from "../context/AuthContext";
import { useMonitor } from "../context/MonitorContext";
import { roleLabel } from "../types/user";

const { Header, Sider, Content } = Layout;

const LayoutComponent: React.FC<{ children: React.ReactNode }> = ({
  children,
}) => {
  const { user, isAdmin, logout } = useAuth();
  const { version } = useMonitor();
  const [current, setCurrent] = useState("1");
  const [collapsed, setCollapsed] = useState(false);
  const {
    token: { colorBgContainer, borderRadiusLG },
  } = theme.useToken();

  const menuItems = useMemo(() => {
    const items: MenuProps["items"] = [
      {
        key: "1",
        icon: <DesktopOutlined />,
        label: <a href="#server">服务器</a>,
      },
      {
        key: "3",
        icon: <CloudSyncOutlined />,
        label: <a href="#update-version">更新记录</a>,
      },
    ];
    if (isAdmin) {
      items.push({
        key: "4",
        icon: <UserOutlined />,
        label: <a href="#users">用户管理</a>,
      });
    }
    return items;
  }, [isAdmin]);

  const onClick: MenuProps["onClick"] = (e) => {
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
          items={menuItems}
        />
      </Sider>
      <Layout>
        <Header
          style={{
            padding: "0 24px",
            background: colorBgContainer,
            display: "flex",
            alignItems: "center",
            justifyContent: "flex-end",
          }}
        >
          <Space>
            <Typography.Text>{user?.username}</Typography.Text>
            {user ? <Tag>{roleLabel(user.role)}</Tag> : null}
            {user?.site_name ? (
              <Typography.Text type="secondary">
                场地: {user.site_name}
              </Typography.Text>
            ) : null}
            <Button icon={<LogoutOutlined />} onClick={logout}>
              退出
            </Button>
          </Space>
        </Header>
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
          Greenseer {version ? `${version}` : ""} © 2025-2026 Created by
          Shanghai Yincheng Team
        </Footer>
      </Layout>
    </Layout>
  );
};

export default LayoutComponent;
