import { QueryClient, QueryClientProvider } from "@tanstack/react-query";
import LayoutComponent from "./components/LayoutComponent";
import CollapseComponent from "./components/CollapseComponent";
import "./App.css";
import { MonitorProvider } from "./context/MonitorProvider";

const queryClient = new QueryClient();

function App() {
  return (
    <QueryClientProvider client={queryClient}>
      <LayoutComponent>
        <MonitorProvider>
          <CollapseComponent />
        </MonitorProvider>
      </LayoutComponent>
    </QueryClientProvider>
  );
}

export default App;
