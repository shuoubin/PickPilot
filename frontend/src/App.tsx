import { QueryClient, QueryClientProvider } from "@tanstack/react-query";
import LayoutComponent from "./components/LayoutComponent";
import LoginPage from "./components/LoginPage";
import "./App.css";
import { useAuth } from "./context/AuthContext";
import { AuthProvider } from "./context/AuthProvider";
import { MqttProvider } from "./mqtt/MqttProvider";

const queryClient = new QueryClient();

const AppContent = () => {
  const { isAuthenticated } = useAuth();

  if (!isAuthenticated) {
    return <LoginPage />;
  }

  return <LayoutComponent />;
};

function App() {
  return (
    <QueryClientProvider client={queryClient}>
      <AuthProvider>
        <MqttProvider>
          <AppContent />
        </MqttProvider>
      </AuthProvider>
    </QueryClientProvider>
  );
}

export default App;
