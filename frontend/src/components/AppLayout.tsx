import { useMemo, useState } from "react";
import type { CSSProperties, ReactNode } from "react";
import { useQuery } from "@tanstack/react-query";
import {
  CloudSyncOutlined,
  DesktopOutlined,
  EnvironmentOutlined,
  LogoutOutlined,
  OrderedListOutlined,
  RobotOutlined,
  UserOutlined,
} from "@ant-design/icons";
import { Badge, Button, Layout, Menu, Space, Tag, Typography } from "antd";
import { queryKeys } from "../api/queryKeys";
import { getServers } from "../api/serverApi";
import BatchTaskPanel from "./BatchTaskPanel";
import { useAuth } from "../context/AuthContext";
import { useBatchTaskPanel } from "../context/BatchTaskPanelContext";
import { roleLabel } from "../types/user";
import { LOGO_SRC } from "../utils/assets";
import ServerManagementPage from "../pages/ServerManagementPage";
import DeviceManagementPage from "../pages/DeviceManagementPage";
import SiteManagementPage from "../pages/SiteManagementPage";
import UpdateVersionPage from "../pages/UpdateVersionPage";
import UserManagementPage from "../pages/UserManagementPage";
import "./AppLayout.css";

const { Header, Sider, Content, Footer } = Layout;

interface MenuPage {
  key: string;
  icon: ReactNode;
  label: string;
  page: ReactNode;
  adminOnly?: boolean;
}

// 菜单与页面的单一声明：菜单渲染 key/icon/label，内容区渲染 page
// （顺序/文案/图标对齐旧 develop 分支的菜单：服务器/更新记录/用户管理，
//  场地管理为新分支新增保留）
const MENU_PAGES: MenuPage[] = [
  {
    key: "servers",
    icon: <DesktopOutlined />,
    label: "服务器管理",
    page: <ServerManagementPage />,
  },
  {
    key: "update-versions",
    icon: <CloudSyncOutlined />,
    label: "更新记录",
    page: <UpdateVersionPage />,
  },
  {
    key: "devices",
    icon: <RobotOutlined />,
    label: "设备管理",
    page: <DeviceManagementPage />,
  },
  {
    key: "sites",
    icon: <EnvironmentOutlined />,
    label: "场地管理",
    page: <SiteManagementPage />,
  },
  {
    key: "users",
    icon: <UserOutlined />,
    label: "用户管理",
    page: <UserManagementPage />,
    adminOnly: true,
  },
];

const AppLayout = () => {
  const { user, isAdmin, logout } = useAuth();
  const {
    open: panelOpen,
    setOpen: setPanelOpen,
    activeCount,
  } = useBatchTaskPanel();
  const [current, setCurrent] = useState("servers");
  const [collapsed, setCollapsed] = useState(false);

  // 版本号：与服务器列表共用缓存键，页脚展示
  const { data: serverData } = useQuery({
    queryKey: queryKeys.servers,
    queryFn: getServers,
  });

  const visiblePages = useMemo(
    () => MENU_PAGES.filter((item) => !item.adminOnly || isAdmin),
    [isAdmin],
  );

  const menuItems = visiblePages.map(({ key, icon, label }) => ({
    key,
    icon,
    label,
  }));

  const currentPage = visiblePages.find((item) => item.key === current)
    ?.page ?? <ServerManagementPage />;

  const siderStyle: CSSProperties = {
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
        theme="light"
        width={220}
        collapsible
        collapsed={collapsed}
        onCollapse={(value) => setCollapsed(value)}
      >
        <div className={`app-brand${collapsed ? " app-brand--collapsed" : ""}`}>
          <img className="app-brand__logo" src={LOGO_SRC} alt="Greenseer" />
          {!collapsed ? (
            <div>
              <div className="app-brand__name">Greenseer</div>
              <div className="app-brand__desc">智能控制平台</div>
            </div>
          ) : null}
        </div>
        <Menu
          onClick={({ key }) => setCurrent(key)}
          theme="light"
          mode="inline"
          selectedKeys={[current]}
          items={menuItems}
          style={{ borderInlineEnd: "none" }}
        />
      </Sider>
      <Layout>
        <Header className="app-header">
          <Badge count={activeCount} size="small" offset={[6, -2]}>
            <Button
              type={panelOpen ? "primary" : "default"}
              icon={<OrderedListOutlined />}
              onClick={() => setPanelOpen(!panelOpen)}
            >
              批量任务
            </Button>
          </Badge>
          <Space>
            <Typography.Text className="app-header__user">
              {user?.username}
            </Typography.Text>
            {user ? <Tag>{roleLabel(user.role)}</Tag> : null}
            {user?.site_name ? (
              <Typography.Text className="app-header__site">
                场地: {user.site_name}
              </Typography.Text>
            ) : null}
            <Button icon={<LogoutOutlined />} onClick={logout}>
              退出登录
            </Button>
          </Space>
        </Header>
        <Content style={{ margin: 16, minHeight: 280 }}>{currentPage}</Content>
        <Footer style={{ textAlign: "center" }}>
          Greenseer {serverData?.version ? `${serverData.version}` : ""} ©
          2025-2026 Created by Shanghai Yincheng Team
        </Footer>
      </Layout>
      <BatchTaskPanel />
    </Layout>
  );
};

export default AppLayout;
