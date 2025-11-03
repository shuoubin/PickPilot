import React, { useReducer } from "react";
import {
  initialMonitorData,
  MonitorContext,
  MonitorDispatchContext,
  type MonitorAction,
  type MonitorData,
} from "./MonitorContext";

function MonitorReducer(data: MonitorData, action: MonitorAction) {
  switch (action.type) {
    case "UPDATE_SERVERS": {
      return {
        ...data,
        servers: action.servers,
      };
    }
    case "UPDATE_WORKSTATIONS": {
      return {
        ...data,
        workstations: action.workstations,
      };
    }
    default: {
      throw Error("Unknown action: " + action.type);
    }
  }
}

export const MonitorProvider: React.FC<{ children: React.ReactNode }> = ({
  children,
}) => {
  const [monitorData, dispatch] = useReducer(
    MonitorReducer,
    initialMonitorData,
  );
  return (
    <MonitorContext value={monitorData}>
      <MonitorDispatchContext value={dispatch}>
        {children}
      </MonitorDispatchContext>
    </MonitorContext>
  );
};
