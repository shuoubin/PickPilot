import { QueryClient, QueryClientProvider } from "@tanstack/react-query";
import { App as AntApp, ConfigProvider } from "antd";
import zhCN from "antd/locale/zh_CN";
import AppLayout from "./components/AppLayout";
import LoginPage from "./pages/LoginPage";
import { useAuth } from "./context/AuthContext";
import { AuthProvider } from "./context/AuthProvider";
import { BatchTaskPanelProvider } from "./context/BatchTaskPanelProvider";
import { ReportWsProvider } from "./mqtt/ReportWsProvider";

const queryClient = new QueryClient();

const AppContent = () => {
  const { isAuthenticated } = useAuth();

  if (!isAuthenticated) {
    return <LoginPage />;
  }

  return <AppLayout />;
};

function App() {
  return (
    <ConfigProvider locale={zhCN}>
      <QueryClientProvider client={queryClient}>
        {/* antd App：提供 message/modal/notification 的上下文（静态方法在
            React 19 + antd 5.29 下已失效，统一走 App.useApp()）；component=false
            不额外渲染包裹元素 */}
        <AntApp component={false}>
          <AuthProvider>
            <ReportWsProvider>
              <BatchTaskPanelProvider>
                <AppContent />
              </BatchTaskPanelProvider>
            </ReportWsProvider>
          </AuthProvider>
        </AntApp>
      </QueryClientProvider>
    </ConfigProvider>
  );
}

export default App;
