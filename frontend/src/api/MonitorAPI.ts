import type {
  DeleteServerRequest,
  DeleteServerResponse,
  UpdateServerRequest,
} from "../types/server";
import type { CreateWorkstationRequest } from "../types/workstation";
import type { GetWorkstationResponse } from "../types/workstation";

interface Server {
  name: string;
  ip: string;
  port: number;
  description?: string;
}

// API 函数
export const createServer = async (server: Server) => {
  const response = await fetch("/api/server", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(server),
  });

  if (!response.ok) {
    const message: string = (
      await (response.json() as Promise<{ message: string }>)
    ).message;
    throw new Error(message);
  }

  return response;
};

export const deleteServer = async (
  req: DeleteServerRequest,
): Promise<DeleteServerResponse> => {
  const response = await fetch("/api/server/delete", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(req),
  });
  if (!response.ok) {
    if (response.status === 409) {
      const data = await response.json();
      throw new Error(data.message || "删除失败");
    }
    throw new Error("删除失败");
  }
  return {};
};

export const updateServer = async (req: UpdateServerRequest): Promise<void> => {
  const response = await fetch("/api/server/update", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(req),
  });
  if (!response.ok) {
    throw new Error("更新失败");
  }
};

export const getWorkstations = async (): Promise<GetWorkstationResponse> => {
  const response = await fetch("/api/workstations");
  const data = await response.json();
  return data;
};

export const createWorkstation = async (
  workstation: CreateWorkstationRequest,
) => {
  const response = await fetch("/api/workstation", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(workstation),
  });

  if (!response.ok) {
    const message: string = (
      await (response.json() as Promise<{ message: string }>)
    ).message;
    throw new Error(message);
  }

  return response;
};

export const deleteWorkstation = async (workstation: { id: string }) => {
  const response = await fetch("/api/workstation/delete", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(workstation),
  });

  if (!response.ok) {
    const message: string = (
      await (response.json() as Promise<{ message: string }>)
    ).message;
    throw new Error(message);
  }

  return response;
};

export const updateNecessi = async (data: {
  workstation_id: string;
  version: string;
}) => {
  const response = await fetch("/api/workstation/update", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(data),
  });

  if (!response.ok) {
    const message: string = (
      await (response.json() as Promise<{ message: string }>)
    ).message;
    throw new Error(message);
  }

  return response;
};

interface Container {
  name: string;
  image: string;
  cmd: string[];
  env: string[];
  volumes: string[];
  cpus: string[];
  memory: number;
  workstation_id: string;
}
export const createContainer = async (container: Container) => {
  const response = await fetch("/api/container", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(container),
  });

  if (!response.ok) {
    const message: string = (
      await (response.json() as Promise<{ message: string }>)
    ).message;
    throw new Error(message);
  }

  return response;
};

export const startContainer = async (container: {
  id: string;
  workstation_id: string;
}) => {
  const response = await fetch("/api/container/start", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(container),
  });

  if (!response.ok && response.status != 304) {
    const message: string = (
      await (response.json() as Promise<{ message: string }>)
    ).message;
    throw new Error(message);
  }

  return response;
};

export const stopContainer = async (container: {
  id: string;
  workstation_id: string;
}) => {
  const response = await fetch("/api/container/stop", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(container),
  });
  if (!response.ok && response.status != 304) {
    const message: string = (
      await (response.json() as Promise<{ message: string }>)
    ).message;
    throw new Error(message);
  }

  return response;
};

export const restartContainer = async (container: {
  id: string;
  workstation_id: string;
}) => {
  const response = await fetch("/api/container/restart", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(container),
  });

  if (!response.ok) {
    const message: string = (
      await (response.json() as Promise<{ message: string }>)
    ).message;
    throw new Error(message);
  }

  return response;
};

export const deleteContainer = async (container: {
  id: string;
  workstation_id: string;
}) => {
  const response = await fetch("/api/container/delete", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(container),
  });

  if (!response.ok) {
    const message: string = (
      await (response.json() as Promise<{ message: string }>)
    ).message;
    throw new Error(message);
  }

  return response;
};
