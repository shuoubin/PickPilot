import { QueryClient, QueryClientProvider } from "@tanstack/react-query";
import LayoutComponent from "./components/LayoutComponent";
import CollapseComponent from "./components/CollapseComponent";
import LoginPage from "./components/LoginPage";
import "./App.css";
import { AuthProvider } from "./context/AuthProvider";
import { useAuth } from "./context/AuthContext";
import { MonitorProvider } from "./context/MonitorProvider";

const queryClient = new QueryClient();

const AppContent = () => {
  const { isAuthenticated } = useAuth();

  if (!isAuthenticated) {
    return <LoginPage />;
  }

  return (
    <LayoutComponent>
      <MonitorProvider>
        <CollapseComponent />
      </MonitorProvider>
    </LayoutComponent>
  );
};

function App() {
  return (
    <QueryClientProvider client={queryClient}>
      <AuthProvider>
        <AppContent />
      </AuthProvider>
    </QueryClientProvider>
  );
}

export default App;
