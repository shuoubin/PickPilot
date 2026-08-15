import { QueryClient, QueryClientProvider } from "@tanstack/react-query";
import AppLayout from "./components/AppLayout";
import LoginPage from "./pages/LoginPage";
import { useAuth } from "./context/AuthContext";
import { AuthProvider } from "./context/AuthProvider";
import { MqttProvider } from "./mqtt/MqttProvider";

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
