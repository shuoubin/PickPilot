import type {
  CreateServerRequest,
  DeleteServerRequest,
  DeleteServerResponse,
  UpdateServerRequest,
} from "../types/server";
import type {
  CreateWorkstationRequest,
  GetNecessiVersionListRequest,
  GetNecessiVersionListResponse,
  GetWorkstationResponse,
  PullNecessiVersionRequest,
  PullNecessiVersionResponse,
} from "../types/workstation";
import type { GetSiteResponse } from "../types/site";
import type {
  ProductionPeakResponse,
  ProductionReportsResponse,
  QueryProductionPeakRequest,
  QueryProductionReportsRequest,
} from "../types/productionReport";
import type { PublishModelAgentsResponse } from "../types/model";
import type {
  QueryUpdateVersionRequest,
  QueryUpdateVersionResponse,
} from "../types/updateVersion";

export const getSites = async (): Promise<GetSiteResponse> => {
  const response = await fetch("/api/sites");
  if (!response.ok) {
    throw new Error("获取场地列表失败");
  }
  return response.json();
};

export const createServer = async (server: CreateServerRequest) => {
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

export const getNecessiVersionList = async (
  request: GetNecessiVersionListRequest,
): Promise<GetNecessiVersionListResponse> => {
  const response = await fetch("/api/necessi/version", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(request),
  });

  if (!response.ok) {
    const data = (await response.json().catch(() => ({}))) as {
      message?: string;
    };
    throw new Error(data.message ?? "获取镜像列表失败");
  }

  return response.json() as Promise<GetNecessiVersionListResponse>;
};

export const pullNecessiVersion = async (
  request: PullNecessiVersionRequest,
): Promise<PullNecessiVersionResponse> => {
  const response = await fetch("/api/necessi/pull", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
    },
    body: JSON.stringify(request),
  });

  if (!response.ok) {
    const data = (await response.json().catch(() => ({}))) as {
      message?: string;
    };
    throw new Error(data.message ?? "拉取镜像失败");
  }

  return response.json() as Promise<PullNecessiVersionResponse>;
};

export const updateNecessi = async (data: {
  workstation_id: string;
  version: string;
}) => {
  const response = await fetch("/api/necessi/deploy", {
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

export const queryUpdateVersions = async (
  request: QueryUpdateVersionRequest,
): Promise<QueryUpdateVersionResponse> => {
  const response = await fetch("/api/necessi/update-versions", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });

  if (!response.ok) {
    const data = (await response.json().catch(() => ({}))) as {
      message?: string;
    };
    throw new Error(data.message ?? "查询镜像更新记录失败");
  }

  return response.json() as Promise<QueryUpdateVersionResponse>;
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

export const queryProductionReports = async (
  request: QueryProductionReportsRequest,
): Promise<ProductionReportsResponse> => {
  const response = await fetch("/api/workstation/production/reports", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });

  if (!response.ok) {
    const data = (await response.json().catch(() => ({}))) as {
      message?: string;
    };
    throw new Error(data.message ?? "查询生产报表失败");
  }

  return response.json() as Promise<ProductionReportsResponse>;
};

export const queryProductionPeak = async (
  request: QueryProductionPeakRequest,
): Promise<ProductionPeakResponse> => {
  const response = await fetch("/api/workstation/production/peak", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(request),
  });

  if (!response.ok) {
    const data = (await response.json().catch(() => ({}))) as {
      message?: string;
    };
    throw new Error(data.message ?? "查询生产峰值失败");
  }

  return response.json() as Promise<ProductionPeakResponse>;
};

export const publishModelToAgents = async (params: {
  file: File;
}): Promise<PublishModelAgentsResponse> => {
  const form = new FormData();
  form.append("file", params.file);
  const response = await fetch("/api/model/publish", {
    method: "POST",
    body: form,
  });
  if (!response.ok) {
    throw new Error("发布模型失败");
  }
  return response.json() as Promise<PublishModelAgentsResponse>;
};
