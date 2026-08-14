"use client";
import React, { useMemo, useState } from "react";
import {
  CloudServerOutlined,
  EnvironmentOutlined,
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
import { roleLabel } from "../types/user";
import ServerManagementComponent from "./ServerManagementComponent";
import SiteManagementComponent from "./SiteManagementComponent";
import UserManagementComponent from "./UserManagementComponent";

const { Header, Sider, Content } = Layout;

const LayoutComponent: React.FC = () => {
  const { user, isAdmin, logout } = useAuth();
  const [current, setCurrent] = useState("sites");
  const [collapsed, setCollapsed] = useState(false);
  const {
    token: { colorBgContainer, borderRadiusLG },
  } = theme.useToken();

  const menuItems = useMemo(() => {
    const items: MenuProps["items"] = [
      {
        key: "servers",
        icon: <CloudServerOutlined />,
        label: "服务器管理",
      },
      {
        key: "sites",
        icon: <EnvironmentOutlined />,
        label: "场地管理",
      },
    ];
    if (isAdmin) {
      items.push({
        key: "users",
        icon: <UserOutlined />,
        label: "用户管理",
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
          {current === "users" && isAdmin ? (
            <UserManagementComponent />
          ) : current === "servers" ? (
            <ServerManagementComponent />
          ) : (
            <SiteManagementComponent />
          )}
        </Content>
        <Footer style={{ textAlign: "center" }}>
          Greenseer © 2025-2026 Created by Shanghai Yincheng Team
        </Footer>
      </Layout>
    </Layout>
  );
};

export default LayoutComponent;
